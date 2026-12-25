// SPDX-License-Identifier: MIT

#include "komgaclient.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/json.h"
#include "base/logging.h"
#include "base/httpclient.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>
#include <vector>
#include "support/fakehttpserver.h"


using namespace Kobold;
using namespace Kobold::Testing;
using namespace std::chrono_literals;

namespace
{
const std::string ApiKey = "secret-api-key-0123456789";

const std::string BookJson = R"({
    "id": "0ABC", "name": "dispossessed", "seriesTitle": "Hainish",
    "fileHash": "h1", "fileLastModified": "2026-09-01T10:00:00Z", "sizeBytes": 42,
    "media": {"mediaType": "application/epub+zip", "status": "READY", "pagesCount": 300, "epubIsKepub": false},
    "metadata": {"title": "The Dispossessed", "authors": [{"name": "Ursula K. Le Guin", "role": "writer"}]}
})";

StringList capturedMessages;

}

std::unique_ptr<FakeHttpServer> m_server;
std::unique_ptr<HttpClient> m_httpClient;
std::unique_ptr<KomgaClient> m_client;

SETUP
{
    m_server = std::make_unique<FakeHttpServer>();
    m_httpClient = std::make_unique<HttpClient>();
    m_client = std::make_unique<KomgaClient>(m_httpClient.get());
    m_client->setBaseUrl(m_server->url());
    m_client->setApiKey(ApiKey);
    m_client->setTransferTimeout(5s);
}

CLEANUP
{
    m_client.reset();
    m_httpClient.reset();
    m_server.reset();
}

TEST(fetchCurrentUserSendsApiKey)
{
    m_server->setResponse("GET /api/v2/users/me", {200, R"({"id": "U1", "email": "reader@example.com"})"});

    std::optional<KomgaResult<KomgaUser>> result;
    m_client->fetchCurrentUser([&result](const KomgaResult<KomgaUser> &r) {
        result = r;
    });
    WAIT_FOR(result);
    CHECK_WITH(result->ok(), result->error.message);
    EQUAL(result->value.email, "reader@example.com");

    EQUAL(m_server->requests().size(), 1);
    const FakeHttpServer::Request &request = m_server->requests().front();
    EQUAL(request.method, std::string("GET"));
    EQUAL(request.target, std::string("/api/v2/users/me"));
    EQUAL(valueOf(request.headers, "x-api-key"), ApiKey);
    EQUAL(valueOf(request.headers, "accept"), std::string("application/json"));
    CHECK(valueOf(request.headers, "user-agent").starts_with("kobold/"));
}

TEST(unauthorizedIsReported)
{
    const struct {
        const char *label;
        int status;
    } rows[] = {
        {"401", 401},
        {"403", 403},
    };
    for (const auto &[label, status] : rows) {
        currentCase() = label;
        m_server->setResponse("GET /api/v2/users/me", {status, "{}"});

        std::optional<KomgaResult<KomgaUser>> result;
        m_client->fetchCurrentUser([&result](const KomgaResult<KomgaUser> &r) {
            result = r;
        });
        WAIT_FOR(result);
        EQUAL(result->error.kind, KomgaError::Kind::Unauthorized);
        EQUAL(result->error.httpStatus, status);
    }
}

TEST(fetchBookParsesBook)
{
    m_server->setResponse("GET /api/v1/books/0ABC", {200, BookJson});

    std::optional<KomgaResult<KomgaBook>> result;
    m_client->fetchBook("0ABC", [&result](const KomgaResult<KomgaBook> &r) {
        result = r;
    });
    WAIT_FOR(result);
    CHECK_WITH(result->ok(), result->error.message);
    EQUAL(result->value.id, "0ABC");
    EQUAL(result->value.title, "The Dispossessed");
    EQUAL(result->value.pagesCount, 300);
}

TEST(fetchBookNotFound)
{
    std::optional<KomgaResult<KomgaBook>> result;
    m_client->fetchBook("MISSING", [&result](const KomgaResult<KomgaBook> &r) {
        result = r;
    });
    WAIT_FOR(result);
    EQUAL(result->error.kind, KomgaError::Kind::NotFound);
    EQUAL(result->error.message, "not found in Komga");
}

TEST(invalidJsonIsReported)
{
    m_server->setResponse("GET /api/v1/books/0ABC", {200, "not json"});

    std::optional<KomgaResult<KomgaBook>> result;
    m_client->fetchBook("0ABC", [&result](const KomgaResult<KomgaBook> &r) {
        result = r;
    });
    WAIT_FOR(result);
    EQUAL(result->error.kind, KomgaError::Kind::InvalidResponse);
}

TEST(serverErrorIsReported)
{
    m_server->setResponse("GET /api/v1/books/0ABC", {500, "{}"});

    std::optional<KomgaResult<KomgaBook>> result;
    m_client->fetchBook("0ABC", [&result](const KomgaResult<KomgaBook> &r) {
        result = r;
    });
    WAIT_FOR(result);
    EQUAL(result->error.kind, KomgaError::Kind::Http);
    EQUAL(result->error.httpStatus, 500);
}

