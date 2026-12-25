// SPDX-License-Identifier: MIT

#include "kobobooks.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/json.h"
#include "base/text.h"
#include "base/httpclient.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>
#include <vector>
#include "syncexecutor.h"
#include "epubmetadatawriter.h"
#include "localfiles.h"
#include "shelfdatabase.h"
#include "shelflibrary.h"
#include "comicconverter.h"
#include "converter.h"
#include "support/fakehttpserver.h"
#include "komgaclient.h"
#include "manifest.h"


using namespace Kobold;
using namespace Kobold::Testing;
using namespace std::chrono_literals;

namespace
{
// Converter stub: copies its input to its output, or fails when the input contains "BROKEN".
const std::string ConverterStub = R"(#!/bin/sh
if grep -q BROKEN "$3"; then echo "invalid epub" >&2; exit 2; fi
cp "$3" "$2"
)";

// KCC stub: copies the archive (last argument) as the single KEPUB in the output directory
// (8th argument) and records its arguments in $KOBOLD_KCC_ARGS.
const std::string KccStub = R"(#!/bin/sh
printf '%s\n' "$@" > "$KOBOLD_KCC_ARGS"
prev=""
for arg in "$@"; do
    [ "$prev" = "--output" ] && out="$arg"
    prev="$arg"
    archive="$arg"
done
cp "$archive" "$out/converted.kepub.epub"
)";

std::string bookJson(const std::string &id, const std::string &title, const std::string &mediaType, const std::string &hash)
{
    const Json book = Json::object({
        {"id", id},
        {"name", title},
        {"seriesId", std::string("SER-" + id)},
        {"seriesTitle", "Series"},
        {"fileHash", hash},
        {"fileLastModified", "2026-09-01T10:00:00Z"},
        {"sizeBytes", 100},
        {"media",
         Json::object({{"mediaType", mediaType}, {"status", "READY"}, {"pagesCount", 10}})},
        {"metadata",
         Json::object({{"title", title},
                     {"authors",
                      Json{Json::object({{"name", "Author"}, {"role", "writer"}})}}})},
    });
    return toCompactJson(book);
}
}

std::unique_ptr<Files::TemporaryFolder> m_dir;
std::unique_ptr<FakeHttpServer> m_server;
std::unique_ptr<HttpClient> m_httpClient;
std::unique_ptr<KomgaClient> m_client;
std::unique_ptr<Converter> m_converter;
std::unique_ptr<ComicConverter> m_comicConverter;
std::string m_device;
// Comic settings applied by sync().
bool m_withComicConverter = true;
std::string m_comicProfile = "KoC";
std::string m_comicReason;

void setSeriesDirection(const std::string &bookId, const std::string &direction)
{
    m_server->setResponse("GET /api/v1/series/SER-" + bookId,
                          {200,
                           toCompactJson(Json::object({{"id", std::string("SER-" + bookId)},
                                                     {"metadata", Json::object({{"readingDirection", direction}})}}))});
}

void serveBook(const std::string &id, const std::string &title, const std::string &mediaType, const std::string &content, const std::string &hash = "h1")
{
    m_server->setResponse("GET /api/v1/books/" + id, {200, bookJson(id, title, mediaType, hash)});
    m_server->setResponse("GET /api/v1/books/" + id + "/file", {200, content, "application/octet-stream"});
    setSeriesDirection(id, std::string());
}

// The Kobo's serial: empty, the Kobo's library is never changed (most tests).
std::string m_serial;

SyncReport sync(const StringList &selection, bool dryRun = false, const std::string &komgaUrl = "https://comics.example")
{
    SyncExecutor executor(m_client.get(), m_converter.get());
    if (m_withComicConverter) {
        executor.setComicConverter(m_comicConverter.get());
    }
    std::optional<SyncReport> report;
    executor.finished.connect([&report](const SyncReport &r) {
        report = r;
    });
    SyncExecutor::Options options;
    options.deviceRoot = m_device;
    options.booksFolder = "kobold";
    options.komgaUrl = komgaUrl;
    options.selection = selection;
    options.dryRun = dryRun;
    options.comicProfile = m_comicProfile;
    options.comicUnavailableReason = m_comicReason;
    options.serial = m_serial;
    options.backupsRoot = m_dir->filePath("backups");
    executor.run(options);
    [&]() {
        WAIT_FOR(report);
    }();
    if (!report) {
        SyncReport missing;
        missing.outcome = SyncReport::Outcome::Error;
        missing.errorString = "no report";
        return missing;
    }
    return *report;
}

