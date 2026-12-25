// SPDX-License-Identifier: MIT

#include "kobold-app.h"

#include "apikeystore.h"
#include "appcontroller.h"
#include "base/files.h"
#include "base/httpclient.h"
#include "base/i18n.h"
#include "base/image.h"
#include "base/json.h"
#include "base/text.h"
#include "kobold_version.h"
#include "settings.h"
#include "shelflibrary.h"
#include "thumbnailcache.h"

#include <array>
#include <atomic>
#include <bitset>
#include <cstdarg>
#include <deque>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace Kobold;

// --- Rows ---------------------------------------------------------------------------------

struct _KoboldItem {
    std::atomic<int> references{1};
    Json row;
};

struct _KoboldList {
    std::atomic<int> references{1};
    std::vector<KoboldItem *> items;
};

namespace
{
const Json *valueOf(const KoboldItem *item, const char *name)
{
    const auto found = item->row.find(name);
    if (found == item->row.end()) {
        g_critical("a row has no “%s”", name);
        return nullptr;
    }
    return &*found;
}

struct ListRelease {
    void operator()(KoboldList *list) const
    {
        kobold_list_unref(list);
    }
};
using ListPointer = std::unique_ptr<KoboldList, ListRelease>;

// The rows as a list that keeps the items of former that did not change.
KoboldList *makeList(Rows rows, const KoboldList *former)
{
    auto *const list = new KoboldList;
    list->items.reserve(rows.size());
    const std::size_t formerSize = former ? former->items.size() : 0;
    // Same rows at the start, and at the end when some were added or removed between.
    const auto formerAt = [&](std::size_t i) -> KoboldItem * {
        if (i < formerSize && former->items[i]->row == rows[i]) {
            return former->items[i];
        }
        const std::size_t fromEnd = rows.size() - i;
        if (rows.size() != formerSize && fromEnd <= formerSize && former->items[formerSize - fromEnd]->row == rows[i]) {
            return former->items[formerSize - fromEnd];
        }
        return nullptr;
    };
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (KoboldItem *const same = formerAt(i)) {
            list->items.push_back(kobold_item_ref(same));
        } else {
            auto *const item = new KoboldItem;
            item->row = std::move(rows[i]);
            list->items.push_back(item);
        }
    }
    return list;
}

std::string textOf(const char *text)
{
    return text ? text : "";
}

StringList textsOf(const char *const *texts)
{
    StringList list;
    for (; texts && *texts; ++texts) {
        list.push_back(*texts);
    }
    return list;
}
}

KoboldItem *kobold_item_ref(const KoboldItem *item)
{
    auto *const shared = const_cast<KoboldItem *>(item);
    ++shared->references;
    return shared;
}

void kobold_item_unref(KoboldItem *item)
{
    if (--item->references == 0) {
        delete item;
    }
}

const char *kobold_item_text(const KoboldItem *item, const char *name)
{
    const Json *const value = valueOf(item, name);
    if (!value || value->is_null()) {
        return "";
    }
    if (!value->is_string()) {
        g_critical("“%s” is not a text", name);
        return "";
    }
    return value->get_ref<const std::string &>().c_str();
}

gint64 kobold_item_number(const KoboldItem *item, const char *name)
{
    const Json *const value = valueOf(item, name);
    if (value && !value->is_number()) {
        g_critical("“%s” is not a number", name);
        return 0;
    }
    return value ? value->get<gint64>() : 0;
}

gboolean kobold_item_flag(const KoboldItem *item, const char *name)
{
    const Json *const value = valueOf(item, name);
    if (value && !value->is_boolean()) {
        g_critical("“%s” is not a boolean", name);
        return FALSE;
    }
    return value && value->get<bool>();
}

KoboldList *kobold_list_ref(KoboldList *list)
{
    ++list->references;
    return list;
}

void kobold_list_unref(KoboldList *list)
{
    if (list && --list->references == 0) {
        for (KoboldItem *const item : list->items) {
            kobold_item_unref(item);
        }
        delete list;
    }
}

guint kobold_list_size(const KoboldList *list)
{
    return guint(list->items.size());
}

const KoboldItem *kobold_list_get(const KoboldList *list, guint position)
{
    g_return_val_if_fail(position < list->items.size(), nullptr);
    return list->items[position];
}

// --- Texts --------------------------------------------------------------------------------

void kobold_translations_setup(void)
{
    I18n::setup();
}

const char *kobold_version(void)
{
    return KOBOLD_VERSION_STRING;
}

char *kobold_icons_folder(void)
{
    return g_strdup(I18n::runsFromBuildTree() ? KOBOLD_SOURCE_ICONS : KOBOLD_INSTALLED_ICONS);
}

char *kobold_format(const char *text, ...)
{
    std::vector<std::string> arguments;
    va_list list;
    va_start(list, text);
    while (const char *const argument = va_arg(list, const char *)) {
        arguments.push_back(argument);
    }
    va_end(list);
    return g_strdup(I18n::substituted(text, arguments).c_str());
}

char *kobold_check_volumes(const char *volumes)
{
    const std::string message = AppController::checkVolumes(textOf(volumes));
    return message.empty() ? nullptr : g_strdup(message.c_str());
}

const char *kobold_topic_name(KoboldTopic topic)
{
    static constexpr std::array<const char *, KOBOLD_N_TOPICS> names{
        "komga",           "kobo",            "library",          "content",       "selection",     "operation",     "settings",
        "covers",          "parental",        "shelf-scan",       "checks",        "kobo-books",    "editor",        "kobos",
        "sidebar",         "books",           "selection-groups", "selection-books", "local-files", "kept-books",    "log",
        "removal-questions", "diagnostics",   "shelves",          "genres",        "comic-profiles", "kobo-book-list", "kobo-history",
        "kobo-backups",    "editor-fields",   "lookup-results",   "lookup-comparison",
    };
    g_return_val_if_fail(topic < KOBOLD_N_TOPICS, nullptr);
    return names[topic];
}

// --- From the loop to the interface -------------------------------------------------------

