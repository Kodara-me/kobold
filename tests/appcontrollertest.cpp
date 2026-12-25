// SPDX-License-Identifier: MIT

#include "appcontroller.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/text.h"
#include "base/httpclient.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <map>
#include <string>
#include <vector>
#include "apikeystore.h"
#include "support/fakehttpserver.h"
#include "memorykeystore.h"
#include "kobobooksfixture.h"
#include "manifest.h"
#include "parentallock.h"
#include "shelfdatabase.h"
#include "selectionstore.h"
#include "settings.h"


using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
std::string page(const Rows &content)
{
    return toCompactJson(Json::object({{"content", content}, {"last", true}}));
}

Json series(const std::string &id, const std::string &title, const std::string &libraryId)
{
    return Json::object({{"id", id},
                       {"libraryId", libraryId},
                       {"booksCount", 3},
                       {"metadata", Json::object({{"title", title}})}});
}

Json book(const std::string &id, const std::string &seriesId, double number)
{
    return Json::object({{"id", id},
                       {"seriesId", seriesId},
                       {"seriesTitle", seriesId},
                       {"media",
                        Json::object({{"mediaType", "application/zip"}, {"status", "READY"}})},
                       {"metadata", Json::object({{"title", id}, {"numberSort", number}})}});
}

void makeKobo(const std::string &root, const std::string &serial, int productId)
{
    Files::createFolders(root + "/.kobo");
    writeFile(root + "/.kobo/KoboReader.sqlite");
    writeFile(root + "/.kobo/version", formatted("%1,1,2,3,4,00000000-0000-0000-0000-000000000%2\n", serial, productId));
}

// What a signal with an outcome and a message said, in order.
struct Answers {
    std::vector<std::pair<bool, std::string>> list;

    std::function<void(bool, const std::string &)> recorder()
    {
        return [this](bool ok, const std::string &message) {
            list.push_back({ok, message});
        };
    }
    std::size_t size() const
    {
        return list.size();
    }
};
}

// Volumes in memory (SPEC-MOUNT.md): nothing real is ever mounted or ejected.
class FakeVolumes : public VolumeBackend
{
public:
    std::vector<KoboVolume> list;
    StringList calls;

    std::vector<KoboVolume> volumes() const override
    {
        return list;
    }
    void mount(const std::string &udi, Done done) override
    {
        calls.push_back("mount");
        for (KoboVolume &volume : list) {
            if (volume.udi == udi) {
                volume.mounted = true;
            }
        }
        done(true, std::string());
    }
    void unmount(const std::string &, Done done) override
    {
        calls.push_back("unmount");
        done(true, std::string());
    }
    void powerOff(const std::string &, Done done) override
    {
        calls.push_back("power off");
        done(true, std::string());
    }
};

Files::TemporaryFolder m_dir;
std::unique_ptr<FakeHttpServer> m_server;
std::unique_ptr<HttpClient> m_httpClient;
std::unique_ptr<Settings> m_settings;
std::unique_ptr<ApiKeyStore> m_apiKeyStore;
std::unique_ptr<AppController> m_controller;

std::string seriesIdTitled(const std::string &title)
{
    for (const Json &row : m_controller->series().items()) {
        if (JsonValue::text(row, "title") == title) {
            return JsonValue::text(row, "id");
        }
    }
    return {};
}

bool hasSeriesTitled(const std::string &title)
{
    return !seriesIdTitled(title).empty();
}

Json fieldRow(ShelfEditController *editor, const std::string &field)
{
    for (const Json &row : editor->fields().items()) {
        if (JsonValue::text(row, "field") == field) {
            return row;
        }
    }
    return {};
}

bool hasSeries(const std::string &id)
{
    for (const Json &row : m_controller->series().items()) {
        if (JsonValue::text(row, "id") == id) {
            return true;
        }
    }
    return false;
}

StringList bookStates()
{
    StringList states;
    for (const Json &row : m_controller->books().items()) {
        states.push_back(JsonValue::text(row, "selection"));
    }
    return states;
}