TEST(searchBooksPostsFullTextSearch)
{
    m_server->setResponse("POST /api/v1/books/list", {200, "{\"content\": [" + BookJson + "], \"totalElements\": 1}"});

    std::optional<KomgaResult<std::vector<KomgaBook>>> result;
    m_client->searchBooks("le guin", 20, [&result](const KomgaResult<std::vector<KomgaBook>> &r) {
        result = r;
    });
    WAIT_FOR(result);
    CHECK_WITH(result->ok(), result->error.message);
    EQUAL(result->value.size(), 1);
    EQUAL(result->value.front().id, "0ABC");

    const FakeHttpServer::Request &request = m_server->requests().front();
    EQUAL(request.target, std::string("/api/v1/books/list?size=20"));
    EQUAL(valueOf(request.headers, "content-type"), std::string("application/json"));
    EQUAL(JsonValue::text(parseJson(request.body).value.value_or(Json()), "fullTextSearch"), "le guin");
}

TEST(downloadWritesFile)
{
    const std::string content(256 * 1024, 'x');
    m_server->setResponse("GET /api/v1/books/0ABC/file", {200, content, "application/epub+zip"});

    Files::TemporaryFolder dir;
    const std::string path = dir.filePath("book.epub");
    std::optional<KomgaError> error;
    m_client->downloadBookFile("0ABC", path, [&error](const KomgaError &e) {
        error = e;
    });
    WAIT_FOR(error);
    CHECK_WITH(!error->isError(), error->message);

    EQUAL(readFile(path), content);
    EQUAL(valueOf(m_server->requests().front().headers, "x-api-key"), ApiKey);
}

TEST(failedDownloadLeavesNoFile)
{
    Files::TemporaryFolder dir;
    const std::string path = dir.filePath("book.epub");
    std::optional<KomgaError> error;
    m_client->downloadBookFile("MISSING", path, [&error](const KomgaError &e) {
        error = e;
    });
    WAIT_FOR(error);
    EQUAL(error->kind, KomgaError::Kind::NotFound);
    CHECK(!Files::exists(path));
    EQUAL(Files::entries(dir.path(), {.files = true, .folders = true, .hidden = true}).size(), 0);
}

TEST(updateReadProgressSendsPatch)
{
    const struct {
        const char *label;
        std::optional<int> page;
        std::optional<bool> completed;
        std::string expectedBody;
    } rows[] = {
        {"page", std::optional<int>(42), std::optional<bool>(), std::string(R"({"page":42})")},
        {"completed", std::optional<int>(), std::optional<bool>(true), std::string(R"({"completed":true})")},
    };
    for (const auto &[label, page, completed, expectedBody] : rows) {
        currentCase() = label;
        m_server->setResponse("PATCH /api/v1/books/0ABC/read-progress", {204, {}});

        std::optional<KomgaError> error;
        m_client->updateReadProgress("0ABC", page, completed, [&error](const KomgaError &e) {
            error = e;
        });
        WAIT_FOR(error);
        CHECK_WITH(!error->isError(), error->message);

        const FakeHttpServer::Request &request = m_server->requests().back();
        EQUAL(request.method, std::string("PATCH"));
        EQUAL(request.target, std::string("/api/v1/books/0ABC/read-progress"));
        EQUAL(request.body, expectedBody);
    }
}

TEST(baseUrlSubPathIsKept)
{
    m_client->setBaseUrl(Url::parse(m_server->url().toString() + "/komga/"));
    m_server->setResponse("GET /komga/api/v2/users/me", {200, R"({"id": "U1", "email": "a@b"})"});

    std::optional<KomgaResult<KomgaUser>> result;
    m_client->fetchCurrentUser([&result](const KomgaResult<KomgaUser> &r) {
        result = r;
    });
    WAIT_FOR(result);
    CHECK_WITH(result->ok(), result->error.message);
}

TEST(bookIdIsPercentEncoded)
{
    std::optional<KomgaResult<KomgaBook>> result;
    m_client->fetchBook("../users/me", [&result](const KomgaResult<KomgaBook> &r) {
        result = r;
    });
    WAIT_FOR(result);
    EQUAL(m_server->requests().front().target, std::string("/api/v1/books/..%2Fusers%2Fme"));
}

TEST(unreachableServerIsNetworkError)
{
    const Url url = m_server->url();
    m_server.reset();
    m_client->setBaseUrl(url);

    std::optional<KomgaResult<KomgaUser>> result;
    m_client->fetchCurrentUser([&result](const KomgaResult<KomgaUser> &r) {
        result = r;
    });
    WAIT_FOR(result);
    EQUAL(result->error.kind, KomgaError::Kind::Network);
}