// A sync with Removals::Ask; answer gets the questions and answers them (SPEC-UNSYNC.md).
SyncReport syncAsking(const StringList &selection, const std::function<void(SyncExecutor *, const std::vector<RemovalQuestion> &)> &answer)
{
    SyncExecutor executor(m_client.get(), m_converter.get());
    std::optional<SyncReport> report;
    executor.finished.connect([&report](const SyncReport &r) {
        report = r;
    });
    executor.removalsToConfirm.connect([&executor, &answer](const std::vector<RemovalQuestion> &questions) {
        answer(&executor, questions);
    });
    SyncExecutor::Options options;
    options.deviceRoot = m_device;
    options.booksFolder = "kobold";
    options.komgaUrl = "https://comics.example";
    options.selection = selection;
    options.removals = SyncExecutor::Options::Removals::Ask;
    executor.run(options);
    [&]() {
        WAIT_FOR(report);
    }();
    return report.value_or(SyncReport{});
}

// A sync with local files; with answer, removals are asked (SPEC-LOCAL.md).
SyncReport syncLocal(const StringList &localFiles,
                     const std::function<void(SyncExecutor *, const std::vector<RemovalQuestion> &)> &answer = {},
                     const StringList &selection = {})
{
    SyncExecutor executor(m_client.get(), m_converter.get());
    std::optional<SyncReport> report;
    executor.finished.connect([&report](const SyncReport &r) {
        report = r;
    });
    executor.removalsToConfirm.connect([&executor, &answer](const std::vector<RemovalQuestion> &questions) {
        answer(&executor, questions);
    });
    SyncExecutor::Options options;
    options.deviceRoot = m_device;
    options.booksFolder = "kobold";
    options.komgaUrl = "https://comics.example";
    options.selection = selection;
    options.localFiles = localFiles;
    options.removals = answer ? SyncExecutor::Options::Removals::Ask : SyncExecutor::Options::Removals::Automatic;
    executor.run(options);
    [&]() {
        WAIT_FOR(report);
    }();
    return report.value_or(SyncReport{});
}

std::string localFile(const std::string &name, const std::string &content)
{
    const std::string path = m_dir->filePath("computer/" + name);
    Files::createFolders(Files::parentOf(path));
    writeFile(path, content);
    return path;
}

std::string devicePath(const std::string &relative)
{
    return Files::joined(m_device, relative);
}

std::string readDeviceFile(const std::string &relative)
{
    return readFile(devicePath(relative));
}

int fileDownloads()
{
    return std::count_if(m_server->requests().cbegin(), m_server->requests().cend(), [](const FakeHttpServer::Request &request) {
        return request.target.ends_with("/file");
    });
}

StringList leftovers()
{
    StringList found;
    for (const auto &entry : std::filesystem::recursive_directory_iterator(m_device)) {
        const std::string path = entry.path().string();
        if (path.ends_with(".part")) {
            found.push_back(path);
        }
    }
    return found;
}

Manifest loadManifest()
{
    Manifest manifest(m_device);
    manifest.load();
    return manifest;
}

SETUP
{
    m_dir = std::make_unique<Files::TemporaryFolder>();
    m_device = m_dir->filePath("KOBOeReader");
    CHECK(Files::createFolders(m_device + "/.kobo"));
    writeFile(m_device + "/.kobo/KoboReader.sqlite");

    const std::string stub = m_dir->filePath("kepubify-stub");
    writeProgram(stub, ConverterStub);

    m_server = std::make_unique<FakeHttpServer>();
    m_httpClient = std::make_unique<HttpClient>();
    m_client = std::make_unique<KomgaClient>(m_httpClient.get());
    m_client->setBaseUrl(m_server->url());
    m_client->setApiKey("key");
    m_converter = std::make_unique<Converter>();
    m_converter->setExecutable(stub);
    m_converter->setTimeout(10s);

    const std::string kccStub = m_dir->filePath("kcc-stub");
    writeProgram(kccStub, KccStub);
    setEnvironment("KOBOLD_KCC_ARGS", m_dir->filePath("kcc-args.txt"));
    m_comicConverter = std::make_unique<ComicConverter>();
    m_comicConverter->setExecutable(kccStub);
    m_comicConverter->setTimeout(10s);
    m_withComicConverter = true;
    m_comicProfile = "KoC";
    m_comicReason.clear();
    serveBook("MOBI1", "Mobi", "application/x-mobipocket-ebook", "mobi");
    serveBook("CBR1", "Rar comic", "application/x-rar-compressed; version=4", "rar comic");

    serveBook("EPUB1", "First", "application/epub+zip", "epub one");
    serveBook("EPUB2", "Second", "application/epub+zip", "epub two");
    serveBook("PDF1", "Paper", "application/pdf", "%PDF-1.7 bytes");
    serveBook("CBZ1", "Comic", "application/zip", "zip");
}

CLEANUP
{
    m_converter.reset();
    m_comicConverter.reset();
    m_client.reset();
    m_httpClient.reset();
    m_server.reset();
    m_dir.reset();
}