SETUP
{
    Files::removeAll((Files::dataFolder() + "/kobold"));

    const std::string media = m_dir.filePath("media");
    Files::removeAll(media);
    makeKobo(media + "/KOBOeReader", "CLARA", 386);
    setEnvironment("KOBOLD_MEDIA_ROOT", media);

    m_server = std::make_unique<FakeHttpServer>();
    m_server->setResponse("GET /api/v2/users/me", {200, R"({"id": "U", "email": "reader@example.com"})"});
    m_server->setResponse("GET /api/v1/libraries", {200, R"([{"id": "L1", "name": "Manga"}, {"id": "L2", "name": "Marvel"}])"});
    m_server->setResponse("POST /api/v1/series/list",
                          {200,
                           page({series("NARUTO", "Naruto", "L1"),
                                 series("AVENGERS", "Avengers", "L2")})});
    m_server->setResponse("GET /api/v1/collections", {200, page({})});
    m_server->setResponse("GET /api/v1/readlists", {200, page({})});
    m_server->setResponse("GET /api/v1/series/NARUTO",
                          {200, toCompactJson(series("NARUTO", "Naruto", "L1"))});
    m_server->setResponse("GET /api/v1/books/N1", {200, toCompactJson(book("N1", "NARUTO", 1))});
    m_server->setHandler("POST /api/v1/books/list", [](const FakeHttpServer::Request &) {
        return FakeHttpServer::Response{200,
                                        page({book("N1", "NARUTO", 1),
                                              book("N2", "NARUTO", 2),
                                              book("N3", "NARUTO", 3)})};
    });

    Files::remove(m_dir.filePath("koboldrc"));
    m_settings = std::make_unique<Settings>(m_dir.filePath("koboldrc"));
    std::string error;
    CHECK(m_settings->setKomgaUrl(m_server->url().toString(), &error));
    m_httpClient = std::make_unique<HttpClient>();
    m_apiKeyStore = std::make_unique<ApiKeyStore>("kobold-test-unused", "unused");
    m_controller = std::make_unique<AppController>(m_settings.get(), m_apiKeyStore.get(), m_httpClient.get());

    m_controller->reloadKobos();
    m_controller->connectWithKey("key");
    WAIT_FOR(m_controller->komgaState() == "ready");
    WAIT_FOR(m_controller->series().size() == 2);
}

CLEANUP
{
    m_controller.reset();
    m_apiKeyStore.reset();
    m_httpClient.reset();
    m_settings.reset();
    m_server.reset();
    Files::removeAll((Files::dataFolder() + "/kobold"));
}