namespace
{
// Calls functions in the main context of the interface, in order, as long as the KoboldApp exists.
class Mailbox : public std::enable_shared_from_this<Mailbox>
{
public:
    using Letter = std::function<void(KoboldApp *)>;

    explicit Mailbox(KoboldApp *app)
        : m_app(app)
        , m_context(g_main_context_ref_thread_default())
    {
    }
    ~Mailbox()
    {
        g_main_context_unref(m_context);
    }
    Mailbox(const Mailbox &) = delete;
    Mailbox &operator=(const Mailbox &) = delete;

    void post(Letter letter)
    {
        const std::lock_guard lock(m_mutex);
        m_letters.push_back(std::move(letter));
        if (m_scheduled) {
            return;
        }
        m_scheduled = true;
        GSource *const source = g_idle_source_new();
        g_source_set_priority(source, G_PRIORITY_DEFAULT);
        g_source_set_callback(source, &Mailbox::deliver, new std::shared_ptr<Mailbox>(shared_from_this()), [](gpointer data) {
            delete static_cast<std::shared_ptr<Mailbox> *>(data);
        });
        g_source_attach(source, m_context);
        g_source_unref(source);
    }
    // Delivers what was posted without waiting for the main context.
    void deliverNow()
    {
        std::shared_ptr<Mailbox> self = shared_from_this();
        deliver(&self);
    }
    // From the interface's thread.
    void close()
    {
        m_app = nullptr;
    }

private:
    static gboolean deliver(gpointer data)
    {
        const std::shared_ptr<Mailbox> self = *static_cast<std::shared_ptr<Mailbox> *>(data);
        std::deque<Letter> letters;
        {
            const std::lock_guard lock(self->m_mutex);
            letters.swap(self->m_letters);
            self->m_scheduled = false;
        }
        for (const Letter &letter : letters) {
            if (!self->m_app) {
                break;
            }
            // A callback may drop the last reference of the interface.
            KoboldApp *const app = KOBOLD_APP(g_object_ref(self->m_app));
            letter(app);
            g_object_unref(app);
        }
        return G_SOURCE_REMOVE;
    }

    KoboldApp *m_app;
    GMainContext *m_context;
    std::mutex m_mutex;
    std::deque<Letter> m_letters;
    bool m_scheduled = false;
};

// Who asked, as long as it exists. Read from the interface's thread only.
class Owner
{
public:
    explicit Owner(gpointer object)
    {
        g_weak_ref_init(&m_reference, object);
    }
    ~Owner()
    {
        g_weak_ref_clear(&m_reference);
    }
    Owner(const Owner &) = delete;
    Owner &operator=(const Owner &) = delete;

    template<typename Function>
    void with(Function function)
    {
        if (gpointer object = g_weak_ref_get(&m_reference)) {
            function(object);
            g_object_unref(object);
        }
    }

private:
    GWeakRef m_reference;
};

// Decodes covers a few at a time, the last asked for first: those are the ones on the screen.
class Covers
{
public:
    struct Request {
        std::string address;
        int height = 0;
        std::shared_ptr<GCancellable> cancellable;
        std::function<void(Image)> done;

        bool isCancelled() const
        {
            return cancellable && g_cancellable_is_cancelled(cancellable.get());
        }
    };

    Covers(ThumbnailCache *thumbnails, HttpClient *httpClient)
        : m_thumbnails(thumbnails)
        , m_httpClient(httpClient)
    {
    }

    void load(Request request)
    {
        m_waiting.push_back(std::move(request));
        startNext();
    }

private:
    static constexpr int MaxRunning = 6;
    static constexpr std::size_t MaxDownload = std::size_t(20) << 20;

    void startNext()
    {
        while (m_running < MaxRunning && !m_waiting.empty()) {
            const Request request = std::move(m_waiting.back());
            m_waiting.pop_back();
            if (request.isCancelled()) {
                continue;
            }
            ++m_running;
            read(request);
        }
    }

    void read(const Request &request)
    {
        const std::function<void(const std::string &)> decodeData = m_lifetime.guard([this, request](const std::string &data) {
            decode(request, [data]() {
                return Image::decode(data);
            });
        });
        const std::string &address = request.address;
        if (address.starts_with("file:")) {
            decode(request, [path = address.substr(5)]() {
                return Image::read(path);
            });
        } else if (address.starts_with("series/")) {
            m_thumbnails->thumbnail(ThumbnailCache::Kind::Series, address.substr(7), decodeData);
        } else if (address.starts_with("book/")) {
            m_thumbnails->thumbnail(ThumbnailCache::Kind::Book, address.substr(5), decodeData);
        } else if (address.starts_with("https://") || address.starts_with("http://")) {
            HttpRequest http;
            http.url = Url::parse(address);
            http.sameOriginOnly = false;
            http.maxBodySize = MaxDownload;
            m_httpClient->send(std::move(http), [decodeData](const HttpResponse &response) {
                decodeData(response.succeeded() ? response.body : std::string());
            });
        } else {
            finish(request, {});
        }
    }

    template<typename Read>
    void decode(const Request &request, Read read)
    {
        runInBackground(
            m_lifetime,
            [read, height = request.height]() {
                return read().scaledToHeight(height);
            },
            [this, request](Image image) {
                finish(request, std::move(image));
            });
    }

    void finish(const Request &request, Image image)
    {
        --m_running;
        request.done(std::move(image));
        startNext();
    }

    ThumbnailCache *m_thumbnails;
    HttpClient *m_httpClient;
    std::vector<Request> m_waiting;
    int m_running = 0;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

// --- The controllers, on their thread -----------------------------------------------------

class Core
{
public:
    Core(std::shared_ptr<Mailbox> mailbox, const std::string &icons)
        : m_mailbox(std::move(mailbox))
        , m_controller(&m_settings, &m_apiKeyStore, &m_httpClient)
        , m_covers(m_controller.thumbnails(), &m_httpClient)
    {
        m_controller.setIconsFolder(icons);
        // Tests: a local server in place of the online sources.
        const std::string lookupUrl = Files::environment("KOBOLD_LOOKUP_URL");
        if (!lookupUrl.empty()) {
            m_controller.shelfEditor()->setLookupBaseUrl(Url::parse(lookupUrl));
        }
        connectSignals();
        m_dirty.set();
        publish();
    }