// AC 3, 5, 6 (MOBI stays unsupported)
TEST(firstSyncAddsSupportedBooks)
{
    const SyncReport report = sync({"EPUB1", "PDF1", "MOBI1"});
    EQUAL(report.outcome, SyncReport::Outcome::Completed);
    CHECK_WITH(report.failures.empty(), Text::join(report.failures, "\n"));
    EQUAL(report.added, 2);
    EQUAL(report.skipped, 1);

    EQUAL(readDeviceFile("kobold/Author - First.kepub.epub"), std::string("epub one"));
    EQUAL(readDeviceFile("kobold/Author - Paper.pdf"), std::string("%PDF-1.7 bytes"));
    CHECK(!Files::exists(devicePath("kobold/Author - Mobi.mobi")));

    const Manifest manifest = loadManifest();
    EQUAL(manifest.entries().size(), 2);
    EQUAL(manifest.komgaUrl(), "https://comics.example");
    EQUAL(manifest.findByBookId("PDF1")->outputSizeBytes, 14);
    CHECK(leftovers().empty());
}

// AC 4
TEST(secondSyncTransfersNothing)
{
    sync({"EPUB1", "PDF1"});
    const int downloads = fileDownloads();
    const SyncReport report = sync({"EPUB1", "PDF1"});
    EQUAL(report.added, 0);
    EQUAL(report.updated, 0);
    EQUAL(report.failed, 0);
    EQUAL(fileDownloads(), downloads);
}

// An empty manifest (the Kobo unplugged while it was written): the next sync takes the
// books back over their own files, without a second copy or an error.
TEST(emptyManifestTakesBooksBack)
{
    EQUAL(sync({"EPUB1", "PDF1"}).added, 2);
    writeFile(devicePath(Manifest::relativeFilePath()));

    const SyncReport report = sync({"EPUB1", "PDF1"});
    CHECK_WITH(report.failures.empty(), Text::join(report.failures, "\n"));
    EQUAL(report.added, 0);
    EQUAL(report.updated, 2);
    EQUAL(loadManifest().entries().size(), 2);
    EQUAL(Files::entries(devicePath("kobold")).size(), 2);

    // Back to normal: nothing more to do.
    const SyncReport again = sync({"EPUB1", "PDF1"});
    EQUAL(again.added + again.updated, 0);
}

// SPEC-KOBO-BOOKS.md §3.2: once the Kobo imported a book, the next sync sets its series in
// the Kobo's library (SeriesID included), after a backup; nothing more the time after.
TEST(setsTheSeriesTheKoboGroupsBy)
{
    const SyncReport first = sync({"EPUB1"});
    EQUAL(first.added, 1);
    // Copied with a series: the user is shown the reconnection steps.
    EQUAL(first.seriesPending, 1);
    const std::string path = loadManifest().findByBookId("EPUB1")->path;
    const std::string database = devicePath(".kobo/KoboReader.sqlite");
    Files::createFolders(devicePath(".kobo"));
    execute(database,
            "CREATE TABLE content (ContentID TEXT, ContentType TEXT, Title TEXT, Series TEXT, SeriesNumber TEXT, "
            "SeriesID TEXT, SeriesNumberFloat REAL)");
    execute(database, "INSERT INTO content VALUES ('file:///mnt/onboard/" + path + "', '6', 'First', '', '', '', 0)");

    m_serial = "N1";
    const SyncReport report = sync({"EPUB1"});
    EQUAL(report.seriesSet, 1);
    // Imported and grouped: no reconnection left to do.
    EQUAL(report.seriesPending, 0);
    // The manifest keeps the series, for the next connection without Komga.
    EQUAL(loadManifest().findByBookId("EPUB1")->series, "Series");
    EQUAL(valueOf(KoboBooks::manifestSeries(m_device), path).name, "Series");
    EQUAL(selected(database, "SELECT Series FROM content"), "Series");
    EQUAL(selected(database, "SELECT SeriesID FROM content"), "Series");
    EQUAL(Files::entries(m_dir->filePath("backups/N1"), {.files = false, .folders = true, .hidden = false}).size(), 1);

    EQUAL(sync({"EPUB1"}).seriesSet, 0);
    m_serial.clear();
}

// AC 7
TEST(changedHashReplacesFile)
{
    sync({"EPUB1"});
    serveBook("EPUB1", "First", "application/epub+zip", "epub one v2", "h2");
    const SyncReport report = sync({"EPUB1"});
    EQUAL(report.updated, 1);
    EQUAL(readDeviceFile("kobold/Author - First.kepub.epub"), std::string("epub one v2"));
    EQUAL(loadManifest().findByBookId("EPUB1")->komgaFileHash, "h2");
}

// AC 8
TEST(deletedFileIsRestored)
{
    sync({"EPUB1"});
    CHECK(Files::remove(devicePath("kobold/Author - First.kepub.epub")));
    const SyncReport report = sync({"EPUB1"});
    EQUAL(report.updated, 1);
    EQUAL(readDeviceFile("kobold/Author - First.kepub.epub"), std::string("epub one"));
}