// KAC 4, 6: the roles come with the user; a created key comes back with its value.
TEST(createsAnApiKey)
{
    m_server->setResponse("GET /api/v2/users/me", {200, R"({"id": "U1", "email": "r@example.com", "roles": ["FILE_DOWNLOAD", "KOBO_SYNC"]})"});
    m_server->setResponse("POST /api/v2/users/me/api-keys", {200, R"json({"id": "K1", "comment": "Kobold – Clara 2E (N1)", "key": "SECRET", "userId": "U1"})json"});

    std::optional<KomgaResult<KomgaUser>> user;
    m_client->fetchCurrentUser([&user](const KomgaResult<KomgaUser> &r) {
        user = r;
    });
    WAIT_FOR(user);
    EQUAL(user->value.roles, (StringList{"FILE_DOWNLOAD", "KOBO_SYNC"}));

    std::optional<KomgaResult<KomgaApiKey>> created;
    m_client->createApiKey("Kobold – Clara 2E (N1)", [&created](const KomgaResult<KomgaApiKey> &r) {
        created = r;
    });
    WAIT_FOR(created);
    CHECK_WITH(created->ok(), created->error.message);
    EQUAL(created->value.id, "K1");
    EQUAL(created->value.key, "SECRET");

    const FakeHttpServer::Request &request = m_server->requests().back();
    EQUAL(request.method, std::string("POST"));
    const Json body = parseJson(request.body).value.value_or(Json());
    EQUAL(JsonValue::text(body, "comment"), "Kobold – Clara 2E (N1)");
}

TEST(listsAndDeletesApiKeys)
{
    m_server->setResponse("GET /api/v2/users/me/api-keys", {200, R"([{"id": "K1", "comment": "a"}, {"id": "K2", "comment": "b"}])"});
    m_server->setResponse("DELETE /api/v2/users/me/api-keys/K2", {204, std::string()});
    m_server->setResponse("DELETE /api/v1/syncpoints/me", {204, std::string()});

    std::optional<KomgaResult<std::vector<KomgaApiKey>>> keys;
    m_client->fetchApiKeys([&keys](const KomgaResult<std::vector<KomgaApiKey>> &r) {
        keys = r;
    });
    WAIT_FOR(keys);
    EQUAL(keys->value.size(), 2);
    EQUAL(keys->value.at(1).comment, "b");
    CHECK(keys->value.at(1).key.empty());

    std::optional<KomgaError> deleted;
    m_client->deleteApiKey("K2", [&deleted](const KomgaError &e) {
        deleted = e;
    });
    WAIT_FOR(deleted);
    CHECK(!deleted->isError());
    EQUAL(m_server->requests().back().method, std::string("DELETE"));

    // KAC 13.
    std::optional<KomgaError> reset;
    m_client->deleteSyncPoints("K1", [&reset](const KomgaError &e) {
        reset = e;
    });
    WAIT_FOR(reset);
    CHECK(!reset->isError());
    EQUAL(m_server->requests().back().target, std::string("/api/v1/syncpoints/me?key_id=K1"));
}

// KAC 5: basic authentication replaces the API key, without cookies.
TEST(basicCredentialsReplaceTheApiKey)
{
    m_server->setResponse("POST /api/v2/users/me/api-keys", {200, R"({"id": "K1", "key": "SECRET"})"});
    KomgaClient signIn(m_httpClient.get());
    signIn.setBaseUrl(m_server->url());
    signIn.setBasicCredentials("r@example.com", "pa:ss");

    std::optional<KomgaResult<KomgaApiKey>> created;
    signIn.createApiKey("c", [&created](const KomgaResult<KomgaApiKey> &r) {
        created = r;
    });
    WAIT_FOR(created);
    CHECK(created->ok());

    const FakeHttpServer::Request &request = m_server->requests().back();
    EQUAL(valueOf(request.headers, "authorization"), std::string("Basic ") + Text::base64("r@example.com:pa:ss"));
    CHECK(!contains(request.headers, "x-api-key"));
    CHECK(!contains(request.headers, "cookie"));
}

TEST(apiKeyNeverLogged)
{
    capturedMessages.clear();
    Log::setHandler([](const std::string &message) {
        capturedMessages.push_back(message);
    });

    m_server->setResponse("GET /api/v1/books/0ABC", {200, BookJson});
    bool done = false;
    m_client->fetchBook("0ABC", [&done](const KomgaResult<KomgaBook> &) {
        done = true;
    });
    WAIT_FOR(done);
    done = false;
    m_client->fetchBook("MISSING", [&done](const KomgaResult<KomgaBook> &) {
        done = true;
    });
    WAIT_FOR(done);

    Log::setHandler({});

    CHECK(!capturedMessages.empty());
    for (const std::string &message : capturedMessages) {
        CHECK_WITH(!contains(message, ApiKey), message);
    }
}

TEST_MAIN