    AppController &controller()
    {
        return m_controller;
    }
    ShelfEditController &editor()
    {
        return *m_controller.shelfEditor();
    }
    KoboBooksController &koboBooks()
    {
        return *m_controller.koboBooks();
    }
    Covers &covers()
    {
        return m_covers;
    }

    void post(Mailbox::Letter letter)
    {
        m_mailbox->post(std::move(letter));
    }
    // Reads the size of every cover: only when it is about to be shown.
    void measureCovers()
    {
        m_cacheSize = Text::dataSize(m_controller.coverCacheSize());
        mark({KOBOLD_TOPIC_COVERS});
    }
    // What an action changed goes out before its answer.
    void publishAll()
    {
        m_dirty.set();
        publish();
    }

private:
    using Topics = std::initializer_list<KoboldTopic>;

    void mark(Topics topics)
    {
        for (const KoboldTopic topic : topics) {
            m_dirty.set(topic);
        }
        if (!m_publishing) {
            m_publishing = true;
            m_lifetime.later([this]() {
                publish();
            });
        }
    }
    // An operation reports faster than anyone reads: its lines go out a few times a second.
    void markSlowly(Topics topics)
    {
        for (const KoboldTopic topic : topics) {
            m_slow.set(topic);
        }
        if (!m_slowTimer.isActive()) {
            m_slowTimer.start(std::chrono::milliseconds(80), [this]() {
                m_dirty |= m_slow;
                m_slow.reset();
                publish();
            });
        }
    }

    void follow(const Signal<> &signal, Topics topics)
    {
        const_cast<Signal<> &>(signal).connect([this, list = std::vector<KoboldTopic>(topics)]() {
            for (const KoboldTopic topic : list) {
                mark({topic});
            }
        });
    }
    void follow(const RowList &rows, KoboldTopic topic)
    {
        follow(rows.changed, {topic});
    }

    void connectSignals()
    {
        AppController &app = m_controller;
        follow(app.komgaChanged, {KOBOLD_TOPIC_KOMGA});
        follow(app.currentKoboChanged, {KOBOLD_TOPIC_KOBO, KOBOLD_TOPIC_SETTINGS});
        follow(app.koboSyncChanged, {KOBOLD_TOPIC_KOBO});
        follow(app.libraryChanged, {KOBOLD_TOPIC_LIBRARY, KOBOLD_TOPIC_CONTENT});
        follow(app.currentItemChanged, {KOBOLD_TOPIC_CONTENT});
        follow(app.selectionChanged, {KOBOLD_TOPIC_SELECTION, KOBOLD_TOPIC_CONTENT});
        follow(app.busyChanged, {KOBOLD_TOPIC_OPERATION});
        app.progressChanged.connect([this]() {
            markSlowly({KOBOLD_TOPIC_OPERATION});
        });
        const_cast<Signal<> &>(app.log().changed).connect([this]() {
            markSlowly({KOBOLD_TOPIC_LOG});
        });
        follow(app.coverStampChanged, {KOBOLD_TOPIC_COVERS});
        app.coverCacheChanged.connect([this]() {
            measureCovers();
        });
        follow(app.diagnosticsChanged, {KOBOLD_TOPIC_CHECKS});
        follow(app.appIconChanged, {KOBOLD_TOPIC_SETTINGS});
        follow(app.parentalChanged, {KOBOLD_TOPIC_PARENTAL, KOBOLD_TOPIC_GENRES});
        follow(app.shelvesChanged, {KOBOLD_TOPIC_SHELF_SCAN, KOBOLD_TOPIC_KOMGA, KOBOLD_TOPIC_SHELVES});
        follow(app.kobos(), KOBOLD_TOPIC_KOBOS);
        follow(app.sidebar(), KOBOLD_TOPIC_SIDEBAR);
        follow(app.books(), KOBOLD_TOPIC_BOOKS);
        follow(app.selectionGroups(), KOBOLD_TOPIC_SELECTION_GROUPS);
        follow(app.selectionBooks(), KOBOLD_TOPIC_SELECTION_BOOKS);
        follow(app.localFiles(), KOBOLD_TOPIC_LOCAL_FILES);
        follow(app.keptBooks(), KOBOLD_TOPIC_KEPT_BOOKS);
        follow(app.diagnostics(), KOBOLD_TOPIC_DIAGNOSTICS);
        follow(app.shelves(), KOBOLD_TOPIC_SHELVES);

        KoboBooksController &books = koboBooks();
        follow(books.koboChanged, {KOBOLD_TOPIC_KOBO_BOOKS});
        follow(books.busyChanged, {KOBOLD_TOPIC_KOBO_BOOKS});
        follow(books.resultChanged, {KOBOLD_TOPIC_KOBO_BOOKS});
        follow(books.booksChanged, {KOBOLD_TOPIC_KOBO_BOOKS});
        follow(books.books().changed, {KOBOLD_TOPIC_KOBO_BOOK_LIST, KOBOLD_TOPIC_KOBO_BOOKS});
        follow(books.history(), KOBOLD_TOPIC_KOBO_HISTORY);
        follow(books.backups(), KOBOLD_TOPIC_KOBO_BACKUPS);

        ShelfEditController &shelf = editor();
        follow(shelf.targetChanged, {KOBOLD_TOPIC_EDITOR});
        follow(shelf.busyChanged, {KOBOLD_TOPIC_EDITOR});
        follow(shelf.resultChanged, {KOBOLD_TOPIC_EDITOR});
        follow(shelf.comicVineKeyChanged, {KOBOLD_TOPIC_EDITOR});
        follow(shelf.fields(), KOBOLD_TOPIC_EDITOR_FIELDS);
        follow(shelf.results(), KOBOLD_TOPIC_LOOKUP_RESULTS);
        follow(shelf.comparison(), KOBOLD_TOPIC_LOOKUP_COMPARISON);

        app.mountResult.connect(sender(KOBOLD_EVENT_MOUNT));
        app.seriesSetOnConnect.connect(sender(KOBOLD_EVENT_SERIES_SET));
        app.parentalResult.connect(sender(KOBOLD_EVENT_PARENTAL));
        app.apiKeyResult.connect(sender(KOBOLD_EVENT_API_KEY));
        app.komgaCredentialsNeeded.connect([this]() {
            sendEvent(KOBOLD_EVENT_CREDENTIALS_NEEDED, true, {});
        });
        app.removalsToConfirm.connect([this]() {
            sendEvent(KOBOLD_EVENT_REMOVALS, true, {});
        });
        shelf.lookupFinished.connect([this](bool ok) {
            sendEvent(KOBOLD_EVENT_LOOKUP, ok, editor().errorString());
        });
    }