// AC 9
TEST(deselectedBookIsRemoved)
{
    sync({"EPUB1", "PDF1"});
    const SyncReport report = sync({"PDF1"});
    EQUAL(report.removed, 1);
    CHECK(!Files::exists(devicePath("kobold/Author - First.kepub.epub")));
    CHECK(Files::exists(devicePath("kobold/Author - Paper.pdf")));
    EQUAL(loadManifest().findByBookId("EPUB1"), nullptr);
}

// UAC 1, 2: each removal is asked; Keep leaves the file, marks it, and is not asked again.
TEST(removalsAreAsked)
{
    sync({"EPUB1", "PDF1"});
    int asked = 0;
    SyncReport report = syncAsking({}, [&asked](SyncExecutor *executor, const std::vector<RemovalQuestion> &questions) {
        asked = int(questions.size());
        for (const RemovalQuestion &question : questions) {
            EQUAL(question.kind, RemovalQuestion::Case::Deselected);
            CHECK(question.removeByDefault());
        }
        executor->answerRemovals({{"EPUB1", false}, {"PDF1", true}});
    });
    EQUAL(asked, 2);
    EQUAL(report.removed, 1);
    EQUAL(report.kept, 1);
    CHECK(Files::exists(devicePath("kobold/Author - First.kepub.epub")));
    CHECK(!Files::exists(devicePath("kobold/Author - Paper.pdf")));
    CHECK(loadManifest().findByBookId("EPUB1")->kept);

    asked = 0;
    report = syncAsking({}, [&asked](SyncExecutor *executor, const std::vector<RemovalQuestion> &) {
        ++asked;
        executor->answerRemovals({});
    });
    EQUAL(asked, 0);
    CHECK(Files::exists(devicePath("kobold/Author - First.kepub.epub")));

    // Selected again: the mark goes away without a download.
    const int downloads = fileDownloads();
    report = sync({"EPUB1"});
    CHECK(!loadManifest().findByBookId("EPUB1")->kept);
    EQUAL(fileDownloads(), downloads);
}

// UAC 5.
TEST(cancelChangesNothing)
{
    sync({"EPUB1", "PDF1"});
    const Manifest before = loadManifest();
    const SyncReport report = syncAsking({"PDF1", "PDF2"}, [](SyncExecutor *executor, const std::vector<RemovalQuestion> &) {
        executor->cancelRemovals();
    });
    EQUAL(report.outcome, SyncReport::Outcome::Cancelled);
    CHECK(Files::exists(devicePath("kobold/Author - First.kepub.epub")));
    EQUAL(loadManifest().entries(), before.entries());
}

// UAC 3: a book gone from Komga is kept by default.
TEST(goneFromKomgaIsKeptByDefault)
{
    sync({"EPUB1"});
    m_server->setResponse("GET /api/v1/books/EPUB1", {404, "{}"});
    const SyncReport report = syncAsking({"EPUB1"}, [](SyncExecutor *executor, const std::vector<RemovalQuestion> &questions) {
        EQUAL(questions.size(), 1);
        EQUAL(questions.front().kind, RemovalQuestion::Case::GoneFromKomga);
        CHECK(!questions.front().removeByDefault());
        executor->answerRemovals({});
    });
    EQUAL(report.kept, 1);
    EQUAL(loadManifest().findByBookId("EPUB1")->keptReason, "not in Komga");
    CHECK(Files::exists(devicePath("kobold/Author - First.kepub.epub")));
}

// Automatic answers given in advance: without them, nothing is removed and nothing marked.
TEST(automaticAnswersLeaveBooksForNow)
{
    sync({"EPUB1"});
    SyncExecutor executor(m_client.get(), m_converter.get());
    std::optional<SyncReport> report;
    executor.finished.connect([&report](const SyncReport &r) {
        report = r;
    });
    SyncExecutor::Options options;
    options.deviceRoot = m_device;
    options.booksFolder = "kobold";
    options.komgaUrl = "https://comics.example";
    options.removeDeselected = false;
    executor.run(options);
    WAIT_FOR(report);
    EQUAL(report->removed, 0);
    EQUAL(report->leftForNow.size(), 1);
    CHECK(!loadManifest().findByBookId("EPUB1")->kept);
}