// PAC 3, 5: adult series are hidden while locked, with the library left empty; nothing
// about the selection changes.
TEST(parentalHidesAdultSeries)
{
    Json adultByGenre = series("LANT", "Lanterns", "L3");
    Json metadata = JsonValue::object(adultByGenre, "metadata");
    metadata["genres"] = Json{"erotica & hentai"};
    adultByGenre["metadata"] = metadata;
    Json adultByAge = series("BERSERK", "Berserk", "L1");
    metadata = JsonValue::object(adultByAge, "metadata");
    metadata["ageRating"] = 18;
    adultByAge["metadata"] = metadata;
    m_server->setResponse("GET /api/v1/libraries", {200, R"([{"id": "L1", "name": "Manga"}, {"id": "L3", "name": "Hentai"}])"});
    m_server->setResponse("POST /api/v1/series/list",
                          {200, page({series("NARUTO", "Naruto", "L1"), adultByGenre, adultByAge})});

    m_server->setResponse("GET /api/v1/readlists", {200, page({Json::object({{"id", "RL1"},
                                                                           {"name", "Late Night"},
                                                                           {"bookIds", Json{"Z1"}}})})});
    m_server->setResponse("GET /api/v1/readlists/RL1/books", {200, page({book("Z1", "LANT", 1)})});

    std::map<std::string, std::string> keys;
    m_controller->setParentalPinStore(std::make_unique<MemoryKeyStore>(&keys, ParentalLock::PinEntry));
    m_controller->reloadLibrary();
    WAIT_FOR(m_controller->series().size() == 3);

    const auto sidebarIds = []() {
        StringList ids;
        for (const Json &row : m_controller->sidebar().items()) {
            ids.push_back(JsonValue::text(row, "id"));
        }
        return ids;
    };
    CHECK(contains(sidebarIds(), "library:L3"));

    Answers result;
    m_controller->parentalResult.connect(result.recorder());
    m_controller->enableParental("2468");
    WAIT_FOR(result.size() == 1);
    CHECK(result.list.front().first);
    CHECK(m_controller->parentalLocked());

    EQUAL(m_controller->series().size(), 1);
    CHECK(!contains(sidebarIds(), "library:L3"));
    // A read list of adult books only is hidden too.
    WAIT_FOR(m_controller->readLists().size() == 0);
    CHECK(contains(sidebarIds(), "library:L1"));
    CHECK(!contains(sidebarIds(), "BERSERK"));
    const HiddenContent hidden = m_controller->hiddenContent();
    CHECK(contains(hidden.seriesIds, "LANT"));
    CHECK(contains(hidden.seriesIds, "BERSERK"));

    // An adult series cannot be opened while locked.
    m_controller->openItem("series", "LANT");
    CHECK(JsonValue::text(m_controller->currentItem(), "id") != "LANT");

    m_controller->unlockParental("2468");
    WAIT_FOR(result.size() == 2);
    CHECK(!m_controller->parentalLocked());
    EQUAL(m_controller->series().size(), 3);
    CHECK(contains(sidebarIds(), "library:L3"));
    CHECK(m_controller->hiddenContent().isEmpty());
    EQUAL(m_controller->readLists().size(), 1);
}

// PAC 3: while locked, changing the selection never shows an adult entry, not even for the
// moment Komga takes to answer.
TEST(lockedSelectionNeverFlashesAdultEntries)
{
    Json adult = series("LANT", "Lanterns", "L1");
    Json metadata = JsonValue::object(adult, "metadata");
    metadata["genres"] = Json{"erotica & hentai"};
    adult["metadata"] = metadata;
    m_server->setResponse("POST /api/v1/series/list", {200, page({series("NARUTO", "Naruto", "L1"), adult})});
    m_server->setResponse("GET /api/v1/series/LANT", {200, toCompactJson(adult)});
    m_server->setResponse("GET /api/v1/books/Z1", {200, toCompactJson(book("Z1", "LANT", 1))});
    m_server->setResponse("GET /api/v1/books/N3", {200, toCompactJson(book("N3", "NARUTO", 3))});

    std::map<std::string, std::string> keys;
    m_controller->setParentalPinStore(std::make_unique<MemoryKeyStore>(&keys, ParentalLock::PinEntry));
    m_controller->reloadLibrary();
    // The former list also has two series: wait for the new one.
    WAIT_FOR(hasSeries("LANT"));
    // An adult book and series already selected on this Kobo, before locking.
    EQUAL(m_controller->setBookSelected("Z1", true), std::string());
    EQUAL(m_controller->setSeriesFollowed("LANT", true, std::string()), std::string());
    WAIT_FOR(m_controller->selectionGroups().size() == 1);
    Answers result;
    m_controller->parentalResult.connect(result.recorder());
    m_controller->enableParental("2468");
    WAIT_FOR(result.size() == 1);
    CHECK(m_controller->parentalLocked());
    WAIT_FOR(m_controller->hiddenSelectionCount() == 2);

    StringList seen;
    const auto record = [&seen]() {
        for (const Json &row : m_controller->selectionBooks().items()) {
            seen.push_back(JsonValue::text(row, "id"));
        }
        for (const Json &row : m_controller->selectionGroups().items()) {
            seen.push_back(JsonValue::text(row, "id"));
        }
    };
    const_cast<RowList &>(m_controller->selectionBooks()).changed.connect(record);
    const_cast<RowList &>(m_controller->selectionGroups()).changed.connect(record);

    m_controller->openSeries("NARUTO");
    WAIT_FOR(m_controller->books().size() == 3);
    EQUAL(m_controller->setBookSelected("N3", true), std::string());
    WAIT_FOR(m_controller->selectionBooks().size() == 1);
    WAIT_FOR(m_controller->hiddenSelectionCount() == 2);
    CHECK_WITH(!contains(seen, "Z1"), Text::join(seen, " "));
    CHECK_WITH(!contains(seen, "LANT"), Text::join(seen, " "));
    CHECK(contains(seen, "N3"));
}