    std::function<void(bool, const std::string &)> sender(KoboldEvent event)
    {
        return [this, event](bool ok, const std::string &message) {
            sendEvent(event, ok, message);
        };
    }
    void sendEvent(KoboldEvent event, bool ok, const std::string &message);

    void publish();
    Rows rowsOf(KoboldTopic topic);

    std::shared_ptr<Mailbox> m_mailbox;
    Settings m_settings;
    ApiKeyStore m_apiKeyStore;
    HttpClient m_httpClient;
    AppController m_controller;
    Covers m_covers;
    std::string m_cacheSize;
    std::array<ListPointer, KOBOLD_N_TOPICS> m_sent;
    std::bitset<KOBOLD_N_TOPICS> m_dirty;
    std::bitset<KOBOLD_N_TOPICS> m_slow;
    bool m_publishing = false;
    Timer m_slowTimer;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

Rows Core::rowsOf(KoboldTopic topic)
{
    AppController &app = m_controller;
    ShelfEditController &shelf = editor();
    KoboBooksController &books = koboBooks();
    switch (topic) {
    case KOBOLD_TOPIC_KOMGA:
        return {Json{{"state", app.komgaState()},
                     {"message", app.komgaMessage()},
                     {"url", app.komgaUrl()},
                     {"email", app.userEmail()},
                     {"hasShelves", app.hasShelves()}}};
    case KOBOLD_TOPIC_KOBO:
        return {Json{{"serial", app.currentKobo()},
                     {"name", app.currentKoboName()},
                     {"connected", app.currentKoboConnected()},
                     {"mountable", app.currentKoboMountable()},
                     {"unknownUnmounted", app.unknownUnmountedCount()},
                     {"syncInstalled", app.currentKoboSyncInstalled()},
                     {"syncMessage", app.currentKoboSyncMessage()},
                     {"syncFix", app.currentKoboSyncFix()},
                     {"syncBusy", app.koboSyncBusy()},
                     {"syncResult", app.koboSyncResult()},
                     {"syncResultOk", app.koboSyncResultOk()}}};
    case KOBOLD_TOPIC_LIBRARY:
        return {Json{{"loading", app.libraryLoading()}}};
    case KOBOLD_TOPIC_CONTENT: {
        const Json item = app.currentItem();
        const std::string id = JsonValue::text(item, "id");
        return {Json{{"kind", JsonValue::text(item, "kind")},
                     {"id", id},
                     {"title", JsonValue::text(item, "title")},
                     {"details", JsonValue::text(item, "details")},
                     {"cover", JsonValue::text(item, "cover")},
                     {"followed", JsonValue::boolean(item, "followed")},
                     {"volumes", JsonValue::text(item, "volumes")},
                     {"loading", app.booksLoading()},
                     {"onShelf", ShelfLibrary::isShelfId(id)}}};
    }
    case KOBOLD_TOPIC_SELECTION:
        return {Json{{"count", app.selectionCount()}, {"hidden", app.hiddenSelectionCount()}, {"error", app.selectionError()}}};
    case KOBOLD_TOPIC_OPERATION:
        return {Json{{"busy", app.busy()},
                     {"title", app.operationTitle()},
                     {"step", app.currentStep()},
                     {"done", app.progressDone()},
                     {"total", app.progressTotal()},
                     {"dryRun", app.lastDryRun()},
                     {"exitCode", app.lastExitCode()},
                     {"wrote", app.lastSyncWrote()},
                     {"seriesPending", app.lastSeriesPending()},
                     {"number", app.operationNumber()},
                     {"failures", Text::join(app.failures(), "\n")},
                     {"failureCount", app.failures().size()}}};
    case KOBOLD_TOPIC_SETTINGS:
        return {Json{{"ejectAfterSync", app.ejectAfterSync()},
                     {"seriesOnConnect", app.seriesOnConnect()},
                     {"showSeriesSteps", app.showSeriesSteps()},
                     {"appIcon", app.appIcon()},
                     {"libraryParent", app.koboldLibraryParent()}}};
    case KOBOLD_TOPIC_COVERS:
        return {Json{{"stamp", app.coverStamp()}, {"cacheSize", m_cacheSize}}};
    case KOBOLD_TOPIC_PARENTAL:
        return {Json{{"enabled", app.parentalEnabled()},
                     {"locked", app.parentalLocked()},
                     {"ageLimit", app.parentalAgeLimit()},
                     {"keywords", Text::join(app.parentalKeywords(), ", ")},
                     {"autoLockMinutes", app.parentalAutoLockMinutes()}}};
    case KOBOLD_TOPIC_SHELF_SCAN:
        return {Json{{"scanning", app.shelfScanning()}, {"status", app.shelfScanStatus()}}};
    case KOBOLD_TOPIC_CHECKS:
        return {Json{{"running", app.diagnosticsRunning()}}};
    case KOBOLD_TOPIC_KOBO_BOOKS: {
        Json row{{"serial", books.serial()},
                 {"name", books.koboName()},
                 {"busy", books.busy()},
                 {"error", books.errorString()},
                 {"message", books.message()},
                 {"total", books.totalCount()},
                 {"hidden", books.hiddenCount()},
                 {"adult", books.adultCount()},
                 {"checked", books.checkedCount()}};
        for (const char *const action : {"hide", "show", "markRead", "markUnread", "delete"}) {
            row[action] = books.preview(action);
        }
        return {row};
    }
    case KOBOLD_TOPIC_EDITOR:
        return {Json{{"kind", shelf.kind()},
                     {"title", shelf.title()},
                     {"id", shelf.ids().empty() ? std::string() : shelf.ids().front()},
                     {"coverChoice", shelf.coverChoice()},
                     {"coverPage", shelf.coverPage()},
                     {"pageCount", shelf.pageCount()},
                     {"cover", shelf.coverUrl()},
                     {"busy", shelf.busy()},
                     {"error", shelf.errorString()},
                     {"message", shelf.message()},
                     {"lookupText", shelf.lookupText()},
                     {"hasComicVineKey", shelf.hasComicVineKey()}}};
    case KOBOLD_TOPIC_KOBOS:
        return app.kobos().items();
    case KOBOLD_TOPIC_SIDEBAR:
        return app.sidebar().items();
    case KOBOLD_TOPIC_BOOKS:
        return app.books().items();
    case KOBOLD_TOPIC_SELECTION_GROUPS:
        return app.selectionGroups().items();
    case KOBOLD_TOPIC_SELECTION_BOOKS:
        return app.selectionBooks().items();
    case KOBOLD_TOPIC_LOCAL_FILES:
        return app.localFiles().items();
    case KOBOLD_TOPIC_KEPT_BOOKS:
        return app.keptBooks().items();
    case KOBOLD_TOPIC_LOG:
        return app.log().items();
    case KOBOLD_TOPIC_REMOVAL_QUESTIONS:
        return app.removalQuestions();
    case KOBOLD_TOPIC_DIAGNOSTICS:
        return app.diagnostics().items();
    case KOBOLD_TOPIC_SHELVES:
        return app.shelves().items();
    case KOBOLD_TOPIC_GENRES:
        return app.komgaGenres();
    case KOBOLD_TOPIC_COMIC_PROFILES: {
        Rows rows;
        for (const std::string &profile : app.comicProfiles()) {
            rows.push_back(Json{{"name", profile}});
        }
        return rows;
    }
    case KOBOLD_TOPIC_KOBO_BOOK_LIST:
        return books.books().items();
    case KOBOLD_TOPIC_KOBO_HISTORY:
        return books.history().items();
    case KOBOLD_TOPIC_KOBO_BACKUPS:
        return books.backups().items();
    case KOBOLD_TOPIC_EDITOR_FIELDS:
        return shelf.fields().items();
    case KOBOLD_TOPIC_LOOKUP_RESULTS:
        return shelf.results().items();
    case KOBOLD_TOPIC_LOOKUP_COMPARISON:
        return shelf.comparison().items();
    case KOBOLD_N_TOPICS:
        break;
    }
    return {};
}
}

// --- The object of the interface ----------------------------------------------------------

struct _KoboldApp {
    GObject parent_instance;
    std::shared_ptr<Mailbox> *mailbox;
    std::thread *thread;
    // On its own thread; both are gone once the thread has ended.
    EventLoop *loop;
    Core *core;
    KoboldList *topics[KOBOLD_N_TOPICS];
};

G_DEFINE_FINAL_TYPE(KoboldApp, kobold_app, G_TYPE_OBJECT)

namespace
{
enum {
    SIGNAL_CHANGED,
    SIGNAL_EVENT,
    N_SIGNALS,
};
guint signals[N_SIGNALS];

void Core::sendEvent(KoboldEvent event, bool ok, const std::string &message)
{
    publishAll();
    post([event, ok, message](KoboldApp *app) {
        g_signal_emit(app, signals[SIGNAL_EVENT], 0, guint(event), gboolean(ok), message.c_str());
    });
}

void Core::publish()
{
    m_publishing = false;
    // What is sent now does not wait for the timer.
    m_dirty |= m_slow;
    m_slow.reset();
    m_slowTimer.stop();
    std::vector<std::pair<KoboldTopic, std::shared_ptr<KoboldList>>> changes;
    for (int i = 0; i < KOBOLD_N_TOPICS; ++i) {
        if (!m_dirty.test(std::size_t(i))) {
            continue;
        }
        const auto topic = KoboldTopic(i);
        ListPointer list(makeList(rowsOf(topic), m_sent[std::size_t(i)].get()));
        if (m_sent[std::size_t(i)] && m_sent[std::size_t(i)]->items == list->items) {
            continue;
        }
        m_sent[std::size_t(i)].reset(kobold_list_ref(list.get()));
        changes.emplace_back(topic, std::move(list));
    }
    m_dirty.reset();
    if (changes.empty()) {
        return;
    }
    // Every topic is up to date before the first signal: what reads several never sees half of a change.
    post([changes](KoboldApp *app) {
        for (const auto &[topic, list] : changes) {
            kobold_list_unref(app->topics[topic]);
            app->topics[topic] = kobold_list_ref(list.get());
        }
        for (const auto &[topic, list] : changes) {
            g_signal_emit(app, signals[SIGNAL_CHANGED], g_quark_from_static_string(kobold_topic_name(topic)), guint(topic));
        }
    });
}

// Runs action on the controllers' thread.
void queue(KoboldApp *self, std::function<void(Core &)> action)
{
    g_return_if_fail(KOBOLD_IS_APP(self));
    Core *const core = self->core;
    self->loop->post([core, action = std::move(action)]() {
        action(*core);
    });
}

// The same, for an action that returns an error message.
void queueWithReply(KoboldApp *self, gpointer owner, KoboldReply reply, std::function<std::string(Core &)> action)
{
    const auto asker = owner ? std::make_shared<Owner>(owner) : nullptr;
    queue(self, [asker, reply, action = std::move(action)](Core &core) {
        const std::string error = action(core);
        core.publishAll();
        if (asker && reply) {
            core.post([asker, reply, error](KoboldApp *) {
                asker->with([&](gpointer object) {
                    reply(object, error.empty() ? nullptr : error.c_str());
                });
            });
        }
    });
}

void dispose(GObject *object)
{
    KoboldApp *const self = KOBOLD_APP(object);
    if (self->thread) {
        (*self->mailbox)->close();
        self->loop->post([loop = self->loop]() {
            loop->quit();
        });
        self->thread->join();
        delete self->thread;
        self->thread = nullptr;
        delete self->mailbox;
        self->mailbox = nullptr;
    }
    for (KoboldList *&list : self->topics) {
        g_clear_pointer(&list, kobold_list_unref);
    }
    G_OBJECT_CLASS(kobold_app_parent_class)->dispose(object);
}
}

static void kobold_app_class_init(KoboldAppClass *klass)
{
    G_OBJECT_CLASS(klass)->dispose = dispose;
    signals[SIGNAL_CHANGED] = g_signal_new("changed", KOBOLD_TYPE_APP, GSignalFlags(G_SIGNAL_RUN_LAST | G_SIGNAL_DETAILED), 0, nullptr, nullptr, nullptr,
                                           G_TYPE_NONE, 1, G_TYPE_UINT);
    signals[SIGNAL_EVENT] = g_signal_new("event", KOBOLD_TYPE_APP, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 3, G_TYPE_UINT, G_TYPE_BOOLEAN,
                                         G_TYPE_STRING);
}

static void kobold_app_init(KoboldApp *self)
{
    for (KoboldList *&list : self->topics) {
        list = new KoboldList;
    }
}

KoboldApp *kobold_app_new(const char *icons)
{
    KoboldApp *const self = KOBOLD_APP(g_object_new(KOBOLD_TYPE_APP, nullptr));
    self->mailbox = new std::shared_ptr<Mailbox>(std::make_shared<Mailbox>(self));
    std::promise<void> ready;
    self->thread = new std::thread([self, &ready, mailbox = *self->mailbox, folder = textOf(icons)]() {
        EventLoop loop;
        Core core(mailbox, folder);
        self->loop = &loop;
        self->core = &core;
        ready.set_value();
        loop.run();
    });
    ready.get_future().wait();
    // The state at the start is there before anyone reads it.
    (*self->mailbox)->deliverNow();
    return self;
}

KoboldList *kobold_app_get(KoboldApp *self, KoboldTopic topic)
{
    g_return_val_if_fail(KOBOLD_IS_APP(self) && topic < KOBOLD_N_TOPICS, nullptr);
    return kobold_list_ref(self->topics[topic]);
}

const KoboldItem *kobold_app_get_state(KoboldApp *self, KoboldTopic topic)
{
    g_return_val_if_fail(KOBOLD_IS_APP(self) && topic <= KOBOLD_TOPIC_EDITOR, nullptr);
    return kobold_list_get(self->topics[topic], 0);
}

void kobold_app_load_cover(KoboldApp *self, const char *address, int height, GCancellable *cancellable, gpointer owner, KoboldCoverReply reply)
{
    const auto asker = std::make_shared<Owner>(owner);
    Covers::Request request;
    request.address = textOf(address);
    request.height = height;
    if (cancellable) {
        request.cancellable = std::shared_ptr<GCancellable>(G_CANCELLABLE(g_object_ref(cancellable)), g_object_unref);
    }
    queue(self, [asker, reply, request](Core &core) {
        Covers::Request asked = request;
        asked.done = [&core, asker, reply, cancelled = request.cancellable](Image image) {
            const auto shared = std::make_shared<Image>(std::move(image));
            core.post([asker, reply, cancelled, shared](KoboldApp *) {
                if (cancelled && g_cancellable_is_cancelled(cancelled.get())) {
                    return;
                }
                GBytes *pixels = shared->isEmpty() ? nullptr : g_bytes_new(shared->pixels.data(), shared->pixels.size());
                asker->with([&](gpointer object) {
                    reply(object, pixels, shared->width, shared->height);
                });
                g_clear_pointer(&pixels, g_bytes_unref);
            });
        };
        core.covers().load(std::move(asked));
    });
}

// --- Actions ------------------------------------------------------------------------------

void kobold_app_start(KoboldApp *self)
{
    queue(self, [](Core &core) {
        core.controller().start();
    });
}

void kobold_app_set_current_kobo(KoboldApp *self, const char *serial)
{
    queue(self, [serial = textOf(serial)](Core &core) {
        core.controller().setCurrentKobo(serial);
    });
}

void kobold_app_reload_kobos(KoboldApp *self)
{
    queue(self, [](Core &core) {
        core.controller().reloadKobos();
    });
}

void kobold_app_mount_kobo(KoboldApp *self, const char *serial)
{
    queue(self, [serial = textOf(serial)](Core &core) {
        core.controller().mountKobo(serial);
    });
}

void kobold_app_eject_kobo(KoboldApp *self, const char *serial)
{
    queue(self, [serial = textOf(serial)](Core &core) {
        core.controller().ejectKobo(serial);
    });
}

void kobold_app_rename_kobo(KoboldApp *self, const char *serial, const char *name, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [serial = textOf(serial), name = textOf(name)](Core &core) {
        return core.controller().renameKobo(serial, name);
    });
}

void kobold_app_set_comic_profile(KoboldApp *self, const char *serial, const char *profile)
{
    queue(self, [serial = textOf(serial), profile = textOf(profile)](Core &core) {
        core.controller().setComicProfile(serial, profile);
    });
}

void kobold_app_set_backup_before_sync(KoboldApp *self, const char *serial, gboolean backup)
{
    queue(self, [serial = textOf(serial), backup](Core &core) {
        core.controller().setBackupBeforeSync(serial, backup);
    });
}

void kobold_app_run_kobo_sync(KoboldApp *self, const char *serial, const char *action)
{
    queue(self, [serial = textOf(serial), action = textOf(action)](Core &core) {
        core.controller().runKoboSync(serial, action);
    });
}

void kobold_app_provide_credentials(KoboldApp *self, const char *email, const char *password)
{
    queue(self, [email = textOf(email), password = textOf(password)](Core &core) {
        core.controller().provideKomgaCredentials(email, password);
    });
}

void kobold_app_cancel_credentials(KoboldApp *self)
{
    queue(self, [](Core &core) {
        core.controller().cancelKomgaCredentials();
    });
}

void kobold_app_reload_library(KoboldApp *self)
{
    queue(self, [](Core &core) {
        core.controller().reloadLibrary();
    });
}

void kobold_app_search(KoboldApp *self, const char *text)
{
    queue(self, [text = textOf(text)](Core &core) {
        core.controller().setSeriesSearch(text);
    });
}

void kobold_app_toggle_section(KoboldApp *self, const char *id)
{
    queue(self, [id = textOf(id)](Core &core) {
        core.controller().toggleSection(id);
    });
}

void kobold_app_open_item(KoboldApp *self, const char *kind, const char *id)
{
    queue(self, [kind = textOf(kind), id = textOf(id)](Core &core) {
        core.controller().openItem(kind, id);
    });
}

void kobold_app_follow_current(KoboldApp *self, gboolean followed, const char *volumes, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [followed, volumes = textOf(volumes)](Core &core) {
        return core.controller().setCurrentItemFollowed(followed, volumes);
    });
}