// LFAC 1–3, 7: local files go to local/, converted; nothing is copied twice; a change is
// copied again; the computer files are never changed.
TEST(localFilesAreSynced)
{
    const std::string epub = localFile("A Gift.epub", "local epub");
    const std::string pdf = localFile("Notes.pdf", "%PDF local");
    SyncReport report = syncLocal({epub, pdf});
    CHECK_WITH(report.failures.empty(), Text::join(report.failures, "\n"));
    EQUAL(report.added, 2);
    EQUAL(readDeviceFile("local/A Gift.kepub.epub"), std::string("local epub"));
    EQUAL(readDeviceFile("local/Notes.pdf"), std::string("%PDF local"));
    EQUAL(loadManifest().findByBookId(LocalFiles::idFor(pdf))->localPath, pdf);

    report = syncLocal({epub, pdf});
    EQUAL(report.added + report.updated, 0);

    pause(std::chrono::milliseconds(1100)); // A newer modification time.
    localFile("Notes.pdf", "%PDF local v2");
    report = syncLocal({epub, pdf});
    EQUAL(report.updated, 1);
    EQUAL(readDeviceFile("local/Notes.pdf"), std::string("%PDF local v2"));
    EQUAL(readFile(pdf), std::string("%PDF local v2"));
}

// LFAC 5: a local file taken out of the selection is case 2, removed by default.
TEST(deselectedLocalFileIsCase2)
{
    const std::string pdf = localFile("Notes.pdf", "%PDF local");
    syncLocal({pdf});
    const SyncReport report = syncLocal({}, [](SyncExecutor *executor, const std::vector<RemovalQuestion> &questions) {
        EQUAL(questions.size(), 1);
        EQUAL(questions.front().kind, RemovalQuestion::Case::LocalDeselected);
        CHECK(questions.front().removeByDefault());
        executor->answerRemovals({});
    });
    EQUAL(report.removed, 1);
    CHECK(!Files::exists(devicePath("local/Notes.pdf")));
    CHECK(Files::exists(pdf));
}

// LFAC 6: a selected local file gone from the computer is case 4, kept by default; Remove
// takes it out of the selection too.
TEST(missingLocalFileIsCase4)
{
    const std::string pdf = localFile("Notes.pdf", "%PDF local");
    syncLocal({pdf});
    CHECK(Files::remove(pdf));
    SyncReport report = syncLocal({pdf}, [](SyncExecutor *executor, const std::vector<RemovalQuestion> &questions) {
        EQUAL(questions.size(), 1);
        EQUAL(questions.front().kind, RemovalQuestion::Case::LocalMissing);
        CHECK(!questions.front().removeByDefault());
        executor->answerRemovals({});
    });
    EQUAL(report.kept, 1);
    CHECK(Files::exists(devicePath("local/Notes.pdf")));

    // Kept: not asked again. Remove Now goes through removeManagedBook.
    std::string error;
    CHECK(removeManagedBook(m_device, LocalFiles::idFor(pdf), &error));
    CHECK(!Files::exists(devicePath("local/Notes.pdf")));

    const std::string other = localFile("Other.pdf", "%PDF other");
    syncLocal({other});
    CHECK(Files::remove(other));
    report = syncLocal({other}, [](SyncExecutor *executor, const std::vector<RemovalQuestion> &questions) {
        executor->answerRemovals({{questions.front().bookId, true}});
    });
    EQUAL(report.removed, 1);
    EQUAL(report.localFilesToUnselect, StringList{other});
}

TEST(opfIsRewritten)
{
    const std::string opf = "<package><metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">"
                           "<dc:title>Old</dc:title><dc:creator>Someone</dc:creator>"
                           "<meta name=\"calibre:series\" content=\"Old Series\"/><dc:language>fr</dc:language>"
                           "</metadata></package>";
    const std::string text = EpubMetadataWriter::rewriteOpf(opf, EpubMetadata{"New & Better", {"A. Writer"}, "Saga", 3});
    CHECK(contains(text, "<dc:title>New &amp; Better</dc:title>"));
    CHECK(!contains(text, "Someone"));
    CHECK(contains(text, "<dc:creator opf:role=\"aut\">A. Writer</dc:creator>"));
    CHECK(contains(text, "content=\"Saga\""));
    CHECK(contains(text, "calibre:series_index\" content=\"3\""));
    CHECK(!contains(text, "Old Series"));
    CHECK(contains(text, "<dc:language>fr</dc:language>"));
}