// SPEC-KOBO-BOOKS.md §6 (KBAC 1–3): the books of a Kobo, hidden then shown again; adult
// ones left out while parental control is locked.
TEST(managesTheBooksOnAKobo)
{
    const std::string root = m_dir.filePath("media/KOBOeReader");
    Files::remove(root + "/.kobo/KoboReader.sqlite");
    createKoboBooksDatabase(root);
    Files::createFolders(root + "/Books");
    writeFile(root + "/Books/Other.epub");

    KoboBooksController *books = m_controller->koboBooks();
    books->open("CLARA");
    WAIT_FOR(books->totalCount() == 3);
    WAIT_FOR(!books->busy());
    EQUAL(books->koboName(), JsonValue::text(m_controller->kobos().items().at(0), "name"));

    books->setChecked(StoreBook, true);
    books->setChecked(OtherFile, true);
    EQUAL(books->checkedCount(), 2);
    EQUAL(books->preview("hide"), "2 books will be hidden.");
    EQUAL(books->preview("show"), std::string());
    books->apply("hide");
    WAIT_FOR(books->hiddenCount() == 2);
    WAIT_FOR(!books->busy());
    CHECK_WITH(books->errorString().empty(), books->errorString());
    EQUAL(books->checkedCount(), 0);
    EQUAL(books->history().size(), 1);
    EQUAL(books->backups().size(), 1);
    CHECK(Files::exists(root + "/.kobold/hidden/Books/Other.epub"));

    books->setFilterVisibility("hidden");
    EQUAL(books->books().size(), 2);
    books->setFilterVisibility(std::string());
    books->setFilterOrigin("store");
    EQUAL(books->books().size(), 1);
    books->setFilterOrigin(std::string());

    books->undo(JsonValue::text(books->history().items().at(0), "batch"));
    WAIT_FOR(books->hiddenCount() == 0);
    WAIT_FOR(!books->busy());
    EQUAL(books->history().size(), 2);
    CHECK(JsonValue::boolean(books->history().items().at(0), "isUndo"));
    CHECK(JsonValue::boolean(books->history().items().at(1), "undone"));

    // The Komga book of an adult series is left out while locked.
    Json adult = series("LANT", "Lanterns", "L1");
    Json metadata = JsonValue::object(adult, "metadata");
    metadata["genres"] = Json{"erotica & hentai"};
    adult["metadata"] = metadata;
    m_server->setResponse("POST /api/v1/series/list", {200, page({series("NARUTO", "Naruto", "L1"), adult})});
    std::map<std::string, std::string> keys;
    m_controller->setParentalPinStore(std::make_unique<MemoryKeyStore>(&keys, ParentalLock::PinEntry));
    m_controller->reloadLibrary();
    // The former list also has two series: wait for the new one.
    WAIT_FOR(hasSeries("LANT"));
    Answers result;
    m_controller->parentalResult.connect(result.recorder());
    m_controller->enableParental("2468");
    WAIT_FOR(result.size() == 1);
    books->reload();
    WAIT_FOR(books->adultCount() == 1);
    EQUAL(books->totalCount(), 2);
}