void kobold_app_follow_series(KoboldApp *self, const char *id, gboolean followed, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [id = textOf(id), followed](Core &core) {
        return core.controller().setSeriesFollowed(id, followed);
    });
}

void kobold_app_select_book(KoboldApp *self, const char *id, gboolean selected, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [id = textOf(id), selected](Core &core) {
        return core.controller().setBookSelected(id, selected);
    });
}

void kobold_app_remove_selected(KoboldApp *self, const char *kind, const char *id, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [kind = textOf(kind), id = textOf(id)](Core &core) {
        return core.controller().removeFromSelection(kind, id);
    });
}

void kobold_app_add_local_files(KoboldApp *self, const char *const *paths, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [paths = textsOf(paths)](Core &core) {
        return core.controller().addLocalFiles(paths);
    });
}

void kobold_app_remove_local_file(KoboldApp *self, const char *path, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [path = textOf(path)](Core &core) {
        return core.controller().removeLocalFile(path);
    });
}

void kobold_app_remove_kept_book(KoboldApp *self, const char *id, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [id = textOf(id)](Core &core) {
        return core.controller().removeKeptBook(id);
    });
}

void kobold_app_sync(KoboldApp *self, gboolean dry_run)
{
    queue(self, [dry_run](Core &core) {
        core.controller().sync(dry_run);
    });
}

