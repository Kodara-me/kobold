// SPDX-License-Identifier: MIT

#include "appcontroller.h"
#include "kobostorage.h"
#include "base/containers.h"
#include "base/datetime.h"
#include "base/eventloop.h"
#include "base/files.h"
#include "base/httpclient.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/logging.h"
#include "base/text.h"
#include "base/url.h"

#include "kobobooks.h"
#include "shelffolder.h"

#include "apikeystore.h"
#include "bookformat.h"
#include "browsing.h"
#include "deviceidentity.h"
#include "diagnosticsrunner.h"
#include "kobotarget.h"
#include "localfiles.h"
#include "manifest.h"
#include "progressrunner.h"
#include "selectionstore.h"
#include "settings.h"
#include "syncexecutor.h"
#include "syncrunner.h"
#include "thumbnailcache.h"
#include "volumerange.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace Kobold
{

namespace
{
std::string modelName(int productId)
{
    if (const auto model = koboModel(productId)) {
        return model->name;
    }
    return i18n("Unknown model");
}

// Why sync would skip this book, or empty.
std::string skipReason(const KomgaBook &book)
{
    if (!isSupportedMediaType(book.mediaType)) {
        return book.mediaType.empty() ? i18n("Not analyzed by Komga yet") : i18n("Unsupported format");
    }
    if (book.mediaStatus != MediaStatusReady) {
        return i18n("Not ready in Komga");
    }
    return {};
}

std::string number(double value)
{
    return Text::fromDouble(value, 12);
}
}

AppController::AppController(Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient)
    : m_settings(settings)
    , m_apiKeyStore(apiKeyStore)
    , m_httpClient(httpClient)
    , m_client(std::make_unique<KomgaClient>(httpClient))
    , m_thumbnails(std::make_unique<ThumbnailCache>(m_client.get()))
    , m_volumes(std::make_unique<UDisksVolumeBackend>())
    , m_mounter(std::make_unique<KoboMounter>(settings, m_volumes.get()))
{
    KoboBooksController::Context booksContext;
    booksContext.mountPoint = [this](const std::string &serial) {
        for (const Json &row : m_kobos.items()) {
            if (JsonValue::text(row, "serial") == serial) {
                return JsonValue::text(row, "mountPoint");
            }
        }
        return std::string();
    };
    booksContext.koboName = [this](const std::string &serial) {
        for (const Json &row : m_kobos.items()) {
            if (JsonValue::text(row, "serial") == serial) {
                return JsonValue::text(row, "name");
            }
        }
        return serial;
    };
    booksContext.adultFilter = [this]() {
        return koboBooksAdultFilter();
    };
    booksContext.operationRunning = [this]() {
        return m_busy || koboSyncBusy();
    };
    m_koboBooks = std::make_unique<KoboBooksController>(booksContext);
    ShelfEditController::Context editContext;
    editContext.database = [this]() {
        return m_shelfDatabase.get();
    };
    editContext.library = [this]() {
        return m_shelfLibrary.get();
    };
    editContext.httpClient = m_httpClient;
    editContext.changed = [this](const StringList &bookIds, const StringList &seriesIds) {
        shelvesEdited(bookIds, seriesIds);
    };
    m_shelfEditor = std::make_unique<ShelfEditController>(editContext);
    // Kobos plugged in, mounted, ejected or unplugged show up by themselves (SPEC-APP.md §6).
    m_kobosTimer.startRepeating(KobosRefresh, [this]() {
        if (kobosSignature() != m_kobosSignature) {
            reloadKobos();
        }
    });
    auto shelfDatabase = std::make_unique<ShelfDatabase>();
    std::string shelfError;
    if (shelfDatabase->open(&shelfError)) {
        setShelfDatabase(std::move(shelfDatabase));
    } else {
        Log::warning(Log::Category::Sync, "%1", shelfError);
    }
    m_collapsedSections = m_settings->collapsedSections();
    setParentalPinStore(std::make_unique<ApiKeyStore>(ApiKeyStore::DefaultService, ParentalLock::PinEntry));
}

AppController::~AppController() = default;

void AppController::retire(const void *object)
{
    const auto found = std::find_if(m_running.begin(), m_running.end(), [object](const std::shared_ptr<void> &running) {
        return running.get() == object;
    });
    if (found != m_running.end()) {
        EventLoop::current().post([held = *found]() { });
        m_running.erase(found);
    }
}

ThumbnailCache *AppController::thumbnails() const
{
    return m_thumbnails.get();
}

// --- Komga connection ---------------------------------------------------------------

void AppController::start()
{
    reloadKobos();
    setKomgaState("connecting", i18n("Connecting to %1…", komgaUrl()));
    m_apiKeyStore->read([this](const ApiKeyStore::Result &key) {
        switch (key.status) {
        case ApiKeyStore::Result::Status::Ok:
            connectWithKey(key.apiKey);
            return;
        case ApiKeyStore::Result::Status::NotFound:
            setKomgaState("noKey", i18n("No Komga API key is set. Enter one in the settings."));
            mergeShelves();
            reloadSelection();
            return;
        case ApiKeyStore::Result::Status::Error:
            setKomgaState("error", key.errorString);
            reloadSelection();
            return;
        }
    });
}

void AppController::connectWithKey(const std::string &apiKey)
{
    m_client->setBaseUrl(m_settings->komgaUrl());
    m_client->setApiKey(apiKey);
    setKomgaState("connecting", i18n("Connecting to %1…", komgaUrl()));
    m_client->fetchCurrentUser([this](const KomgaResult<KomgaUser> &user) {
        if (!user.ok()) {
            setKomgaState("error", user.error.message);
            reloadSelection();
            return;
        }
        m_userEmail = user.value.email;
        setKomgaState("ready", std::string());
        reloadLibrary();
        reloadSelection();
    });
}

void AppController::setKomgaState(const std::string &state, const std::string &message)
{
    m_komgaState = state;
    m_komgaMessage = message;
    komgaChanged();
}

std::string AppController::komgaState() const
{
    return m_komgaState;
}

std::string AppController::komgaMessage() const
{
    return m_komgaMessage;
}

std::string AppController::komgaUrl() const
{
    return m_settings->komgaUrl().toString();
}

std::string AppController::userEmail() const
{
    return m_userEmail;
}

// --- Kobos -------------------------------------------------------------------------------

std::string AppController::kobosSignature() const
{
    return kobosSignature(connectedKobos(m_settings), m_mounter->unmounted());
}

std::string AppController::kobosSignature(const std::vector<ConnectedKobo> &connected, const std::vector<UnmountedKobo> &unmounted)
{
    StringList parts;
    for (const ConnectedKobo &device : connected) {
        parts.push_back(device.kobo.serial + '@' + device.mountPoint);
    }
    for (const UnmountedKobo &item : unmounted) {
        parts.push_back("unmounted:" + item.udi);
    }
    std::sort(parts.begin(), parts.end());
    return Text::join(parts, "|");
}

const RowList &AppController::kobos() const
{
    return m_kobos;
}

void AppController::reloadKobos()
{
    const std::vector<ConnectedKobo> connected = connectedKobos(m_settings);
    m_mounter->rememberVolumes();
    m_unmounted = m_mounter->unmounted();
    const std::vector<KnownKobo> known = m_settings->knownKobos();
    m_kobosSignature = kobosSignature(connected, m_unmounted);

    Rows rows;
    for (const KnownKobo &kobo : known) {
        std::string mountPoint;
        for (const ConnectedKobo &device : connected) {
            if (device.kobo.serial == kobo.serial) {
                mountPoint = device.mountPoint;
            }
        }
        DeviceIdentity identity;
        identity.ok = true;
        identity.serial = kobo.serial;
        identity.productId = kobo.productId;
        const ComicProfileChoice profile = chooseComicProfile(identity, m_settings->comicProfileOverride(kobo.serial));
        rows.push_back({
            {"serial", kobo.serial},
            {"name", kobo.name},
            {"model", modelName(kobo.productId)},
            {"connected", !mountPoint.empty()},
            {"mountPoint", mountPoint},
            {"profile", profile.profile},
            {"profileSource", profile.source},
            {"koboSync", m_settings->koboSyncInstalled(kobo.serial)},
            {"koboSyncMessage", valueOf(m_koboSyncStatus, kobo.serial).message},
            {"sideloaded", m_settings->koboSideloaded(kobo.serial)},
            {"backupBeforeSync", m_settings->backupBeforeSync(kobo.serial)},
        });
    }
    m_kobos.setItems(rows);

    // Check the Komga sync endpoint of every newly connected Kobo where it is installed.
    std::set<std::string> connections;
    for (const ConnectedKobo &device : connected) {
        const std::string connection = device.kobo.serial + '@' + device.mountPoint;
        connections.insert(connection);
        if (m_settings->koboSyncInstalled(device.kobo.serial) && !contains(m_koboSyncChecked, connection)) {
            m_koboSyncChecked.insert(connection);
            checkKoboSync(device.kobo.serial);
        }
    }
    std::erase_if(m_koboSyncChecked, [&connections](const std::string &connection) {
        return !contains(connections, connection);
    });

    // A Kobo connected (or present at start-up) gets the series of the books it imported since
    // the last sync, without one (SPEC-KOBO-BOOKS.md §3.2). Not while it is in use: the sync
    // does it at its end anyway.
    if (m_settings->seriesOnConnect() && !m_busy && !m_koboBooks->busy()) {
        for (const ConnectedKobo &device : connected) {
            const std::string connection = device.kobo.serial + '@' + device.mountPoint;
            if (!contains(m_seriesChecked, connection)) {
                m_seriesChecked.insert(connection);
                setSeriesOnConnect(device.kobo.serial, device.kobo.name, device.mountPoint);
            }
        }
    }
    std::erase_if(m_seriesChecked, [&connections](const std::string &connection) {
        return !contains(connections, connection);
    });

    // Keep the current Kobo; otherwise the single connected one, the last used, the first.
    std::string current = m_currentKobo;
    if (!m_settings->findKobo(current)) {
        current.clear();
    }
    if (current.empty() && connected.size() == 1) {
        current = connected.front().kobo.serial;
    }
    if (current.empty()) {
        const std::string last = m_settings->lastKobo();
        if (m_settings->findKobo(last)) {
            current = last;
        }
    }
    if (current.empty() && !known.empty()) {
        current = known.front().serial;
    }

    const bool changed = current != m_currentKobo;
    m_currentKobo = current;
    m_currentKoboName.clear();
    m_currentKoboMount.clear();
    for (const Json &row : rows) {
        if (JsonValue::text(row, "serial") == current) {
            m_currentKoboName = JsonValue::text(row, "name");
            m_currentKoboMount = JsonValue::text(row, "mountPoint");
        }
    }
    currentKoboChanged();
    koboSyncChanged();
    rebuildKeptBooks();
    if (changed) {
        reloadSelection();
    }
}

std::string AppController::currentKobo() const
{
    return m_currentKobo;
}

void AppController::setCurrentKobo(const std::string &serial)
{
    if (serial == m_currentKobo || !m_settings->findKobo(serial)) {
        return;
    }
    m_currentKobo = serial;
    m_settings->setLastKobo(serial);
    m_settings->sync();
    reloadKobos();
    reloadSelection();
}

std::string AppController::currentKoboName() const
{
    return m_currentKoboName;
}

bool AppController::currentKoboConnected() const
{
    return !m_currentKoboMount.empty();
}

// --- Library -------------------------------------------------------------------------

const RowList &AppController::libraries() const
{
    return m_libraries;
}

std::string AppController::libraryFilter() const
{
    return m_libraryFilter;
}

void AppController::setLibraryFilter(const std::string &libraryId)
{
    if (libraryId == m_libraryFilter) {
        return;
    }
    m_libraryFilter = libraryId;
    filtersChanged();
    rebuildSeries();
    rebuildGroups();
}

std::string AppController::seriesSearch() const
{
    return m_seriesSearch;
}

void AppController::setSeriesSearch(const std::string &text)
{
    if (text == m_seriesSearch) {
        return;
    }
    m_seriesSearch = text;
    filtersChanged();
    rebuildSeries();
    rebuildSidebar();
}

bool AppController::multipleLibraries() const
{
    return m_libraryList.size() > 1;
}

bool AppController::libraryLoading() const
{
    return m_libraryLoading;
}

const RowList &AppController::series() const
{
    return m_series;
}

const RowList &AppController::collections() const
{
    return m_collections;
}

const RowList &AppController::readLists() const
{
    return m_readLists;
}

std::string AppController::libraryName(const std::string &libraryId) const
{
    for (const KomgaLibrary &library : m_libraryList) {
        if (library.id == libraryId) {
            return library.name;
        }
    }
    return {};
}

void AppController::reloadLibrary()
{
    if (m_komgaState != "ready") {
        return;
    }
    m_libraryLoading = true;
    libraryChanged();

    auto pending = std::make_shared<int>(4);
    auto done = [this, pending]() {
        if (--*pending == 0) {
            m_libraryLoading = false;
            libraryChanged();
            mergeShelves();
            m_readListSeriesLoaded = false;
            m_readListSeries.clear();
            loadReadListSeries();
        }
    };
    m_client->fetchLibraries([this, done](const KomgaResult<std::vector<KomgaLibrary>> &result) {
        m_komgaLibraries = Browsing::sortedByName(result.value, &KomgaLibrary::name);
        done();
    });
    m_client->fetchSeries(std::string(), [this, done](const KomgaResult<std::vector<KomgaSeries>> &result) {
        m_komgaSeries = result.value;
        done();
    });
    m_client->fetchCollections(std::string(), [this, done](const KomgaResult<std::vector<KomgaCollection>> &result) {
        m_allCollections = result.value;
        done();
    });
    m_client->fetchReadLists(std::string(), [this, done](const KomgaResult<std::vector<KomgaReadList>> &result) {
        m_allReadLists = result.value;
        done();
    });
}

void AppController::refreshViews()
{
    rebuildSeries();
    rebuildGroups();
    rebuildSidebar();
    rebuildBooks();
    rebuildSelection();
    currentItemChanged();
}

void AppController::rebuildSeries()
{
    std::map<std::string, int> selectedPerSeries;
    for (const std::string &bookId : (m_resolved.bookIds)) {
        std::string seriesId = valueOf(m_directBooks, bookId).seriesId;
        if (const ResolvedGroup *group = m_resolved.groupOf(bookId)) {
            for (const KomgaBook &book : group->books) {
                if (book.id == bookId) {
                    seriesId = book.seriesId;
                }
            }
        }
        if (!seriesId.empty()) {
            ++selectedPerSeries[seriesId];
        }
    }

    Rows rows;
    for (const KomgaSeries &item : Browsing::sortedByName(m_allSeries, &KomgaSeries::title)) {
        if (!m_libraryFilter.empty() && item.libraryId != m_libraryFilter) {
            continue;
        }
        if (hidesSeries(item.id)) {
            continue;
        }
        if (!Text::trimmed(m_seriesSearch).empty() && !Text::containsIgnoringCase(item.title, Text::trimmed(m_seriesSearch))) {
            continue;
        }
        bool followed = false;
        std::string volumes;
        if (m_store) {
            for (const FollowedSeries &entry : m_store->followedSeries()) {
                if (entry.id == item.id) {
                    followed = true;
                    volumes = entry.volumes;
                }
            }
        }
        std::string badge;
        if (followed) {
            badge = volumes.empty() ? i18n("Following") : i18n("Following volumes %1", volumes);
        } else if (valueOf(selectedPerSeries, item.id) > 0) {
            badge = i18np("1 selected", "%1 selected", valueOf(selectedPerSeries, item.id));
        }
        rows.push_back({
            {"id", item.id},
            {"title", item.title},
            {"library", libraryName(item.libraryId)},
            {"booksCount", item.booksCount},
            {"badge", badge},
            {"followed", followed},
            {"volumes", volumes},
        });
    }
    m_series.setItems(rows);
}

void AppController::rebuildGroups()
{
    const StringList followedCollections = m_store ? m_store->followedCollections() : StringList();
    const StringList followedReadLists = m_store ? m_store->followedReadLists() : StringList();

    Rows collections;
    for (const KomgaCollection &item : Browsing::sortedByName(m_allCollections, &KomgaCollection::name)) {
        // A collection whose every series is hidden is hidden too (SPEC-PARENTAL.md §4).
        std::size_t visible = 0;
        for (const std::string &seriesId : item.seriesIds) {
            visible += hidesSeries(seriesId) ? 0 : 1;
        }
        if (visible == 0 && !item.seriesIds.empty()) {
            continue;
        }
        collections.push_back({{"id", item.id},
                            {"name", item.name},
                            {"count", i18np("1 series", "%1 series", visible)},
                            {"followed", contains(followedCollections, item.id)}});
    }
    m_collections.setItems(collections);

    Rows readLists;
    for (const KomgaReadList &item : Browsing::sortedByName(m_allReadLists, &KomgaReadList::name)) {
        // A read list whose every book is hidden is hidden too (SPEC-PARENTAL.md §4).
        const std::set<std::string> series = valueOf(m_readListSeries, item.id);
        if (!series.empty() && std::all_of(series.cbegin(), series.cend(), [this](const std::string &id) {
                return hidesSeries(id);
            })) {
            continue;
        }
        readLists.push_back({{"id", item.id},
                          {"name", item.name},
                          {"count", i18np("1 book", "%1 books", item.bookIds.size())},
                          {"followed", contains(followedReadLists, item.id)}});
    }
    m_readLists.setItems(readLists);
}

// --- Sidebar and center pane ------------------------------------------------------

const RowList &AppController::sidebar() const
{
    return m_sidebar;
}

void AppController::toggleSection(const std::string &sectionId)
{
    if (contains(m_collapsedSections, sectionId)) {
        std::erase(m_collapsedSections, sectionId);
    } else {
        m_collapsedSections.push_back(sectionId);
    }
    m_settings->setCollapsedSections(m_collapsedSections);
    m_settings->sync();
    rebuildSidebar();
}

void AppController::rebuildSidebar()
{
    const std::string search = Text::trimmed(m_seriesSearch);
    const bool searching = !search.empty();
    Rows rows;
    const auto addSection = [this, &rows, searching](const std::string &sectionId, const std::string &title, const Rows &items) {
        if (items.empty() && searching) {
            return;
        }
        const bool expanded = searching || !contains(m_collapsedSections, sectionId);
        rows.push_back({{"kind", "header"},
                     {"id", sectionId},
                     {"title", title},
                     {"subtitle", std::to_string(items.size())},
                     {"badge", std::string()},
                     {"followed", false},
                     {"expanded", expanded},
                     {"current", false}});
        if (expanded) {
            rows.insert(rows.end(), items.begin(), items.end());
        }
    };

    // Series rows come from the series model, already filtered by the search and badged.
    std::map<std::string, Rows> seriesByLibrary;
    for (const Json &series : m_series.items()) {
        std::string libraryId;
        for (const KomgaSeries &item : m_allSeries) {
            if (item.id == JsonValue::text(series, "id")) {
                libraryId = item.libraryId;
            }
        }
        const std::string id = JsonValue::text(series, "id");
        seriesByLibrary[libraryId].push_back({{"kind", "series"},
                                           {"id", id},
                                           {"title", JsonValue::member(series, "title")},
                                           {"subtitle", i18np("1 book", "%1 books", JsonValue::integer(series, "booksCount"))},
                                           {"badge", JsonValue::member(series, "badge")},
                                           {"followed", JsonValue::member(series, "followed")},
                                           {"expanded", false},
                                           {"current", m_currentKind == "series" && m_currentId == id}});
    }
    // Libraries left with nothing to show while adult content is locked are hidden.
    std::set<std::string> librariesWithHidden;
    for (const KomgaSeries &item : m_allSeries) {
        if (hidesSeries(item.id)) {
            librariesWithHidden.insert(item.libraryId);
        }
    }
    for (const KomgaLibrary &library : m_libraryList) {
        const Rows items = valueOf(seriesByLibrary, library.id);
        if (items.empty() && contains(librariesWithHidden, library.id)) {
            continue;
        }
        addSection("library:" + library.id, library.name, items);
    }

    if (!searching) {
        const auto groupRows = [this](const RowList &model, const std::string &kind) {
            Rows items;
            for (const Json &group : model.items()) {
                const std::string id = JsonValue::text(group, "id");
                items.push_back({{"kind", kind},
                              {"id", id},
                              {"title", JsonValue::member(group, "name")},
                              {"subtitle", JsonValue::member(group, "count")},
                              {"badge", JsonValue::boolean(group, "followed") ? i18n("Following") : std::string()},
                              {"followed", JsonValue::member(group, "followed")},
                              {"expanded", false},
                              {"current", m_currentKind == kind && m_currentId == id}});
            }
            return items;
        };
        addSection("collections", i18n("Collections"), groupRows(m_collections, "collection"));
        addSection("readlists", i18n("Read Lists"), groupRows(m_readLists, "readlist"));
    }
    m_sidebar.setItems(rows);
}

const RowList &AppController::books() const
{
    return m_books;
}

bool AppController::booksLoading() const
{
    return m_booksLoading;
}

Json AppController::currentItem() const
{
    Json item{{"kind", m_currentKind}, {"id", m_currentId}};
    if (m_currentKind == "series") {
        bool followed = false;
        std::string volumes;
        if (m_store) {
            for (const FollowedSeries &entry : m_store->followedSeries()) {
                if (entry.id == m_currentSeries.id) {
                    followed = true;
                    volumes = entry.volumes;
                }
            }
        }
        StringList details;
        if (multipleLibraries()) {
            details.push_back(libraryName(m_currentSeries.libraryId));
        }
        details.push_back(i18np("1 book", "%1 books", m_currentSeries.booksCount));
        if (m_currentSeries.isRightToLeft()) {
            details.push_back(i18n("Read right to left"));
        }
        item["title"] = m_currentSeries.title;
        item["details"] = Text::join(details, " · ");
        item["cover"] = "series/" + m_currentSeries.id;
        item["followed"] = followed;
        item["volumes"] = volumes;
    } else if (m_currentKind == "collection") {
        item["title"] = m_currentCollection.name;
        item["details"] = i18n("Collection · %1", i18np("1 series", "%1 series", m_currentCollection.seriesIds.size()));
        item["followed"] = m_store && contains(m_store->followedCollections(), m_currentId);
    } else if (m_currentKind == "readlist") {
        item["title"] = m_currentReadList.name;
        item["details"] = i18n("Read list · %1", i18np("1 book", "%1 books", m_currentReadList.bookIds.size()));
        item["followed"] = m_store && contains(m_store->followedReadLists(), m_currentId);
    }
    return item;
}

void AppController::openItem(const std::string &kind, const std::string &id)
{
    if (kind == "series" && hidesSeries(id)) {
        return;
    }
    const int generation = ++m_openGeneration;
    m_currentKind = kind;
    m_currentId = id;
    m_seriesBooks.clear();
    m_books.clear();
    m_booksLoading = true;
    rebuildSidebar();

    if (kind == "series") {
        m_currentSeries = KomgaSeries();
        m_currentSeries.id = id;
        for (const KomgaSeries &item : m_allSeries) {
            if (item.id == id) {
                m_currentSeries = item;
            }
        }
        currentItemChanged();
        m_client->fetchOneSeries(id, [this, generation](const KomgaResult<KomgaSeries> &series) {
            if (series.ok() && generation == m_openGeneration) {
                m_currentSeries = series.value;
                currentItemChanged();
            }
        });
        m_client->fetchSeriesBooks(id, [this, generation](const KomgaResult<std::vector<KomgaBook>> &books) {
            if (generation != m_openGeneration) {
                return;
            }
            m_seriesBooks = Browsing::sortSeriesBooks(books.value);
            m_booksLoading = false;
            rebuildBooks();
            currentItemChanged();
        });
        return;
    }

    if (kind == "collection") {
        m_currentCollection = KomgaCollection();
        for (const KomgaCollection &item : m_allCollections) {
            if (item.id == id) {
                m_currentCollection = item;
            }
        }
        currentItemChanged();
        m_client->fetchCollectionSeries(id, std::string(), [this, generation](const KomgaResult<std::vector<KomgaSeries>> &series) {
            if (generation != m_openGeneration) {
                return;
            }
            collectCollectionBooks(generation, Browsing::orderCollectionSeries(m_currentCollection, series.value), 0);
        });
        return;
    }

    m_currentReadList = KomgaReadList();
    for (const KomgaReadList &item : m_allReadLists) {
        if (item.id == id) {
            m_currentReadList = item;
        }
    }
    currentItemChanged();
    m_client->fetchReadListBooks(id, std::string(), [this, generation](const KomgaResult<std::vector<KomgaBook>> &books) {
        if (generation != m_openGeneration) {
            return;
        }
        m_seriesBooks = Browsing::orderReadListBooks(m_currentReadList, books.value);
        m_booksLoading = false;
        rebuildBooks();
        currentItemChanged();
    });
}

void AppController::collectCollectionBooks(int generation, std::vector<KomgaSeries> series, std::size_t index)
{
    if (generation != m_openGeneration) {
        return;
    }
    if (index >= series.size()) {
        m_booksLoading = false;
        rebuildBooks();
        currentItemChanged();
        return;
    }
    m_client->fetchSeriesBooks(series.at(index).id, [this, generation, series, index](const KomgaResult<std::vector<KomgaBook>> &books) {
        if (generation != m_openGeneration) {
            return;
        }
        const std::vector<KomgaBook> sorted = Browsing::sortSeriesBooks(books.value);
        m_seriesBooks.insert(m_seriesBooks.end(), sorted.begin(), sorted.end());
        collectCollectionBooks(generation, series, index + 1);
    });
}

void AppController::openSeries(const std::string &seriesId)
{
    openItem("series", seriesId);
}

std::string AppController::setCurrentItemFollowed(bool followed, const std::string &volumes)
{
    if (m_currentKind == "series") {
        return setSeriesFollowed(m_currentId, followed, volumes);
    }
    if (m_currentKind == "collection") {
        return setCollectionFollowed(m_currentId, followed);
    }
    if (m_currentKind == "readlist") {
        return setReadListFollowed(m_currentId, followed);
    }
    return {};
}

void AppController::rebuildBooks()
{
    const bool showSeries = m_currentKind != "series";
    Rows rows;
    for (const KomgaBook &book : m_seriesBooks) {
        if (hidesSeries(book.seriesId)) {
            continue;
        }
        std::string state = "none";
        std::string groupName;
        if (m_store && m_store->contains(book.id)) {
            state = "direct";
        } else if (const ResolvedGroup *group = m_resolved.groupOf(book.id)) {
            state = "group";
            groupName = group->description();
        }
        std::string reason = skipReason(book);
        if (reason.empty() && book.mediaType == MediaTypeEpub && currentKoboSyncInstalled()) {
            reason = i18n("Synced by Komga");
        }
        std::string subtitle;
        if (state == "group") {
            subtitle = i18n("Selected through the followed %1", groupName);
        } else if (!reason.empty()) {
            subtitle = reason;
        } else {
            subtitle = i18nc("@info volume number · format", "Volume %1 · %2", number(book.numberSort), formatName(book));
        }
        if (showSeries && !book.seriesTitle.empty()) {
            subtitle = book.seriesTitle + " · " + subtitle;
        }
        rows.push_back({
            {"id", book.id},
            {"number", number(book.numberSort)},
            {"title", book.title.empty() ? book.name : book.title},
            {"subtitle", subtitle},
            {"format", formatName(book)},
            {"selection", state},
            {"groupName", groupName},
            {"skipReason", reason},
        });
    }
    m_books.setItems(rows);
}

// --- Selection -------------------------------------------------------------------------

std::string AppController::checkVolumes(const std::string &volumes)
{
    if (Text::trimmed(volumes).empty() || VolumeRange::parse(volumes)) {
        return {};
    }
    return i18n("Invalid volume range; examples: 1-10, 5, 1-3,7,10-");
}

void AppController::reloadSelection()
{
    const int generation = ++m_selectionGeneration;
    // Book metadata stays valid across reloads, and the groups of the same Kobo stay shown
    // until resolved again: no flash of ids, and nothing unfiltered (SPEC-PARENTAL.md).
    const std::vector<ResolvedGroup> previousGroups = m_resolvedKobo == m_currentKobo ? m_resolved.groups : std::vector<ResolvedGroup>();
    m_resolved = ResolvedSelection();
    m_resolved.groups = previousGroups;
    m_selectionPending = false;
    m_selectionError.clear();
    m_store.reset();

    if (m_currentKobo.empty()) {
        m_selectionError = i18n("No Kobo known yet. Plug one in.");
        refreshViews();
        selectionChanged();
        return;
    }
    m_store = std::make_unique<SelectionStore>(SelectionStore::koboFilePath(m_currentKobo));
    if (!m_store->load()) {
        m_selectionError = m_store->errorString();
        m_store.reset();
        refreshViews();
        selectionChanged();
        return;
    }
    m_resolved.directBookIds = m_store->bookIds();
    m_resolved.bookIds = m_store->bookIds();
    refreshViews();
    selectionChanged();

    if (m_komgaState != "ready") {
        return;
    }
    m_selectionPending = true;
    const std::string kobo = m_currentKobo;
    resolveSelection(m_client.get(), *m_store, [this, generation, kobo](const ResolvedSelection &resolved) {
        if (generation != m_selectionGeneration) {
            return;
        }
        m_resolved = resolved;
        m_resolvedKobo = kobo;
        if (!resolved.ok()) {
            m_selectionError = resolved.errorString;
        }
        const StringList direct = m_store ? m_store->bookIds() : StringList();
        auto pending = std::make_shared<std::size_t>(direct.size());
        if (direct.empty()) {
            m_selectionPending = false;
            refreshViews();
            selectionChanged();
            return;
        }
        for (const std::string &bookId : direct) {
            m_client->fetchBook(bookId, [this, generation, pending](const KomgaResult<KomgaBook> &book) {
                if (generation != m_selectionGeneration) {
                    return;
                }
                if (book.ok()) {
                    m_directBooks.insert_or_assign(book.value.id, book.value);
                }
                if (--*pending == 0) {
                    m_selectionPending = false;
                    refreshViews();
                    selectionChanged();
                }
            });
        }
    });
}

void AppController::rebuildSelection()
{
    m_hiddenSelectionCount = 0;
    Rows groups;
    for (const ResolvedGroup &group : (m_resolved.groups)) {
        if (group.kind == ResolvedGroup::Kind::Series && hidesSeries(group.id)) {
            ++m_hiddenSelectionCount;
            continue;
        }
        std::string kind;
        std::string kindLabel;
        switch (group.kind) {
        case ResolvedGroup::Kind::Series:
            kind = "series";
            kindLabel = i18n("Series");
            break;
        case ResolvedGroup::Kind::Collection:
            kind = "collection";
            kindLabel = i18n("Collection");
            break;
        case ResolvedGroup::Kind::ReadList:
            kind = "readlist";
            kindLabel = i18n("Read list");
            break;
        }
        groups.push_back({{"kind", kind},
                       {"kindLabel", kindLabel},
                       {"id", group.id},
                       {"name", group.name},
                       {"volumes", group.volumes},
                       {"count", int(group.books.size())}});
    }
    // Before resolution (or without Komga), followed groups are listed by id.
    if (m_resolved.groups.empty() && m_store) {
        for (const FollowedSeries &series : m_store->followedSeries()) {
            if (hidesSeries(series.id)) {
                ++m_hiddenSelectionCount;
                continue;
            }
            groups.push_back({{"kind", "series"},
                           {"kindLabel", i18n("Series")},
                           {"id", series.id},
                           {"name", series.id},
                           {"volumes", series.volumes},
                           {"count", -1}});
        }
        for (const std::string &id : m_store->followedCollections()) {
            groups.push_back({{"kind", "collection"},
                           {"kindLabel", i18n("Collection")},
                           {"id", id},
                           {"name", id},
                           {"volumes", std::string()},
                           {"count", -1}});
        }
        for (const std::string &id : m_store->followedReadLists()) {
            groups.push_back({{"kind", "readlist"},
                           {"kindLabel", i18n("Read list")},
                           {"id", id},
                           {"name", id},
                           {"volumes", std::string()},
                           {"count", -1}});
        }
    }
    m_selectionGroups.setItems(groups);

    Rows books;
    const StringList direct = m_store ? m_store->bookIds() : StringList();
    for (const std::string &bookId : direct) {
        const KomgaBook book = valueOf(m_directBooks, bookId);
        if (hidesSeries(book.seriesId)) {
            ++m_hiddenSelectionCount;
            continue;
        }
        // Its series is not known yet: it shows once fetched, if it may.
        if (book.id.empty() && m_selectionPending && !m_adultSeries.empty()) {
            continue;
        }
        books.push_back({{"id", bookId},
                      {"title", book.id.empty() ? bookId : bookLabel(book)},
                      {"format", book.id.empty() ? std::string() : formatName(book)}});
    }
    m_selectionBooks.setItems(books);

    Rows files;
    for (const std::string &path : m_store ? m_store->localFiles() : StringList()) {
        files.push_back({{"path", path},
                      {"name", Files::nameOf(path)},
                      {"missing", !Files::exists(path)}});
    }
    m_localFiles.setItems(files);
}

const RowList &AppController::localFiles() const
{
    return m_localFiles;
}

std::string AppController::addLocalFiles(const StringList &files)
{
    if (!m_store) {
        return saveSelection();
    }
    StringList refused;
    for (const std::string &path : files) {
        if (!Files::isFile(path) || LocalFiles::mediaTypeFor(path).empty()) {
            refused.push_back(Files::nameOf(path));
            continue;
        }
        m_store->addLocalFile(Files::absolute(path));
    }
    const std::string error = saveSelection();
    if (!error.empty()) {
        return error;
    }
    return refused.empty() ? std::string() : i18n("Not an EPUB, PDF, CBZ or CBR file: %1", Text::join(refused, ", "));
}

std::string AppController::removeLocalFile(const std::string &path)
{
    if (!m_store) {
        return saveSelection();
    }
    m_store->removeLocalFile(path);
    return saveSelection();
}

std::string AppController::saveSelection()
{
    if (!m_store) {
        return m_selectionError.empty() ? i18n("No Kobo selected") : m_selectionError;
    }
    if (!m_store->save()) {
        return m_store->errorString();
    }
    reloadSelection();
    return {};
}

std::string AppController::setSeriesFollowed(const std::string &seriesId, bool followed, const std::string &volumes)
{
    if (!m_store) {
        return saveSelection();
    }
    if (!followed) {
        m_store->unfollowSeries(seriesId);
        return saveSelection();
    }
    std::string normalized;
    if (!Text::trimmed(volumes).empty()) {
        const auto range = VolumeRange::parse(volumes);
        if (!range) {
            return checkVolumes(volumes);
        }
        normalized = range->toString();
    }
    m_store->followSeries(seriesId, normalized);
    return saveSelection();
}

std::string AppController::setBookSelected(const std::string &bookId, bool selected)
{
    if (!m_store) {
        return saveSelection();
    }
    if (selected) {
        m_store->add(bookId);
    } else {
        m_store->remove(bookId);
    }
    return saveSelection();
}

std::string AppController::setCollectionFollowed(const std::string &collectionId, bool followed)
{
    if (!m_store) {
        return saveSelection();
    }
    followed ? m_store->followCollection(collectionId) : m_store->unfollowCollection(collectionId);
    return saveSelection();
}

std::string AppController::setReadListFollowed(const std::string &readListId, bool followed)
{
    if (!m_store) {
        return saveSelection();
    }
    followed ? m_store->followReadList(readListId) : m_store->unfollowReadList(readListId);
    return saveSelection();
}

std::string AppController::removeFromSelection(const std::string &kind, const std::string &id)
{
    if (kind == "series") {
        return setSeriesFollowed(id, false);
    }
    if (kind == "collection") {
        return setCollectionFollowed(id, false);
    }
    if (kind == "readlist") {
        return setReadListFollowed(id, false);
    }
    return setBookSelected(id, false);
}

const RowList &AppController::selectionGroups() const
{
    return m_selectionGroups;
}

const RowList &AppController::selectionBooks() const
{
    return m_selectionBooks;
}

int AppController::selectionCount() const
{
    return int(m_resolved.bookIds.size());
}

std::string AppController::selectionError() const
{
    return m_selectionError;
}

// --- Operations ----------------------------------------------------------------------

bool AppController::busy() const
{
    return m_busy;
}

const RowList &AppController::log() const
{
    return m_log;
}

StringList AppController::failures() const
{
    return m_failures;
}

int AppController::lastExitCode() const
{
    return m_lastExitCode;
}

bool AppController::lastSyncWrote() const
{
    return m_lastSyncWrote;
}

void AppController::resetProgress()
{
    m_currentStep.clear();
    m_currentPhase.clear();
    m_currentBook.clear();
    m_progressDone = 0;
    m_progressTotal = 0;
    progressChanged();
}

void AppController::showOutput(Runner *runner)
{
    runner->activity.connect([this](const std::string &phase, const std::string &book) {
        m_currentPhase = phase;
        m_currentBook = book;
        progressChanged();
    });
    runner->output.connect([this](Runner::OutputKind kind, const std::string &text) {
        const std::string kindName = kind == Runner::OutputKind::Error ? "error"
            : kind == Runner::OutputKind::Warning                  ? "warning"
                                                                   : "line";
        m_log.append({{"kind", kindName}, {"message", text}});
        m_currentStep = Text::trimmed(text);
        progressChanged();
        if (kind == Runner::OutputKind::Error) {
            m_failures.push_back(text);
        }
    });
}

// --- Komga Kobo sync ----------------------------------------------------------------------

bool AppController::currentKoboSyncInstalled() const
{
    return !m_currentKobo.empty() && m_settings->koboSyncInstalled(m_currentKobo);
}

std::string AppController::currentKoboSyncMessage() const
{
    return currentKoboSyncInstalled() ? valueOf(m_koboSyncStatus, m_currentKobo).message : std::string();
}

std::string AppController::currentKoboSyncFix() const
{
    const KoboSyncStatus status = valueOf(m_koboSyncStatus, m_currentKobo);
    if (!currentKoboSyncInstalled() || !status.needsAction()) {
        return {};
    }
    return status.reinstallFixes() ? "reinstall" : "changeKey";
}

bool AppController::koboSyncBusy() const
{
    return m_koboSyncRunner != nullptr;
}

std::string AppController::koboSyncResult() const
{
    return m_koboSyncResult;
}

bool AppController::koboSyncResultOk() const
{
    return m_koboSyncResultOk;
}

void AppController::checkKoboSync(const std::string &serial)
{
    const auto runner = std::make_shared<KoboSyncRunner>(m_settings, m_apiKeyStore, m_httpClient);
    m_running.insert(runner);
    runner->finished.connect([this, runner = runner.get(), serial](int) {
        m_koboSyncStatus.insert_or_assign(serial, runner->status());
        retire(runner);
        reloadKobos();
        rebuildBooks();
        koboSyncChanged();
    });
    KoboSyncRunner::Options options;
    options.action = KoboSyncRunner::Action::Status;
    options.kobo = serial;
    runner->run(options);
}

void AppController::runKoboSync(const std::string &serial, const std::string &action)
{
    static const std::map<std::string, KoboSyncRunner::Action> actions{
        {"install", KoboSyncRunner::Action::Install},
        {"uninstall", KoboSyncRunner::Action::Uninstall},
        {"reinstall", KoboSyncRunner::Action::Reinstall},
        {"changeKey", KoboSyncRunner::Action::SetKey},
        {"reset", KoboSyncRunner::Action::Reset},
        {"sideloadOn", KoboSyncRunner::Action::SideloadOn},
        {"sideloadOff", KoboSyncRunner::Action::SideloadOff},
    };
    if (m_koboSyncRunner || !contains(actions, action)) {
        return;
    }
    m_koboSyncRunner = std::make_shared<KoboSyncRunner>(m_settings, m_apiKeyStore, m_httpClient);
    auto lines = std::make_shared<StringList>();
    auto errors = std::make_shared<StringList>();
    m_koboSyncRunner->output.connect([lines, errors](Runner::OutputKind kind, const std::string &text) {
        (kind == Runner::OutputKind::Line ? lines : errors)->push_back(text);
    });
    m_koboSyncRunner->credentialsNeeded.connect([this]() {
        komgaCredentialsNeeded();
    });
    m_koboSyncRunner->finished.connect([this, serial, lines, errors](int exitCode) {
        // Destroyed on the next turn: it is still finishing.
        EventLoop::current().post([held = std::move(m_koboSyncRunner)]() { });
        m_koboSyncRunner.reset();
        m_koboSyncResultOk = exitCode == 0;
        errors->insert(errors->end(), lines->begin(), lines->end());
        m_koboSyncResult = Text::join(m_koboSyncResultOk ? *lines : *errors, "\n");
        m_koboSyncStatus.erase(serial);
        // Check again, now that the endpoint or the key changed.
        m_koboSyncChecked.clear();
        reloadKobos();
        rebuildBooks();
        koboSyncChanged();
    });

    KoboSyncRunner::Options options;
    options.action = valueOf(actions, action);
    options.kobo = serial;
    options.createKey = true;
    m_koboSyncResult.clear();
    koboSyncChanged();
    m_koboSyncRunner->run(options);
}

void AppController::provideKomgaCredentials(const std::string &email, const std::string &password)
{
    if (m_koboSyncRunner) {
        m_koboSyncRunner->provideCredentials(email, password);
    }
}

void AppController::cancelKomgaCredentials()
{
    if (m_koboSyncRunner) {
        m_koboSyncRunner->cancelCredentials();
    }
}

// --- Mounting and ejecting -------------------------------------------------------------------

void AppController::setVolumeBackend(VolumeBackend *backend)
{
    m_mounter = std::make_unique<KoboMounter>(m_settings, backend ? backend : m_volumes.get());
    reloadKobos();
}

bool AppController::currentKoboMountable() const
{
    for (const UnmountedKobo &item : m_unmounted) {
        if (item.kobo && item.kobo->serial == m_currentKobo) {
            return true;
        }
    }
    return false;
}

int AppController::unknownUnmountedCount() const
{
    return int(std::count_if(m_unmounted.cbegin(), m_unmounted.cend(), [](const UnmountedKobo &item) {
        return !item.kobo;
    }));
}

void AppController::setSeriesOnConnect(const std::string &serial, const std::string &name, const std::string &mountPoint)
{
    // Only for a Kobo with books of Kobold, which wrote its library since the last time.
    if (KoboStorage::needsReread(mountPoint) && !KoboBooks::manifestSeries(mountPoint).empty()) {
        // Only said when it lasts.
        m_patience.start(std::chrono::seconds(2), [this, name]() {
            seriesSetOnConnect(true, i18n("Reading the library of %1. Leave it connected for a moment.", name));
        });
    }
    runInBackground(m_lifetime, [serial, mountPoint]() {
        KoboBooks books(mountPoint, serial);
        return books.setSeries(KoboBooks::manifestSeries(mountPoint));
    }, [this, name](const KoboBooks::ApplyResult &result) {
        m_patience.stop();
        if (!result.ok) {
            seriesSetOnConnect(false, i18n("The series could not be set on %1: %2", name, result.errorString));
        } else if (result.changed > 0) {
            seriesSetOnConnect(true,
                               i18np("Series set for 1 book on %2. Eject the Kobo to see it grouped.",
                                     "Series set for %1 books on %2. Eject the Kobo to see them grouped.",
                                     result.changed,
                                     name));
        }
    });
}

void AppController::setShowSeriesSteps(bool show)
{
    m_settings->setShowSeriesSteps(show);
    m_settings->sync();
    currentKoboChanged();
}

bool AppController::seriesOnConnect() const
{
    return m_settings->seriesOnConnect();
}

void AppController::setSeriesOnConnect(bool on)
{
    m_settings->setSeriesOnConnect(on);
    m_settings->sync();
    currentKoboChanged();
}

bool AppController::ejectAfterSync() const
{
    return m_settings->ejectAfterSync();
}

void AppController::setEjectAfterSync(bool eject)
{
    m_settings->setEjectAfterSync(eject);
    m_settings->sync();
    currentKoboChanged();
}

void AppController::mountKobo(const std::string &serial)
{
    std::string udi;
    for (const UnmountedKobo &item : m_unmounted) {
        if ((serial.empty() && !item.kobo) || (item.kobo && item.kobo->serial == serial)) {
            udi = item.udi;
            break;
        }
    }
    if (udi.empty()) {
        mountResult(false, i18n("This Kobo is not waiting to be mounted."));
        return;
    }
    m_mounter->mount(udi, [this](bool ok, const std::string &message) {
        reloadKobos();
        mountResult(ok, ok ? i18n("Mounted at %1.", message) : message);
    });
}

void AppController::ejectCurrentKobo()
{
    ejectMountPoint(m_currentKoboMount);
}

void AppController::ejectKobo(const std::string &serial)
{
    for (const Json &row : m_kobos.items()) {
        if (JsonValue::text(row, "serial") == serial) {
            ejectMountPoint(JsonValue::text(row, "mountPoint"));
            return;
        }
    }
}

void AppController::ejectMountPoint(const std::string &mountPoint)
{
    if (m_busy || m_koboSyncRunner || m_koboBooks->busy() || mountPoint.empty()) {
        mountResult(false, i18n("The Kobo is in use; wait for the operation to finish."));
        return;
    }
    m_mounter->eject(mountPoint, [this](bool ok, const std::string &message) {
        if (ok) {
            m_lastSyncWrote = false;
            busyChanged();
        }
        reloadKobos();
        mountResult(ok, message);
    });
}

// --- Shelves --------------------------------------------------------------------------------

void AppController::setShelfDatabase(std::unique_ptr<ShelfDatabase> database)
{
    m_shelfScanner.reset();
    m_client->setBookSource(nullptr);
    m_shelfLibrary.reset();
    m_shelfDatabase = std::move(database);
    m_shelfLibrary = std::make_shared<ShelfLibrary>(m_shelfDatabase.get());
    m_client->setBookSource(m_shelfLibrary);
    rebuildShelves();
    // Shelves not scanned for a day are scanned at start (SPEC-SHELF.md §3).
    for (const Shelf &shelf : m_shelfDatabase->shelves()) {
        if (!shelf.lastScan.isValid() || shelf.lastScan.secondsTo(DateTime::now()) > 24 * 3600) {
            m_shelvesToScan.push_back(shelf.id);
        }
    }
    m_lifetime.later([this]() {
        scanNextShelf();
    });
}

const RowList &AppController::shelves() const
{
    return m_shelves;
}

bool AppController::hasShelves() const
{
    return m_shelves.size() > 0;
}

bool AppController::shelfScanning() const
{
    return m_shelfScanner != nullptr;
}

std::string AppController::shelfScanStatus() const
{
    return m_shelfScanStatus;
}

void AppController::rebuildShelves()
{
    Rows rows;
    if (m_shelfDatabase) {
        for (const Shelf &shelf : m_shelfDatabase->shelves()) {
            rows.push_back({{"id", shelf.id},
                         {"name", shelf.name},
                         {"path", shelf.path},
                         {"books", int(m_shelfDatabase->books(shelf.id).size())},
                         {"lastScan", shelf.lastScan.isValid() ? shelf.lastScan.toLocalText() : std::string()},
                         {"available", Files::isFolder(shelf.path)}});
        }
    }
    m_shelves.setItems(rows);
    shelvesChanged();
}

void AppController::mergeShelves()
{
    m_libraryList = m_komgaLibraries;
    m_allSeries = m_komgaSeries;
    if (m_shelfDatabase) {
        for (const Shelf &shelf : m_shelfDatabase->shelves()) {
            KomgaLibrary library;
            library.id = ShelfLibrary::Prefix + std::to_string(shelf.id);
            library.name = shelf.name;
            m_libraryList.push_back(library);
            for (const ShelfSeries &series : m_shelfLibrary->series(shelf.id)) {
                m_allSeries.push_back(m_shelfLibrary->toKomgaSeries(series));
            }
        }
    }
    Rows rows;
    for (const KomgaLibrary &library : m_libraryList) {
        rows.push_back({{"id", library.id}, {"name", library.name}});
    }
    m_libraries.setItems(rows);
    updateAdultSeries();
    libraryChanged();
    refreshViews();
}

std::string AppController::addShelf(const std::string &name, const std::string &path)
{
    if (!m_shelfDatabase) {
        return i18n("The shelf database cannot be opened.");
    }
    std::string error;
    const std::string shelfName = Text::trimmed(name).empty() ? Files::nameOf(path) : name;
    const auto shelf = m_shelfDatabase->addShelf(shelfName, path, &error);
    if (!shelf) {
        return error;
    }
    rebuildShelves();
    scanShelf(shelf->id);
    return {};
}

void AppController::shelvesEdited(const StringList &bookIds, const StringList &seriesIds)
{
    for (const std::string &id : bookIds) {
        m_thumbnails->forget(ThumbnailCache::Kind::Book, id);
    }
    for (const std::string &id : seriesIds) {
        m_thumbnails->forget(ThumbnailCache::Kind::Series, id);
    }
    ++m_coverStamp;
    coverStampChanged();
    rebuildShelves();
    mergeShelves();
    // What is shown again: the same series, or the one the book moved to.
    if (ShelfLibrary::isShelfId(m_currentId) && m_currentKind == "series") {
        std::string id = m_currentId;
        if (m_shelfLibrary && !m_shelfLibrary->findSeries(id) && !bookIds.empty()) {
            if (const auto found = m_shelfLibrary->findBook(bookIds.front())) {
                id = found->first.id;
            }
        }
        openItem(m_currentKind, id);
    }
}

std::string AppController::createKoboldLibrary()
{
    if (!m_shelfDatabase) {
        return i18n("The shelf database cannot be opened.");
    }
    std::string error;
    const auto shelf = ShelfFolder::createLibrary(m_shelfDatabase.get(), koboldLibraryParent(), &error);
    if (!shelf) {
        return error;
    }
    rebuildShelves();
    scanShelf(shelf->id);
    return {};
}

StringList AppController::seriesBookIds(const std::string &seriesId) const
{
    StringList ids;
    if (const auto series = m_shelfLibrary ? m_shelfLibrary->findSeries(seriesId) : std::nullopt) {
        for (const ShelfBook &book : series->books) {
            ids.push_back(ShelfLibrary::bookId(book.shelfId, book.id));
        }
    }
    return ids;
}

std::string AppController::koboldLibraryParent() const
{
    return m_koboldLibraryParent.empty() ? ShelfFolder::defaultParent() : m_koboldLibraryParent;
}

std::string AppController::renameShelf(std::int64_t shelfId, const std::string &name)
{
    std::string error;
    if (!m_shelfDatabase || !m_shelfDatabase->renameShelf(shelfId, name, &error)) {
        return error;
    }
    rebuildShelves();
    mergeShelves();
    return {};
}

void AppController::removeShelf(std::int64_t shelfId)
{
    if (!m_shelfDatabase || m_shelfScanner) {
        return;
    }
    m_shelfDatabase->removeShelf(shelfId);
    rebuildShelves();
    mergeShelves();
}

void AppController::scanShelf(std::int64_t shelfId)
{
    if (!m_shelfDatabase) {
        return;
    }
    for (const Shelf &shelf : m_shelfDatabase->shelves()) {
        if ((shelfId < 0 || shelf.id == shelfId) && !contains(m_shelvesToScan, shelf.id)) {
            m_shelvesToScan.push_back(shelf.id);
        }
    }
    scanNextShelf();
}

void AppController::scanNextShelf()
{
    if (m_shelfScanner || m_shelvesToScan.empty() || !m_shelfDatabase) {
        return;
    }
    const std::int64_t shelfId = m_shelvesToScan.front();
    m_shelvesToScan.erase(m_shelvesToScan.begin());
    const auto shelf = m_shelfDatabase->shelf(shelfId);
    if (!shelf) {
        scanNextShelf();
        return;
    }
    m_shelfScanner = std::make_shared<ShelfScanner>(m_shelfDatabase.get());
    m_shelfScanStatus = i18n("Scanning %1…", shelf->name);
    shelvesChanged();
    m_shelfScanner->progress.connect([this, name = shelf->name](int done, int total) {
        m_shelfScanStatus = i18n("Scanning %1: %2 of %3", name, done, total);
        shelvesChanged();
    });
    m_shelfScanner->finished.connect([this, name = shelf->name](const ShelfScanReport &report) {
        EventLoop::current().post([held = std::move(m_shelfScanner)]() { });
        m_shelfScanner.reset();
        m_shelfScanStatus = report.ok ? i18n("%1: %2 new, %3 changed, %4 missing.", name, report.added + report.moved, report.updated, report.missing)
                                      : report.errorString;
        rebuildShelves();
        mergeShelves();
        reloadSelection();
        scanNextShelf();
    });
    m_shelfScanner->scan(shelfId);
}

// --- Removal confirmations -------------------------------------------------------------

Rows AppController::removalQuestions() const
{
    const HiddenContent hidden = hiddenContent();
    Rows questions;
    for (const RemovalQuestion &question : m_removalQuestions) {
        questions.push_back(Json{
            {"bookId", question.bookId},
            {"kind", int(question.kind)},
            {"label", hidden.book(question.bookId, question.seriesId, question.label)},
            {"size", Text::dataSize(question.sizeBytes)},
            {"removeByDefault", question.removeByDefault()},
        });
    }
    return questions;
}

const RowList &AppController::keptBooks() const
{
    return m_keptBooks;
}

void AppController::answerRemovals(const std::map<std::string, bool> &answers)
{
    if (!m_activeSync) {
        return;
    }
    m_activeSync->answerRemovals(answers);
}

void AppController::cancelRemovals()
{
    if (m_activeSync) {
        m_activeSync->cancelRemovals();
    }
}

std::string AppController::removeKeptBook(const std::string &bookId)
{
    if (m_busy || m_currentKoboMount.empty()) {
        return i18n("Connect the Kobo first.");
    }
    std::string error;
    if (!removeManagedBook(m_currentKoboMount, bookId, &error)) {
        return error;
    }
    rebuildKeptBooks();
    return {};
}

void AppController::rebuildKeptBooks()
{
    Rows rows;
    if (!m_currentKoboMount.empty()) {
        Manifest manifest(m_currentKoboMount);
        if (manifest.load()) {
            for (const ManifestEntry &entry : manifest.entries()) {
                if (!entry.kept) {
                    continue;
                }
                rows.push_back({{"bookId", entry.komgaBookId},
                             {"label", Text::replaced(Files::baseNameOf(entry.path), ".kepub", "")},
                             {"reason",
                              entry.keptReason == "not in Komga"       ? i18n("No longer in Komga")
                                  : entry.keptReason == "not on its shelf" ? i18n("No longer on its shelf")
                                                                                          : i18n("Left the selection")}});
            }
        }
    }
    m_keptBooks.setItems(rows);
}

// --- Parental control ---------------------------------------------------------------------

void AppController::setParentalPinStore(std::unique_ptr<ApiKeyStore> pinStore)
{
    m_parental.reset();
    m_pinStore = std::move(pinStore);
    m_parental = std::make_unique<ParentalLock>(m_settings, m_pinStore.get());
    m_parental->changed.connect([this]() {
        onParentalChanged();
    });
    onParentalChanged();
}

bool AppController::hidesSeries(const std::string &seriesId) const
{
    return !seriesId.empty() && contains(m_adultSeries, seriesId);
}

void AppController::updateAdultSeries()
{
    m_adultSeries.clear();
    if (m_parental && m_parental->hidesAdult()) {
        for (const KomgaSeries &series : m_allSeries) {
            if (m_parental->isAdult(series)) {
                m_adultSeries.insert(series.id);
            }
        }
    }
}

void AppController::loadReadListSeries()
{
    if (m_readListSeriesLoaded || !parentalEnabled() || m_komgaState != "ready") {
        return;
    }
    m_readListSeriesLoaded = true;
    for (const KomgaReadList &readList : m_allReadLists) {
        m_client->fetchReadListBooks(readList.id, std::string(), [this, id = readList.id](const KomgaResult<std::vector<KomgaBook>> &books) {
            std::set<std::string> series;
            for (const KomgaBook &book : books.value) {
                series.insert(book.seriesId);
            }
            m_readListSeries.insert_or_assign(id, series);
            rebuildGroups();
            rebuildSidebar();
        });
    }
}

void AppController::onParentalChanged()
{
    updateAdultSeries();
    loadReadListSeries();
    // The open series may have just become hidden.
    if (m_currentKind == "series" && hidesSeries(m_currentId)) {
        m_currentKind.clear();
        m_currentId.clear();
        m_seriesBooks.clear();
    }
    parentalChanged();
    refreshViews();
    selectionChanged();
}

void AppController::touch()
{
    m_parental->touch();
}

bool AppController::parentalEnabled() const
{
    return m_parental && m_parental->enabled();
}

bool AppController::parentalLocked() const
{
    return m_parental && m_parental->hidesAdult();
}

int AppController::parentalAgeLimit() const
{
    return m_settings->parentalRules().ageLimit;
}

StringList AppController::parentalKeywords() const
{
    return m_settings->parentalRules().keywords;
}

int AppController::parentalAutoLockMinutes() const
{
    return m_settings->parentalAutoLockMinutes();
}

int AppController::hiddenSelectionCount() const
{
    return m_hiddenSelectionCount;
}

Rows AppController::komgaGenres() const
{
    ParentalRules rules = m_settings->parentalRules();
    Rows genres;
    for (const std::string &genre : m_komgaGenres) {
        genres.push_back(Json{{"name", genre}, {"adult", rules.genreMatches(genre)}});
    }
    return genres;
}

void AppController::unlockParental(const std::string &pin)
{
    m_parental->unlock(pin, [this](bool ok, const std::string &message) {
        parentalResult(ok, message);
    });
}

void AppController::enableParental(const std::string &pin)
{
    m_parental->enable(pin, [this](bool ok, const std::string &message) {
        parentalResult(ok, message);
    });
}

void AppController::disableParental(const std::string &pin)
{
    m_parental->disable(pin, [this](bool ok, const std::string &message) {
        parentalResult(ok, message);
    });
}

void AppController::lockParental()
{
    m_parental->lock();
}

std::string AppController::setParentalRules(int ageLimit, const StringList &keywords)
{
    std::string error;
    m_parental->setRules(ageLimit, keywords, &error);
    return error;
}

void AppController::setParentalAutoLockMinutes(int minutes)
{
    m_parental->setAutoLockMinutes(minutes);
    parentalChanged();
}

void AppController::loadKomgaGenres()
{
    if (m_komgaState != "ready") {
        return;
    }
    m_client->fetchGenres([this](const KomgaResult<StringList> &result) {
        if (result.ok()) {
            m_komgaGenres = result.value;
            parentalChanged();
        }
    });
}

HiddenContent AppController::hiddenContent() const
{
    HiddenContent hidden;
    if (!parentalLocked()) {
        return hidden;
    }
    hidden.seriesIds = m_adultSeries;
    for (const auto &[id, book] : m_directBooks) {
        if (hidesSeries(book.seriesId)) {
            hidden.bookIds.insert(book.id);
        }
    }
    for (const ResolvedGroup &group : (m_resolved.groups)) {
        for (const KomgaBook &book : group.books) {
            if (hidesSeries(book.seriesId)) {
                hidden.bookIds.insert(book.id);
            }
        }
    }
    return hidden;
}

// --- Application icon ---------------------------------------------------------------------

namespace
{
const StringList AppIcons{"peek", "sync", "face"};
const std::string DefaultAppIcon = "peek";

// The user's copy, which takes precedence over the installed icon in the launcher.
std::string launcherIconPath()
{
    return Files::joined(Files::dataFolder(), "icons/hicolor/scalable/apps/me.kodara.kobold.svg");
}
}

std::string AppController::appIcon() const
{
    const std::string icon = m_settings->appIcon();
    return contains(AppIcons, icon) ? icon : DefaultAppIcon;
}

void AppController::setAppIcon(const std::string &icon)
{
    if (!contains(AppIcons, icon) || icon == appIcon()) {
        return;
    }
    m_settings->setAppIcon(icon);
    m_settings->sync();
    const std::string path = launcherIconPath();
    Files::remove(path);
    if (icon != DefaultAppIcon) {
        Files::createFolders(Files::parentOf(path));
        Files::copy(appIconPath(icon), path);
    }
    appIconChanged();
}

StringList AppController::appIcons() const
{
    return AppIcons;
}

std::string AppController::appIconPath(const std::string &icon) const
{
    return Files::joined(m_iconsFolder, "kobold-" + icon + ".svg");
}

// --- Operations ----------------------------------------------------------------------------

void AppController::sync(bool dryRun)
{
    if (m_busy || m_currentKoboMount.empty()) {
        return;
    }
    runSyncChain({m_currentKoboMount}, dryRun);
}

void AppController::syncAll(bool dryRun)
{
    if (m_busy) {
        return;
    }
    StringList mountPoints;
    for (const ConnectedKobo &device : connectedKobos(m_settings)) {
        mountPoints.push_back(device.mountPoint);
    }
    if (mountPoints.empty()) {
        m_log.clear();
        m_log.append({{"kind", "error"}, {"message", i18n("No Kobo connected")}});
        return;
    }
    runSyncChain(mountPoints, dryRun);
}

void AppController::runSyncChain(StringList mountPoints, bool dryRun)
{
    m_busy = true;
    m_lastSyncWrote = false;
    m_failures.clear();
    m_log.clear();
    m_lastExitCode = 0;
    m_operationTitle = dryRun ? i18nc("@title:dialog", "Preview") : i18nc("@title:dialog", "Sync");
    m_lastDryRun = dryRun;
    ++m_operationNumber;
    m_lastSeriesPending = 0;
    resetProgress();
    busyChanged();

    auto codes = std::make_shared<std::vector<int>>();
    // Kobos the sync changed, ejected at the end when asked (SPEC-MOUNT.md §4).
    auto toEject = std::make_shared<StringList>();
    syncNextKobo(std::move(mountPoints), dryRun, codes, toEject);
}

void AppController::syncNextKobo(const StringList &mountPoints,
                                 bool dryRun,
                                 const std::shared_ptr<std::vector<int>> &codes,
                                 const std::shared_ptr<StringList> &toEject)
{
    if (codes->size() == mountPoints.size()) {
        // Same rule as the CLI (SPEC-DEVICES.md §5).
        int combined = 0;
        for (const int code : *codes) {
            if (code >= 2) {
                combined = code;
                break;
            }
            if (code == 1) {
                combined = 1;
            }
        }
        m_lastExitCode = combined;
        m_lastSyncWrote = !dryRun;
        m_busy = false;
        busyChanged();
        reloadKobos();
        rebuildKeptBooks();
        for (const std::string &mountPoint : *toEject) {
            m_mounter->eject(mountPoint, [this](bool ok, const std::string &message) {
                if (ok) {
                    m_lastSyncWrote = false;
                    busyChanged();
                }
                reloadKobos();
                mountResult(ok, message);
            });
        }
        return;
    }
    const std::string mountPoint = mountPoints.at(codes->size());
    if (mountPoints.size() > 1) {
        m_log.append({{"kind", "header"}, {"message", mountPoint}});
    }
    m_activeSync = std::make_shared<SyncRunner>(m_settings, m_apiKeyStore, m_httpClient);
    m_activeSync->stepped.connect([this](int done, int total) {
        m_progressDone = done;
        m_progressTotal = total;
        progressChanged();
    });
    m_activeSync->removalsToConfirm.connect([this](const std::vector<RemovalQuestion> &questions) {
        m_removalQuestions = questions;
        removalsToConfirm();
    });
    m_activeSync->finished.connect([this, mountPoints, codes, toEject, dryRun](int code) {
        codes->push_back(code);
        if (!dryRun) {
            m_lastSeriesPending += m_activeSync->seriesPending();
            if (code <= 1 && m_activeSync->changedKobo() && m_settings->ejectAfterSync()) {
                toEject->push_back(m_activeSync->deviceRoot());
            }
        }
        m_removalQuestions.clear();
        // Destroyed on the next turn: it is still finishing.
        EventLoop::current().post([held = std::move(m_activeSync)]() { });
        m_activeSync.reset();
        syncNextKobo(mountPoints, dryRun, codes, toEject);
    });
    showOutput(m_activeSync.get());
    SyncRunner::Options options;
    options.dryRun = dryRun;
    options.devicePath = mountPoint;
    options.hidden = hiddenContent();
    options.askRemovals = true;
    m_activeSync->run(options);
}

void AppController::pullProgress(bool dryRun)
{
    if (m_busy || m_currentKoboMount.empty()) {
        return;
    }
    m_busy = true;
    m_lastSyncWrote = false;
    m_failures.clear();
    m_log.clear();
    m_operationTitle = dryRun ? i18nc("@title:dialog", "Preview Reading Progress") : i18nc("@title:dialog", "Send Reading Progress");
    m_lastDryRun = dryRun;
    ++m_operationNumber;
    m_lastSeriesPending = 0;
    resetProgress();
    busyChanged();

    const auto runner = std::make_shared<ProgressRunner>(m_settings, m_apiKeyStore, m_httpClient);
    m_running.insert(runner);
    runner->finished.connect([this, runner = runner.get()](int code) {
        m_lastExitCode = code;
        m_busy = false;
        busyChanged();
        retire(runner);
    });
    showOutput(runner.get());
    runner->run(ProgressRunner::Options{dryRun, m_currentKoboMount, std::string(), hiddenContent(), false});
}

// --- Diagnostics ----------------------------------------------------------------------

const RowList &AppController::diagnostics() const
{
    return m_diagnostics;
}

bool AppController::diagnosticsRunning() const
{
    return m_diagnosticsRunning;
}

void AppController::runDiagnostics()
{
    if (m_diagnosticsRunning) {
        return;
    }
    m_diagnosticsRunning = true;
    m_diagnostics.clear();
    diagnosticsChanged();

    const auto runner = std::make_shared<DiagnosticsRunner>(DiagnosticsRunner::Mode::Doctor, m_settings, m_apiKeyStore, m_httpClient);
    m_running.insert(runner);
    runner->check.connect([this](int level, const std::string &message, const std::string &hint) {
        m_diagnostics.append({{"level", level}, {"message", message}, {"hint", hint}});
    });
    runner->finished.connect([this, runner = runner.get()](int) {
        m_diagnosticsRunning = false;
        diagnosticsChanged();
        retire(runner);
    });
    runner->run(m_currentKoboMount, std::string());
}

// --- Settings ------------------------------------------------------------------------

std::string AppController::setKomgaUrl(const std::string &url)
{
    std::string errorString;
    if (!m_settings->setKomgaUrl(url, &errorString)) {
        return errorString;
    }
    if (!m_settings->sync()) {
        return i18n("Cannot write the configuration file");
    }
    komgaChanged();
    start();
    return {};
}

void AppController::checkAndSaveApiKey(const std::string &apiKey)
{
    const std::string key = Text::trimmed(apiKey);
    if (key.empty()) {
        apiKeyResult(false, i18n("Enter an API key."));
        return;
    }
    const auto client = std::make_shared<KomgaClient>(m_httpClient);
    m_running.insert(client);
    client->setBaseUrl(m_settings->komgaUrl());
    client->setApiKey(key);
    client->fetchCurrentUser([this, client = client.get(), key](const KomgaResult<KomgaUser> &user) {
        retire(client);
        if (user.error.kind == KomgaError::Kind::Unauthorized) {
            apiKeyResult(false, i18n("Komga refused this API key; it was not stored."));
            return;
        }
        const bool verified = user.ok();
        m_apiKeyStore->write(key, [this, key, verified, user = user](const ApiKeyStore::Result &result) {
            if (result.status != ApiKeyStore::Result::Status::Ok) {
                apiKeyResult(false, i18n("Cannot store the API key: %1", result.errorString));
                return;
            }
            apiKeyResult(true,
                                verified ? i18n("API key stored. Connected as %1.", user.value.email)
                                         : i18n("API key stored, but Komga could not be reached to check it (%1).", user.error.message));
            connectWithKey(key);
        });
    });
}

void AppController::setBackupBeforeSync(const std::string &serial, bool backup)
{
    m_settings->setBackupBeforeSync(serial, backup);
    m_settings->sync();
    reloadKobos();
}

KoboBooksAdultFilter AppController::koboBooksAdultFilter() const
{
    KoboBooksAdultFilter filter;
    if (!m_parental || !m_parental->hidesAdult()) {
        return filter;
    }
    filter.active = true;
    // Without the library, adult series are unknown: Komga and Kobold books stay out.
    filter.unknown = m_allSeries.empty();
    for (const KomgaSeries &series : m_allSeries) {
        if (contains(m_adultSeries, series.id)) {
            filter.titles.insert(foldForComparison(series.title));
        }
    }
    return filter;
}

std::string AppController::renameKobo(const std::string &serial, const std::string &name)
{
    std::string errorString;
    if (!m_settings->renameKobo(serial, name, &errorString)) {
        return errorString;
    }
    m_settings->sync();
    reloadKobos();
    return {};
}

void AppController::setComicProfile(const std::string &serial, const std::string &profile)
{
    if (profile.empty()) {
        m_settings->clearComicProfileOverride(serial);
    } else {
        m_settings->setComicProfileOverride(serial, profile);
    }
    m_settings->sync();
    reloadKobos();
}

std::int64_t AppController::coverCacheSize() const
{
    return m_thumbnails->sizeBytes();
}

void AppController::clearCoverCache()
{
    m_thumbnails->clear();
    coverCacheChanged();
}

StringList AppController::comicProfiles() const
{
    return kccKoboProfiles();
}

} // namespace Kobold