// SPEC-KOBO-BOOKS.md §3.2: a Kobo connected with books it imported since the last sync gets
// their series from the manifest, without a sync, and the user is told.
TEST(setsSeriesOnConnection)
{
    const std::string root = m_dir.filePath("media/KOBOeReader3");
    makeKobo(root, "SAGE", 387);
    Files::remove(root + "/.kobo/KoboReader.sqlite");
    const std::string database = root + "/.kobo/KoboReader.sqlite";
    execute(database, "CREATE TABLE content (ContentID TEXT, ContentType TEXT, Title TEXT, Series TEXT, SeriesNumber TEXT, "
                                          "SeriesID TEXT, SeriesNumberFloat REAL)");
    execute(database, "INSERT INTO content VALUES ('file:///mnt/onboard/kobold/A - Asterix 3.kepub.epub', '6', 'Asterix 3', '', '', '', 0)");
    Manifest manifest(root);
    CHECK(manifest.load());
    ManifestEntry entry;
    entry.komgaBookId = "AST3";
    entry.path = "kobold/A - Asterix 3.kepub.epub";
    entry.series = "Astérix";
    entry.seriesNumber = 3;
    manifest.upsert(entry);
    CHECK(manifest.save());

    Answers told;
    m_controller->seriesSetOnConnect.connect(told.recorder());
    m_controller->reloadKobos();
    WAIT_FOR(told.size() == 1);
    CHECK(told.list.front().first);
    CHECK_WITH(contains(told.list.front().second, "1 book"), told.list.front().second);
    EQUAL(selected(database, "SELECT SeriesID FROM content"), "Astérix");
    EQUAL(selected(database, "SELECT SeriesNumber FROM content"), "3");
    // Once per connection: reloading says nothing more.
    m_controller->reloadKobos();
    pause(std::chrono::milliseconds(300));
    EQUAL(told.size(), 1);
    Files::removeAll(root);
}

// A Kobo plugged in, then unplugged, shows up and goes by itself.
TEST(kobosRefreshByThemselves)
{
    EQUAL(m_controller->kobos().size(), 1);
    const std::string second = m_dir.filePath("media/KOBOeReader2");
    makeKobo(second, "ELIPSA", 389);
    WAIT_FOR(m_controller->kobos().size() == 2);
    Files::removeAll(second);
    WAIT_FOR(!JsonValue::boolean(m_controller->kobos().items().at(1), "connected")
                                 || !JsonValue::boolean(m_controller->kobos().items().at(0), "connected"));
}

// SPEC-SHELF.md §6: a shelf shows as a library; its series opens like a Komga one.
// SPEC-SHELF.md §2.1: one click makes the Kobold Library, with its place icon.
TEST(createsTheKoboldLibrary)
{
    Files::TemporaryFolder documents;
    auto database = std::make_unique<ShelfDatabase>(m_dir.filePath("shelves-library.sqlite"));
    std::string error;
    CHECK(database->open(&error));
    m_controller->setShelfDatabase(std::move(database));
    m_controller->setKoboldLibraryParent(documents.path());
    EQUAL(m_controller->shelves().size(), 0);
    EQUAL(m_controller->koboldLibraryParent(), documents.path());

    EQUAL(m_controller->createKoboldLibrary(), std::string());
    WAIT_FOR(!m_controller->shelfScanning());
    EQUAL(m_controller->shelves().size(), 1);
    EQUAL(JsonValue::text(m_controller->shelves().items().at(0), "name"), "Kobold Library");
    CHECK(contains(readFile(documents.filePath("Kobold Library/.directory")), "Icon=folder-kobold"));
}

