// SPDX-License-Identifier: MIT

#include "progresssync.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/json.h"
#include "base/text.h"
#include "base/httpclient.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <map>
#include <set>
#include <string>
#include <vector>
#include "support/fakehttpserver.h"
#include "kobofixture.h"
#include "komgaclient.h"
#include "manifest.h"


using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
std::string bookJson(const std::string &id, int pages, const Json &readProgress = nullptr)
{
    return toCompactJson(Json::object({
                             {"id", id},
                             {"name", id},
                             {"seriesTitle", "Series"},
                             {"media",
                              Json::object({{"mediaType", "application/epub+zip"},
                                          {"status", "READY"},
                                          {"pagesCount", pages}})},
                             {"metadata", Json::object({{"title", std::string("Title " + id)}})},
                             {"readProgress", readProgress},
                         }));
}
}

std::unique_ptr<Files::TemporaryFolder> m_dir;
std::unique_ptr<FakeHttpServer> m_server;
std::unique_ptr<HttpClient> m_httpClient;
std::unique_ptr<KomgaClient> m_client;
std::string m_device;

void manage(const std::string &bookId, const std::string &path)
{
    Manifest manifest(m_device);
    CHECK(manifest.load());
    ManifestEntry entry;
    entry.komgaBookId = bookId;
    entry.path = path;
    manifest.upsert(entry);
    CHECK(manifest.save());
}

ProgressReport pull(bool dryRun = false, std::optional<std::set<std::string>> onlyBooks = std::nullopt)
{
    ProgressSync sync(m_client.get());
    std::optional<ProgressReport> report;
    sync.finished.connect([&report](const ProgressReport &r) {
        report = r;
    });
    sync.run(ProgressSync::Options{m_device, dryRun, onlyBooks, {}});
    [&]() {
        WAIT_FOR(report);
    }();
    return report.value_or(ProgressReport{});
}

std::vector<FakeHttpServer::Request> patches()
{
    std::vector<FakeHttpServer::Request> result;
    for (const FakeHttpServer::Request &request : m_server->requests()) {
        if (request.method == "PATCH") {
            result.push_back(request);
        }
    }
    return result;
}

SETUP
{
    m_dir = std::make_unique<Files::TemporaryFolder>();
    m_device = m_dir->filePath("KOBOeReader");
    createKoboDatabase(m_device,
                       {
                           "('file:///mnt/onboard/kobold/Done.kepub.epub', '6', 2, 100, '2026-10-16T12:00:00Z')",
                           "('file:///mnt/onboard/kobold/Half.kepub.epub', '6', 1, 50, '2026-10-16T12:00:00Z')",
                           "('file:///mnt/onboard/kobold/Unread.kepub.epub', '6', 0, 0, NULL)",
                           "('file:///mnt/onboard/kobold/Ahead.kepub.epub', '6', 1, 50, '2026-10-16T12:00:00Z')",
                           "('file:///mnt/onboard/Other/Mine.epub', '6', 1, 30, '2026-10-16T12:00:00Z')",
                       });
    manage("DONE", "kobold/Done.kepub.epub");
    manage("HALF", "kobold/Half.kepub.epub");
    manage("UNREAD", "kobold/Unread.kepub.epub");
    manage("AHEAD", "kobold/Ahead.kepub.epub");

    m_server = std::make_unique<FakeHttpServer>();
    m_server->setResponse("GET /api/v1/books/DONE", {200, bookJson("DONE", 200)});
    m_server->setResponse("GET /api/v1/books/HALF", {200, bookJson("HALF", 200)});
    m_server->setResponse("GET /api/v1/books/UNREAD", {200, bookJson("UNREAD", 200)});
    m_server->setResponse("GET /api/v1/books/AHEAD",
                          {200,
                           bookJson("AHEAD",
                                    200,
                                    Json::object({{"page", 180},
                                                {"completed", false},
                                                {"readDate", "2026-10-15T12:00:00Z"}}))});
    for (const std::string id : {"DONE", "HALF", "UNREAD", "AHEAD"}) {
        m_server->setResponse("PATCH /api/v1/books/" + id + "/read-progress", {204, {}});
    }

    m_httpClient = std::make_unique<HttpClient>();
    m_client = std::make_unique<KomgaClient>(m_httpClient.get());
    m_client->setBaseUrl(m_server->url());
    m_client->setApiKey("key");
}

// Shelf and local books have no server: they are neither sent nor failed.
TEST(shelfAndLocalBooksAreNotSent)
{
    {
        Manifest manifest(m_device);
        CHECK(manifest.load());
        manifest.remove("HALF");
        CHECK(manifest.save());
    }
    manage("local:0123456789abcdef", "kobold/Half.kepub.epub");
    const ProgressReport report = pull();
    EQUAL(report.withoutServer, 1);
    EQUAL(report.failed, 0);
    for (const FakeHttpServer::Request &request : m_server->requests()) {
        CHECK(!contains(request.target, "local"));
    }
}

// KAC 11: before Komga takes EPUB books over, only their progress is sent.
TEST(onlyTheGivenBooks)
{
    const ProgressReport report = pull(false, std::set<std::string>{"HALF"});
    EQUAL(report.updated, 1);
    EQUAL(patches().size(), 1);
    EQUAL(patches().front().target, std::string("/api/v1/books/HALF/read-progress"));
}

CLEANUP
{
    m_client.reset();
    m_httpClient.reset();
    m_server.reset();
    m_dir.reset();
}

// AC 15, 16, 17, 18
TEST(sendsOnlyUsefulUpdates)
{
    const ProgressReport report = pull();
    EQUAL(report.outcome, ProgressReport::Outcome::Completed);
    CHECK_WITH(report.failures.empty(), Text::join(report.failures, "\n"));
    EQUAL(report.updated, 2);
    EQUAL(report.unchanged, 2);
    EQUAL(report.unmatched, 1);

    std::map<std::string, std::string> bodies;
    for (const FakeHttpServer::Request &request : patches()) {
        bodies.insert_or_assign(request.target, request.body);
    }
    EQUAL(bodies.size(), 2);
    EQUAL(JsonValue::member(bodies, "/api/v1/books/DONE/read-progress"), std::string(R"({"completed":true})"));
    EQUAL(JsonValue::member(bodies, "/api/v1/books/HALF/read-progress"), std::string(R"({"page":100})"));
}

// AC 19
TEST(dryRunSendsNothing)
{
    const ProgressReport report = pull(true);
    EQUAL(report.changes.size(), 2);
    EQUAL(report.updated, 0);
    CHECK(patches().empty());
}

TEST(komgaErrorIsCountedAsFailure)
{
    m_server->setResponse("PATCH /api/v1/books/HALF/read-progress", {500, "{}"});
    const ProgressReport report = pull();
    EQUAL(report.updated, 1);
    EQUAL(report.failed, 1);
}

TEST(invalidManifestIsAnError)
{
    writeFile(Files::joined(m_device, Manifest::relativeFilePath()), "{broken");
    EQUAL(pull().outcome, ProgressReport::Outcome::ManifestError);
}

TEST(missingDatabaseIsAnError)
{
    CHECK(Files::remove(Files::joined(m_device, ".kobo/KoboReader.sqlite")));
    EQUAL(pull().outcome, ProgressReport::Outcome::DatabaseError);
}

TEST_MAIN