void kobold_app_sync_all(KoboldApp *self, gboolean dry_run)
{
    queue(self, [dry_run](Core &core) {
        core.controller().syncAll(dry_run);
    });
}

void kobold_app_send_progress(KoboldApp *self, gboolean dry_run)
{
    queue(self, [dry_run](Core &core) {
        core.controller().pullProgress(dry_run);
    });
}

void kobold_app_answer_removals(KoboldApp *self, const char *const *removed)
{
    queue(self, [removed = textsOf(removed)](Core &core) {
        std::map<std::string, bool> answers;
        for (const Json &question : core.controller().removalQuestions()) {
            answers[JsonValue::text(question, "bookId")] = false;
        }
        for (const std::string &id : removed) {
            answers[id] = true;
        }
        core.controller().answerRemovals(answers);
    });
}

void kobold_app_cancel_removals(KoboldApp *self)
{
    queue(self, [](Core &core) {
        core.controller().cancelRemovals();
    });
}

void kobold_app_set_komga_url(KoboldApp *self, const char *url, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [url = textOf(url)](Core &core) {
        return core.controller().setKomgaUrl(url);
    });
}

void kobold_app_save_api_key(KoboldApp *self, const char *key)
{
    queue(self, [key = textOf(key)](Core &core) {
        core.controller().checkAndSaveApiKey(key);
    });
}