// SPEC-SHELF.md §4.3, §4.4 (SHAC 5, 6): editing a shelf book and series from the application,
// and an online lookup that changes only the checked fields.
TEST(editsShelvesFromTheApplication)
{
    Files::TemporaryFolder shelfDir;
    writeFile(shelfDir.filePath("gift.pdf"), "%PDF");
    auto database = std::make_unique<ShelfDatabase>(m_dir.filePath("shelves-edit.sqlite"));
    Files::remove(m_dir.filePath("shelves-edit.sqlite"));
    std::string error;
    CHECK(database->open(&error));
    const auto shelf = database->addShelf("Home", shelfDir.path(), &error);
    ShelfBook book;
    book.shelfId = shelf->id;
    book.path = "gift.pdf";
    book.size = 4;
    book.modified = DateTime::now();
    book.fingerprint = "f";
    book.mediaType = "application/pdf";
    book.metadata.title = "A Gift";
    book.metadata.series = "Gifts";
    CHECK(database->saveBook(book));
    // Scanned already: no scan at start-up rewrites what the file says.
    database->setLastScan(shelf->id, DateTime::now());
    m_controller->setShelfDatabase(std::move(database));
    m_controller->reloadLibrary();
    WAIT_FOR(hasSeriesTitled("Gifts"));
    const std::string bookId = ShelfLibrary::bookId(shelf->id, book.id);
    EQUAL(m_controller->seriesBookIds(seriesIdTitled("Gifts")), StringList({bookId}));

    ShelfEditController *editor = m_controller->shelfEditor();
    EQUAL(editor->openBooks({bookId}), std::string());
    EQUAL(editor->kind(), "book");
    EQUAL(JsonValue::text(fieldRow(editor, "title"), "value"), "A Gift");
    EQUAL(JsonValue::text(fieldRow(editor, "title"), "source"), "embedded");

    CHECK(!editor->save({{"ageRating", "old"}}).empty());
    EQUAL(editor->save({{"title", "The Gift"}}), std::string());
    EQUAL(JsonValue::text(fieldRow(editor, "title"), "source"), "manual");
    CHECK(!m_controller->coverStamp().empty());
    EQUAL(editor->clear("title"), std::string());
    EQUAL(JsonValue::text(fieldRow(editor, "title"), "value"), "A Gift");

    const std::string seriesId = seriesIdTitled("Gifts");
    EQUAL(editor->openSeries(seriesId), std::string());
    EQUAL(editor->save({{"name", "Presents"}}), std::string());
    WAIT_FOR(hasSeriesTitled("Presents"));
    EQUAL(seriesIdTitled("Presents"), seriesId);

    // Online: only the checked fields change; a field already set is not checked.
    m_server->setResponse("GET /search.json",
                          {200, R"({"docs": [{"key": "/works/OL1W", "title": "Gift Book", "author_name": ["Somebody"], "publisher": ["Viz"]}]})"});
    m_server->setResponse("GET /books/v1/volumes", {200, R"({"items": []})"});
    editor->setLookupBaseUrl(m_server->url());
    EQUAL(editor->openBooks({bookId}), std::string());
    EQUAL(editor->lookupText(), "A Gift");
    editor->search(editor->lookupText());
    WAIT_FOR(editor->results().size() == 1);
    editor->choose(0);
    bool titleChecked = true;
    bool publisherChecked = false;
    for (const Json &row : editor->comparison().items()) {
        if (JsonValue::text(row, "field") == "title") {
            titleChecked = JsonValue::boolean(row, "checked");
        }
        if (JsonValue::text(row, "field") == "publisher") {
            publisherChecked = JsonValue::boolean(row, "checked");
        }
    }
    CHECK(!titleChecked);
    CHECK(publisherChecked);
    std::vector<bool> finished;
    editor->lookupFinished.connect([&finished](bool ok) {
        finished.push_back(ok);
    });
    editor->applyLookup(false);
    WAIT_FOR(finished.size() == 1);
    CHECK(finished.front());
    EQUAL(JsonValue::text(fieldRow(editor, "publisher"), "value"), "Viz");
    EQUAL(JsonValue::text(fieldRow(editor, "publisher"), "source"), "online");
    EQUAL(JsonValue::text(fieldRow(editor, "title"), "value"), "A Gift");

    // The ComicVine key goes to the key store, never elsewhere.
    std::map<std::string, std::string> keys;
    MemoryKeyStore store(&keys, ApiKeyStore::ComicVineKey);
    editor->setComicVineKeyStore(&store);
    editor->setComicVineKey(" CV-KEY ");
    WAIT_FOR(editor->hasComicVineKey());
    EQUAL(valueOf(keys, ApiKeyStore::ComicVineKey), "CV-KEY");
    editor->setComicVineKeyStore(nullptr);
}