// SHAC 7: a shelf book reaches the Kobo with the metadata shown in Kobold.
TEST(shelfBookCarriesItsMetadata)
{
    const std::string folder = m_dir->filePath("shelf");
    Files::createFolders(folder);
    {
        ZipWriter zip(folder + "/griffon.epub");
        zip.add("mimetype", "application/epub+zip");
        zip.add("META-INF/container.xml", "<container><rootfiles><rootfile full-path=\"content.opf\"/></rootfiles></container>");
        zip.add("content.opf",
                      "<package><metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>griffon</dc:title></metadata></package>");
    }
    ShelfDatabase database(m_dir->filePath("shelves.sqlite"));
    std::string error;
    CHECK(database.open(&error));
    const auto shelf = database.addShelf("Home", folder, &error);
    CHECK(shelf);
    ShelfBook book;
    book.shelfId = shelf->id;
    book.path = "griffon.epub";
    book.size = Files::size(folder + "/griffon.epub");
    book.modified = DateTime::now();
    book.fingerprint = "f1";
    book.mediaType = "application/epub+zip";
    book.metadata.title = "Le Griffon Noir";
    book.metadata.authors = {"Jane Author"};
    book.metadata.series = "Les Griffons";
    book.metadata.number = 2;
    CHECK(database.saveBook(book));

    ShelfLibrary library(&database);
    m_client->setBookSource(std::shared_ptr<BookSource>(&library, [](BookSource *) { }));
    const std::string id = ShelfLibrary::bookId(shelf->id, book.id);
    const SyncReport report = sync({id});
    m_client->setBookSource(nullptr);
    CHECK_WITH(report.failures.empty(), Text::join(report.failures, "\n"));
    EQUAL(report.added, 1);

    const std::string copy = devicePath("kobold/Jane Author - Le Griffon Noir.kepub.epub");
    CHECK(Files::exists(copy));
    const std::string opf = readFromArchive(copy, "content.opf");
    CHECK_WITH(contains(opf, "<dc:title>Le Griffon Noir</dc:title>"), opf);
    CHECK(contains(opf, "calibre:series\" content=\"Les Griffons\""));
    // The original file is untouched.
    CHECK(contains(readFromArchive(folder + "/griffon.epub", "content.opf"), "griffon"));
}

// AC 10
TEST(unmanagedFilesAreNeverTouched)
{
    CHECK(Files::createFolders(devicePath("kobold")));
    for (const char *name : {"kobold/Author - First.kepub.epub", "kobold/Mine.epub"}) {
        writeFile(devicePath(name), "mine");
    }

    const SyncReport report = sync({"EPUB1"});
    EQUAL(report.added, 1);
    EQUAL(readDeviceFile("kobold/Author - First.kepub.epub"), std::string("mine"));
    EQUAL(readDeviceFile("kobold/Author - First [EPUB1].kepub.epub"), std::string("epub one"));

    sync({});
    EQUAL(readDeviceFile("kobold/Author - First.kepub.epub"), std::string("mine"));
    EQUAL(readDeviceFile("kobold/Mine.epub"), std::string("mine"));
    CHECK(!Files::exists(devicePath("kobold/Author - First [EPUB1].kepub.epub")));
}

// AC 11
TEST(dryRunChangesNothing)
{
    const SyncReport report = sync({"EPUB1", "PDF1"}, true);
    EQUAL(report.plan.size(), 2);
    EQUAL(report.added, 0);
    EQUAL(fileDownloads(), 0);
    CHECK(!Files::exists(devicePath(Manifest::relativeFilePath())));
    CHECK(!Files::exists(devicePath("kobold")));
}

// AC 12
TEST(conversionFailureDoesNotStopOthers)
{
    serveBook("EPUB2", "Second", "application/epub+zip", "BROKEN");
    const SyncReport report = sync({"EPUB1", "EPUB2", "PDF1"});
    EQUAL(report.added, 2);
    EQUAL(report.failed, 1);
    CHECK_WITH(contains(report.failures.front(), "Series — Second"), report.failures.front());
    CHECK_WITH(contains(report.failures.front(), "invalid epub"), report.failures.front());

    const Manifest manifest = loadManifest();
    EQUAL(manifest.entries().size(), 2);
    EQUAL(manifest.findByBookId("EPUB2"), nullptr);
    CHECK(!Files::exists(devicePath("kobold/Author - Second.kepub.epub")));
    CHECK(leftovers().empty());
}

// SPEC-COMICS CAC 2, 3
TEST(comicsAreConvertedWithTheDeviceProfile)
{
    const SyncReport report = sync({"CBZ1", "CBR1"});
    CHECK_WITH(report.failures.empty(), Text::join(report.failures, "\n"));
    EQUAL(report.added, 2);
    EQUAL(readDeviceFile("kobold/Author - Comic.kepub.epub"), std::string("zip"));
    EQUAL(readDeviceFile("kobold/Author - Rar comic.kepub.epub"), std::string("rar comic"));

    const StringList arguments = Text::splitNonEmpty(readFile(m_dir->filePath("kcc-args.txt")), '\n');
    EQUAL(StringList(arguments.begin(), arguments.begin() + 2), StringList({"--profile", "KoC"}));
    CHECK_WITH(arguments.back().ends_with(".cbr"), arguments.back());

    const Manifest manifest = loadManifest();
    EQUAL(manifest.findByBookId("CBZ1")->conversionProfile, "KoC");

    const int downloads = fileDownloads();
    const SyncReport second = sync({"CBZ1", "CBR1"});
    EQUAL(second.added + second.updated, 0);
    EQUAL(fileDownloads(), downloads);
}