void kobold_app_set_eject_after_sync(KoboldApp *self, gboolean eject)
{
    queue(self, [eject](Core &core) {
        core.controller().setEjectAfterSync(eject);
    });
}

void kobold_app_set_series_on_connect(KoboldApp *self, gboolean on)
{
    queue(self, [on](Core &core) {
        core.controller().setSeriesOnConnect(on);
    });
}

void kobold_app_set_show_series_steps(KoboldApp *self, gboolean show)
{
    queue(self, [show](Core &core) {
        core.controller().setShowSeriesSteps(show);
    });
}

void kobold_app_clear_cover_cache(KoboldApp *self)
{
    queue(self, [](Core &core) {
        core.controller().clearCoverCache();
    });
}

void kobold_app_measure_covers(KoboldApp *self)
{
    queue(self, [](Core &core) {
        core.measureCovers();
    });
}

void kobold_app_set_icon(KoboldApp *self, const char *icon)
{
    queue(self, [icon = textOf(icon)](Core &core) {
        core.controller().setAppIcon(icon);
    });
}

void kobold_app_run_checks(KoboldApp *self)
{
    queue(self, [](Core &core) {
        core.controller().runDiagnostics();
    });
}

void kobold_app_unlock_parental(KoboldApp *self, const char *pin)
{
    queue(self, [pin = textOf(pin)](Core &core) {
        core.controller().unlockParental(pin);
    });
}

void kobold_app_enable_parental(KoboldApp *self, const char *pin)
{
    queue(self, [pin = textOf(pin)](Core &core) {
        core.controller().enableParental(pin);
    });
}

void kobold_app_disable_parental(KoboldApp *self, const char *pin)
{
    queue(self, [pin = textOf(pin)](Core &core) {
        core.controller().disableParental(pin);
    });
}

void kobold_app_lock_parental(KoboldApp *self)
{
    queue(self, [](Core &core) {
        core.controller().lockParental();
    });
}

void kobold_app_touch(KoboldApp *self)
{
    queue(self, [](Core &core) {
        core.controller().touch();
    });
}

void kobold_app_set_parental_rules(KoboldApp *self, int age_limit, const char *keywords, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [age_limit, keywords = textOf(keywords)](Core &core) {
        StringList words;
        for (const std::string &word : Text::splitNonEmpty(keywords, ',')) {
            const std::string trimmed = Text::trimmed(word);
            if (!trimmed.empty()) {
                words.push_back(trimmed);
            }
        }
        return core.controller().setParentalRules(age_limit, words);
    });
}