TEST(shelvesShowNextToKomga)
{
    Files::TemporaryFolder shelfDir;
    writeFile(shelfDir.filePath("gift.pdf"), "%PDF");

    auto database = std::make_unique<ShelfDatabase>(m_dir.filePath("shelves-test.sqlite"));
    std::string error;
    CHECK(database->open(&error));
    const auto shelf = database->addShelf("Home", shelfDir.path(), &error);
    CHECK(shelf);
    ShelfBook book;
    book.shelfId = shelf->id;
    book.path = "gift.pdf";
    book.size = 4;
    book.modified = DateTime::now();
    book.fingerprint = "f";
    book.mediaType = "application/pdf";
    book.metadata.title = "A Gift";
    book.metadata.series = "Gifts";
    book.metadata.number = 1;
    CHECK(database->saveBook(book));
    database->setLastScan(shelf->id, DateTime::now());
    m_controller->setShelfDatabase(std::move(database));
    m_controller->reloadLibrary();

    WAIT_FOR([]() {
        for (const Json &row : m_controller->sidebar().items()) {
            if (JsonValue::text(row, "id") == "library:shelf:1") {
                return true;
            }
        }
        return false;
    }());
    CHECK(m_controller->hasShelves());
    std::string seriesId;
    for (const Json &row : m_controller->series().items()) {
        if (JsonValue::text(row, "title") == "Gifts") {
            seriesId = JsonValue::text(row, "id");
        }
    }
    CHECK(seriesId.starts_with("shelf:1:s"));
    m_controller->openItem("series", seriesId);
    WAIT_FOR(m_controller->books().size() == 1);
    EQUAL(JsonValue::text(m_controller->books().items().front(), "title"), "A Gift");
}

// MAC 1, 2: an unknown Kobo waiting to be mounted is mounted; the current Kobo is ejected.
TEST(mountsAndEjects)
{
    FakeVolumes volumes;
    volumes.list = {KoboVolume{"new", "BBBB", false, m_dir.filePath("media/KOBOeReader")},
                    KoboVolume{"clara", "AAAA", true, m_dir.filePath("media/KOBOeReader")}};
    m_controller->setVolumeBackend(&volumes);
    EQUAL(m_controller->unknownUnmountedCount(), 1);

    Answers result;
    m_controller->mountResult.connect(result.recorder());
    m_controller->mountKobo(std::string());
    WAIT_FOR(result.size() == 1);
    CHECK(result.list.front().first);
    EQUAL(volumes.calls, StringList{"mount"});

    m_controller->ejectCurrentKobo();
    WAIT_FOR(result.size() == 2);
    CHECK(result.list.at(1).first);
    EQUAL(volumes.calls, (StringList{"mount", "unmount", "power off"}));
    m_controller->setVolumeBackend(nullptr);
}

// AAC 1: library and connected Kobo.
TEST(loadsLibraryAndKobo)
{
    EQUAL(m_controller->userEmail(), "reader@example.com");
    CHECK(m_controller->multipleLibraries());
    EQUAL(m_controller->currentKobo(), "CLARA");
    EQUAL(m_controller->currentKoboName(), "Clara 2E");
    CHECK(m_controller->currentKoboConnected());
}

// AAC 2
TEST(filtersByLibraryAndName)
{
    m_controller->setLibraryFilter("L1");
    EQUAL(m_controller->series().size(), 1);
    EQUAL(JsonValue::text(m_controller->series().items().at(0), "title"), "Naruto");
    m_controller->setLibraryFilter(std::string());
    m_controller->setSeriesSearch("aveng");
    EQUAL(m_controller->series().size(), 1);
    EQUAL(JsonValue::text(m_controller->series().items().at(0), "library"), "Marvel");
}