// R1c: a Komga EPUB, converted by kepubify, carries its Komga series like a comic does.
TEST(convertedEpubCarriesItsSeries)
{
    const std::string data = archiveContent({
        {"mimetype", "application/epub+zip"},
        {"META-INF/container.xml", "<container><rootfiles><rootfile full-path=\"OEBPS/content.opf\"/></rootfiles></container>"},
        {"OEBPS/content.opf", "<package version=\"3.0\"><metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title id=\"id\">Novel</dc:title>"
                      "<dc:creator id=\"id-2\">Writer</dc:creator></metadata></package>"},
    });
    serveBook("EPUB9", "Novel", "application/epub+zip", data);
    const SyncReport report = sync({"EPUB9"});
    CHECK_WITH(report.failures.empty(), Text::join(report.failures, "\n"));
    EQUAL(report.added, 1);

    const std::string path = devicePath(loadManifest().findByBookId("EPUB9")->path);
    const std::string opf = readFromArchive(path, "OEBPS/content.opf");
    CHECK_WITH(contains(opf, "calibre:series\" content=\"Series\""), opf);

    // Taken back after a lost manifest: copied again, still with its series.
    writeFile(devicePath(Manifest::relativeFilePath()));
    EQUAL(sync({"EPUB9"}).updated, 1);
    const std::string adopted = readFromArchive(path, "OEBPS/content.opf");
    CHECK_WITH(contains(adopted, "calibre:series\" content=\"Series\""), adopted);
}

// KCC writes no series: the copy gets the Komga series, so that the Kobo groups the volumes.
TEST(convertedComicCarriesItsSeries)
{
    const std::string data = archiveContent({
        {"mimetype", "application/epub+zip"},
        {"META-INF/container.xml", "<container><rootfiles><rootfile full-path=\"OEBPS/content.opf\"/></rootfiles></container>"},
        {"OEBPS/content.opf", "<package><metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>Comic</dc:title>"
                      "<dc:creator>KCC</dc:creator></metadata></package>"},
    });
    serveBook("CBZ9", "Comic", "application/zip", data);
    const SyncReport report = sync({"CBZ9"});
    CHECK_WITH(report.failures.empty(), Text::join(report.failures, "\n"));
    EQUAL(report.added, 1);

    const std::string opf = readFromArchive(devicePath("kobold/Author - Comic.kepub.epub"), "OEBPS/content.opf");
    CHECK_WITH(contains(opf, "calibre:series\" content=\"Series\""), opf);
    // Title and authors stay those of the file.
    CHECK(contains(opf, "<dc:creator>KCC</dc:creator>"));
}

// SPEC-COMICS CAC 4
TEST(unknownModelSkipsComicsOnly)
{
    m_comicProfile.clear();
    m_comicReason = "unknown Kobo model 999; run: kobold config set-profile <profile>";
    const SyncReport report = sync({"CBZ1", "EPUB1"});
    EQUAL(report.added, 1);
    EQUAL(report.skipped, 1);
    EQUAL(report.failed, 0);
    const auto skip = std::find_if(report.plan.cbegin(), report.plan.cend(), [](const SyncAction &action) {
        return action.type == SyncAction::Type::Skip;
    });
    EQUAL(skip->reason, m_comicReason);
}

// SPEC-COMICS CAC 6
TEST(profileChangeReconverts)
{
    sync({"CBZ1"});
    m_comicProfile = "KoL";
    const SyncReport report = sync({"CBZ1"});
    EQUAL(report.updated, 1);
    EQUAL(report.plan.front().reason, "profile changed");
    EQUAL(loadManifest().findByBookId("CBZ1")->conversionProfile, "KoL");
}

// SPEC-COMICS CAC 7
TEST(eachDeviceKeepsItsOwnConversions)
{
    sync({"CBZ1"});
    const std::string first = m_device;

    m_device = m_dir->filePath("KOBOeReader1");
    CHECK(Files::createFolders(m_device + "/.kobo"));
    m_comicProfile = "KoE";
    const SyncReport report = sync({"CBZ1"});
    EQUAL(report.added, 1);
    EQUAL(loadManifest().findByBookId("CBZ1")->conversionProfile, "KoE");

    Manifest firstManifest(first);
    CHECK(firstManifest.load());
    EQUAL(firstManifest.findByBookId("CBZ1")->conversionProfile, "KoC");
}

// SPEC-COMICS CAC 8
TEST(missingKccSkipsComics)
{
    m_withComicConverter = false;
    m_comicReason = "kcc not installed; install it with: paru -S kcc";
    const SyncReport report = sync({"CBZ1", "PDF1"});
    EQUAL(report.added, 1);
    EQUAL(report.skipped, 1);
    EQUAL(report.failed, 0);
}

StringList kccArguments()
{
    return Text::splitNonEmpty(readFile(m_dir->filePath("kcc-args.txt")), '\n');
}