void kobold_app_set_auto_lock(KoboldApp *self, int minutes)
{
    queue(self, [minutes](Core &core) {
        core.controller().setParentalAutoLockMinutes(minutes);
    });
}

void kobold_app_load_genres(KoboldApp *self)
{
    queue(self, [](Core &core) {
        core.controller().loadKomgaGenres();
    });
}

void kobold_app_add_shelf(KoboldApp *self, const char *name, const char *path, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [name = textOf(name), path = textOf(path)](Core &core) {
        return core.controller().addShelf(name, path);
    });
}

void kobold_app_create_library(KoboldApp *self, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [](Core &core) {
        return core.controller().createKoboldLibrary();
    });
}

void kobold_app_rename_shelf(KoboldApp *self, gint64 id, const char *name, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [id, name = textOf(name)](Core &core) {
        return core.controller().renameShelf(id, name);
    });
}

void kobold_app_remove_shelf(KoboldApp *self, gint64 id)
{
    queue(self, [id](Core &core) {
        core.controller().removeShelf(id);
    });
}

void kobold_app_scan_shelf(KoboldApp *self, gint64 id)
{
    queue(self, [id](Core &core) {
        core.controller().scanShelf(id);
    });
}

void kobold_app_export_edits(KoboldApp *self, const char *path, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [path = textOf(path)](Core &core) {
        return core.editor().exportEdits(path);
    });
}

void kobold_app_import_edits(KoboldApp *self, const char *path, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [path = textOf(path)](Core &core) {
        return core.editor().importEdits(path);
    });
}

void kobold_app_load_comicvine_key(KoboldApp *self)
{
    queue(self, [](Core &core) {
        core.editor().loadComicVineKey();
    });
}

void kobold_app_save_comicvine_key(KoboldApp *self, const char *key)
{
    queue(self, [key = textOf(key)](Core &core) {
        core.editor().setComicVineKey(key);
    });
}

void kobold_app_edit_book(KoboldApp *self, const char *id, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [id = textOf(id)](Core &core) {
        return core.editor().openBooks({id});
    });
}

void kobold_app_edit_series(KoboldApp *self, const char *id, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [id = textOf(id)](Core &core) {
        return core.editor().openSeries(id);
    });
}

void kobold_app_edit_volumes(KoboldApp *self, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [](Core &core) {
        const StringList ids = core.editor().ids();
        return ids.empty() ? std::string() : core.editor().openBooks(core.controller().seriesBookIds(ids.front()));
    });
}

void kobold_app_save_fields(KoboldApp *self, const char *const *fields, const char *const *values, gpointer owner, KoboldReply reply)
{
    std::map<std::string, std::string> edits;
    for (; *fields && *values; ++fields, ++values) {
        edits[*fields] = *values;
    }
    queueWithReply(self, owner, reply, [edits](Core &core) {
        return core.editor().save(edits);
    });
}

void kobold_app_clear_field(KoboldApp *self, const char *field, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [field = textOf(field)](Core &core) {
        return core.editor().clear(field);
    });
}

void kobold_app_set_cover_page(KoboldApp *self, int page, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [page](Core &core) {
        return core.editor().setCoverPage(page);
    });
}

void kobold_app_set_cover_image(KoboldApp *self, const char *path, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [path = textOf(path)](Core &core) {
        return core.editor().setCoverImage(path);
    });
}

void kobold_app_reset_cover(KoboldApp *self, gpointer owner, KoboldReply reply)
{
    queueWithReply(self, owner, reply, [](Core &core) {
        return core.editor().resetCover();
    });
}

void kobold_app_lookup(KoboldApp *self, const char *text)
{
    queue(self, [text = textOf(text)](Core &core) {
        core.editor().search(text);
    });
}

void kobold_app_choose_result(KoboldApp *self, guint position)
{
    queue(self, [position](Core &core) {
        core.editor().choose(int(position));
    });
}

void kobold_app_check_field(KoboldApp *self, const char *field, gboolean checked)
{
    queue(self, [field = textOf(field), checked](Core &core) {
        core.editor().setCompared(field, checked);
    });
}

void kobold_app_apply_lookup(KoboldApp *self, gboolean to_volumes)
{
    queue(self, [to_volumes](Core &core) {
        core.editor().applyLookup(to_volumes);
    });
}

void kobold_app_open_kobo_books(KoboldApp *self, const char *serial)
{
    queue(self, [serial = textOf(serial)](Core &core) {
        core.koboBooks().open(serial);
    });
}

void kobold_app_reload_kobo_books(KoboldApp *self)
{
    queue(self, [](Core &core) {
        core.koboBooks().reload();
    });
}

void kobold_app_filter_kobo_books(KoboldApp *self, const char *text, const char *origin, const char *visibility)
{
    queue(self, [text = textOf(text), origin = textOf(origin), visibility = textOf(visibility)](Core &core) {
        core.koboBooks().setFilterText(text);
        core.koboBooks().setFilterOrigin(origin);
        core.koboBooks().setFilterVisibility(visibility);
    });
}

void kobold_app_check_kobo_book(KoboldApp *self, const char *id, gboolean checked)
{
    queue(self, [id = textOf(id), checked](Core &core) {
        core.koboBooks().setChecked(id, checked);
    });
}

void kobold_app_check_kobo_books(KoboldApp *self, gboolean checked)
{
    queue(self, [checked](Core &core) {
        core.koboBooks().checkShown(checked);
    });
}

void kobold_app_change_kobo_books(KoboldApp *self, const char *action)
{
    queue(self, [action = textOf(action)](Core &core) {
        core.koboBooks().apply(action);
    });
}

void kobold_app_undo_kobo_change(KoboldApp *self, const char *batch)
{
    queue(self, [batch = textOf(batch)](Core &core) {
        core.koboBooks().undo(batch);
    });
}

void kobold_app_restore_kobo_backup(KoboldApp *self, const char *path)
{
    queue(self, [path = textOf(path)](Core &core) {
        core.koboBooks().restore(path);
    });
}