// AAC 3: same file as `kobold select add --series Naruto --volumes 1-2`.
TEST(followingSeriesWritesTheKoboSelection)
{
    m_controller->openSeries("NARUTO");
    WAIT_FOR(m_controller->books().size() == 3);
    // An invalid range is refused and changes nothing (AAC 4).
    CHECK(!m_controller->setSeriesFollowed("NARUTO", true, "2-1").empty());
    CHECK(!Files::exists(SelectionStore::koboFilePath("CLARA"))
            || SelectionStore(SelectionStore::koboFilePath("CLARA")).followedSeries().empty());
    CHECK(m_controller->checkVolumes(std::string()).empty());

    EQUAL(m_controller->setSeriesFollowed("NARUTO", true, " 1-2 "), std::string());
    SelectionStore store(SelectionStore::koboFilePath("CLARA"));
    CHECK(store.load());
    EQUAL(store.followedSeries(), std::vector<FollowedSeries>({{"NARUTO", "1-2"}}));
    CHECK(store.bookIds().empty());

    WAIT_FOR(bookStates() == StringList({"group", "group", "none"}));
    WAIT_FOR(m_controller->selectionCount() == 2);
    EQUAL(JsonValue::text(m_controller->series().items().at(1), "badge"), "Following volumes 1-2");
}

// AAC 12: the sidebar's Follow button, without opening the series first.
TEST(followingSeriesFromTheSidebar)
{
    const auto sidebarFollowed = []() {
        for (const Json &row : m_controller->sidebar().items()) {
            if (JsonValue::text(row, "id") == "NARUTO") {
                return JsonValue::boolean(row, "followed");
            }
        }
        return false;
    };
    WAIT_FOR(m_controller->sidebar().size() > 0);
    CHECK(!sidebarFollowed());

    EQUAL(m_controller->setSeriesFollowed("NARUTO", true), std::string());
    WAIT_FOR(sidebarFollowed());
    SelectionStore store(SelectionStore::koboFilePath("CLARA"));
    CHECK(store.load());
    EQUAL(store.followedSeries(), std::vector<FollowedSeries>({{"NARUTO", std::string()}}));

    EQUAL(m_controller->setSeriesFollowed("NARUTO", false), std::string());
    WAIT_FOR(!sidebarFollowed());
    CHECK(store.load());
    CHECK(store.followedSeries().empty());
}

// AAC 4
TEST(checkingABookSelectsItDirectly)
{
    m_controller->openSeries("NARUTO");
    WAIT_FOR(m_controller->books().size() == 3);
    EQUAL(m_controller->setBookSelected("N3", true), std::string());
    WAIT_FOR(bookStates().back() == "direct");
    WAIT_FOR(m_controller->selectionBooks().size() == 1);
    EQUAL(m_controller->setBookSelected("N3", false), std::string());
    WAIT_FOR(bookStates().back() == "none");
}

// AAC 5
TEST(switchingKoboSwitchesSelection)
{
    EQUAL(m_controller->setBookSelected("N1", true), std::string());
    makeKobo(Files::environment("KOBOLD_MEDIA_ROOT") + "/KOBOeReader1", "ELIPSA", 389);
    m_controller->reloadKobos();
    EQUAL(m_controller->kobos().size(), 2);

    m_controller->setCurrentKobo("ELIPSA");
    EQUAL(m_controller->currentKoboName(), "Elipsa 2E");
    WAIT_FOR(m_controller->selectionCount() == 0);
    EQUAL(m_settings->lastKobo(), "ELIPSA");

    SelectionStore clara(SelectionStore::koboFilePath("CLARA"));
    CHECK(clara.load());
    EQUAL(clara.bookIds(), StringList({"N1"}));
}

// AAC 7: settings follow the CLI rules.
TEST(settingsFollowCliRules)
{
    CHECK(!m_controller->setKomgaUrl("ftp://x").empty());
    CHECK(!m_controller->renameKobo("CLARA", "a/b").empty());
    EQUAL(m_controller->renameKobo("CLARA", "Bedside"), std::string());
    EQUAL(m_controller->currentKoboName(), "Bedside");
    m_controller->setComicProfile("CLARA", "KoL");
    EQUAL(m_settings->comicProfileOverride("CLARA"), "KoL");
    EQUAL(JsonValue::text(m_controller->kobos().items().at(0), "profileSource"), "override");
    m_controller->setComicProfile("CLARA", std::string());
    CHECK(m_settings->comicProfileOverride("CLARA").empty());
}

TEST_MAIN