// SPEC-COMICS CAC 13, 14
TEST(readingDirectionFollowsTheSeries)
{
    setSeriesDirection("CBZ1", "RIGHT_TO_LEFT");
    sync({"CBZ1"});
    CHECK(contains(kccArguments(), "--manga-style"));
    EQUAL(loadManifest().findByBookId("CBZ1")->readingDirection, "rtl");

    setSeriesDirection("CBR1", "LEFT_TO_RIGHT");
    sync({"CBZ1", "CBR1"});
    CHECK(!contains(kccArguments(), "--manga-style"));
    EQUAL(loadManifest().findByBookId("CBR1")->readingDirection, "ltr");
}

// SPEC-COMICS CAC 15
TEST(directionChangeReconverts)
{
    sync({"CBZ1"});
    setSeriesDirection("CBZ1", "RIGHT_TO_LEFT");
    const SyncReport report = sync({"CBZ1"});
    EQUAL(report.updated, 1);
    EQUAL(report.plan.front().reason, "reading direction changed");
    EQUAL(loadManifest().findByBookId("CBZ1")->readingDirection, "rtl");
    EQUAL(sync({"CBZ1"}).updated, 0);
}

// SPEC-COMICS CAC 15: an entry written before the field existed counts as left to right.
TEST(entryWithoutDirectionCountsAsLeftToRight)
{
    sync({"CBZ1"});
    Manifest manifest(m_device);
    CHECK(manifest.load());
    ManifestEntry entry = *manifest.findByBookId("CBZ1");
    entry.readingDirection.clear();
    manifest.upsert(entry);
    CHECK(manifest.save());

    EQUAL(sync({"CBZ1"}).updated, 0);
    setSeriesDirection("CBZ1", "RIGHT_TO_LEFT");
    EQUAL(sync({"CBZ1"}).updated, 1);
}

// SPEC-COMICS CAC 16
TEST(unreadableSeriesFailsTheComic)
{
    m_server->setResponse("GET /api/v1/series/SER-CBZ1", {500, "{}"});
    const SyncReport report = sync({"CBZ1", "EPUB1"});
    EQUAL(report.failed, 1);
    EQUAL(report.added, 1);
    CHECK(!Files::exists(devicePath("kobold/Author - Comic.kepub.epub")));
}

TEST(notFoundInKomgaIsSkippedNotFailed)
{
    const SyncReport report = sync({"MISSING"});
    EQUAL(report.skipped, 1);
    EQUAL(report.failed, 0);
}

TEST(serverErrorCountsAsFailure)
{
    m_server->setResponse("GET /api/v1/books/BROKEN", {500, "{}"});
    const SyncReport report = sync({"BROKEN"});
    EQUAL(report.failed, 1);
    EQUAL(report.skipped, 0);
}

// AC 13
TEST(otherKomgaUrlStopsSync)
{
    sync({"EPUB1"});
    const SyncReport report = sync({}, false, "https://other.example");
    EQUAL(report.outcome, SyncReport::Outcome::KomgaUrlMismatch);
    CHECK(Files::exists(devicePath("kobold/Author - First.kepub.epub")));
    EQUAL(loadManifest().entries().size(), 1);
}

// AC 14
TEST(invalidManifestStopsSync)
{
    sync({"EPUB1"});
    {
        writeFile(devicePath(Manifest::relativeFilePath()), "{broken");
    }
    const SyncReport report = sync({});
    EQUAL(report.outcome, SyncReport::Outcome::ManifestError);
    CHECK(Files::exists(devicePath("kobold/Author - First.kepub.epub")));
}

TEST(renamedBookIsMovedWithoutDownload)
{
    sync({"EPUB1"});
    const int downloads = fileDownloads();
    m_server->setResponse(
        "GET /api/v1/books/EPUB1",
        {200, bookJson("EPUB1", "Renamed", "application/epub+zip", "h1")});

    const SyncReport report = sync({"EPUB1"});
    EQUAL(report.updated, 1);
    EQUAL(fileDownloads(), downloads);
    CHECK(!Files::exists(devicePath("kobold/Author - First.kepub.epub")));
    EQUAL(readDeviceFile("kobold/Author - Renamed.kepub.epub"), std::string("epub one"));
    EQUAL(loadManifest().findByBookId("EPUB1")->path, "kobold/Author - Renamed.kepub.epub");
}

TEST(caseOnlyTitleChangeKeepsFile)
{
    // FAT treats both names as the same file; the Kobo shows the embedded title anyway.
    sync({"EPUB1"});
    m_server->setResponse("GET /api/v1/books/EPUB1",
                          {200, bookJson("EPUB1", "FIRST", "application/epub+zip", "h1")});
    const SyncReport report = sync({"EPUB1"});
    EQUAL(report.updated, 0);
    EQUAL(report.failed, 0);
    EQUAL(readDeviceFile("kobold/Author - First.kepub.epub"), std::string("epub one"));
}

TEST_MAIN
