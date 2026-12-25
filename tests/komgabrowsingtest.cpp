// SPDX-License-Identifier: MIT

#include "support/fakehttpserver.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/url.h"
#include "base/httpclient.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>
#include <vector>
#include "komgaclient.h"


using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
Json seriesJson(int index)
{
    return Json::object({
        {"id", formatted("S%1", index)},
        {"libraryId", "L1"},
        {"name", formatted("folder-%1", index)},
        {"booksCount", index},
        {"metadata", Json::object({{"title", formatted("Series %1", index)}})},
    });
}

// Serves `total` series, `size` per page, as Komga does.
FakeHttpServer::Response pagedSeries(const FakeHttpServer::Request &request, int total)
{
    const int page = int(Text::toInteger(request.query("page")).value_or(0));
    const int size = int(Text::toInteger(request.query("size")).value_or(0));
    Json content = Json::array();
    for (int i = page * size; i < std::min(total, (page + 1) * size); ++i) {
        content.push_back(seriesJson(i));
    }
    const bool last = (page + 1) * size >= total;
    const Json body = Json::object({{"content", content}, {"last", last}, {"totalElements", total}});
    return {200, toCompactJson(body)};
}
}

std::unique_ptr<FakeHttpServer> m_server;
std::unique_ptr<HttpClient> m_httpClient;
std::unique_ptr<KomgaClient> m_client;

template<typename T, typename Call>
KomgaResult<T> await(Call call)
{
    std::optional<KomgaResult<T>> result;
    call([&result](const KomgaResult<T> &r) {
        result = r;
    });
    [&]() {
        WAIT_FOR(result);
    }();
    return result.value_or(KomgaResult<T>{});
}

Json lastBody()
{
    return parseJson(m_server->requests().back().body).value.value_or(Json());
}

SETUP
{
    m_server = std::make_unique<FakeHttpServer>();
    m_httpClient = std::make_unique<HttpClient>();
    m_client = std::make_unique<KomgaClient>(m_httpClient.get());
    m_client->setBaseUrl(m_server->url());
    m_client->setApiKey("key");
}

CLEANUP
{
    m_client.reset();
    m_httpClient.reset();
    m_server.reset();
}

// LAC 10
TEST(everyPageIsRead)
{
    m_server->setHandler("POST /api/v1/series/list", [](const FakeHttpServer::Request &request) {
        return pagedSeries(request, 5);
    });
    m_client->setPageSize(2);

    const auto result = await<std::vector<KomgaSeries>>([](auto callback) {
        m_client->fetchSeries(std::string(), callback);
    });
    CHECK_WITH(result.ok(), result.error.message);
    EQUAL(result.value.size(), 5);
    EQUAL(result.value.back().id, "S4");
    EQUAL(result.value.back().title, "Series 4");
    EQUAL(result.value.back().booksCount, 4);
    EQUAL(m_server->requests().size(), 3);
    EQUAL(m_server->requests().at(2).query("page"), "2");
    EQUAL(lastBody(), Json::object());
}

TEST(errorOnALaterPageIsReported)
{
    int calls = 0;
    m_server->setHandler("POST /api/v1/series/list", [&calls](const FakeHttpServer::Request &request) {
        return ++calls == 1 ? pagedSeries(request, 5) : FakeHttpServer::Response{500, "{}"};
    });
    m_client->setPageSize(2);
    const auto result = await<std::vector<KomgaSeries>>([](auto callback) {
        m_client->fetchSeries(std::string(), callback);
    });
    EQUAL(result.error.kind, KomgaError::Kind::Http);
}

TEST(seriesOfOneLibrary)
{
    m_server->setHandler("POST /api/v1/series/list", [](const FakeHttpServer::Request &request) {
        return pagedSeries(request, 1);
    });
    await<std::vector<KomgaSeries>>([](auto callback) {
        m_client->fetchSeries("L1", callback);
    });
    const Json condition = JsonValue::object(JsonValue::object(lastBody(), "condition"), "libraryId");
    EQUAL(JsonValue::text(condition, "operator"), "is");
    EQUAL(JsonValue::text(condition, "value"), "L1");
}

TEST(countSeriesReadsTotal)
{
    m_server->setHandler("POST /api/v1/series/list", [](const FakeHttpServer::Request &request) {
        return pagedSeries(request, 42);
    });
    const auto result = await<int>([](auto callback) {
        m_client->countSeries("L1", callback);
    });
    CHECK(result.ok());
    EQUAL(result.value, 42);
    EQUAL(m_server->requests().front().query("size"), "1");
}

TEST(oneSeriesWithReadingDirection)
{
    m_server->setResponse("GET /api/v1/series/S1", {200, R"({"id": "S1", "metadata": {"title": "Naruto", "readingDirection": "RIGHT_TO_LEFT"}})"});
    const auto result = await<KomgaSeries>([](auto callback) {
        m_client->fetchOneSeries("S1", callback);
    });
    CHECK_WITH(result.ok(), result.error.message);
    EQUAL(result.value.readingDirection, "RIGHT_TO_LEFT");
    CHECK(result.value.isRightToLeft());

    const auto missing = await<KomgaSeries>([](auto callback) {
        m_client->fetchOneSeries("NOPE", callback);
    });
    EQUAL(missing.error.kind, KomgaError::Kind::NotFound);
}

TEST(librariesAreAnArray)
{
    m_server->setResponse("GET /api/v1/libraries", {200, R"([{"id": "L1", "name": "Mangas"}, {"id": "L2", "name": "BD"}])"});
    const auto result = await<std::vector<KomgaLibrary>>([](auto callback) {
        m_client->fetchLibraries(callback);
    });
    CHECK_WITH(result.ok(), result.error.message);
    EQUAL(result.value.size(), 2);
    EQUAL(result.value.at(1).name, "BD");
}

TEST(booksOfSeriesFilterAndSort)
{
    m_server->setResponse(
        "POST /api/v1/books/list",
        {200, R"({"content": [{"id": "B1", "seriesId": "S1", "libraryId": "L1", "metadata": {"title": "t1", "numberSort": 1.5}}], "last": true})"});
    const auto result = await<std::vector<KomgaBook>>([](auto callback) {
        m_client->fetchSeriesBooks("S1", callback);
    });
    CHECK_WITH(result.ok(), result.error.message);
    EQUAL(result.value.front().seriesId, "S1");
    EQUAL(result.value.front().libraryId, "L1");
    EQUAL(result.value.front().numberSort, 1.5);
    EQUAL(m_server->requests().front().query("sort"), "metadata.numberSort,asc");
    EQUAL(JsonValue::text(JsonValue::object(JsonValue::object(lastBody(), "condition"), "seriesId"), "value"),
             "S1");
}

TEST(collectionsAndReadLists)
{
    m_server->setResponse("GET /api/v1/collections",
                          {200, R"({"content": [{"id": "C1", "name": "Best", "ordered": true, "seriesIds": ["S2", "S1"]}], "last": true})"});
    m_server->setResponse("GET /api/v1/collections/C1/series", {200, R"({"content": [{"id": "S1", "metadata": {"title": "One"}}], "last": true})"});
    m_server->setResponse("GET /api/v1/readlists",
                          {200, R"({"content": [{"id": "R1", "name": "Kobo", "ordered": false, "bookIds": ["B1"]}], "last": true})"});
    m_server->setResponse("GET /api/v1/readlists/R1/books", {200, R"({"content": [{"id": "B1", "metadata": {"title": "t"}}], "last": true})"});

    const auto collections = await<std::vector<KomgaCollection>>([](auto callback) {
        m_client->fetchCollections("L1", callback);
    });
    EQUAL(collections.value.front().seriesIds, StringList({"S2", "S1"}));
    CHECK(collections.value.front().ordered);
    EQUAL(m_server->requests().back().query("library_id"), "L1");

    const auto series = await<std::vector<KomgaSeries>>([](auto callback) {
        m_client->fetchCollectionSeries("C1", std::string(), callback);
    });
    EQUAL(series.value.front().title, "One");
    CHECK(!Text::contains(m_server->requests().back().target, "library_id"));

    const auto readLists = await<std::vector<KomgaReadList>>([](auto callback) {
        m_client->fetchReadLists(std::string(), callback);
    });
    EQUAL(readLists.value.front().name, "Kobo");

    const auto books = await<std::vector<KomgaBook>>([](auto callback) {
        m_client->fetchReadListBooks("R1", std::string(), callback);
    });
    EQUAL(books.value.front().id, "B1");
}

TEST(searchWithinLibrary)
{
    m_server->setResponse("POST /api/v1/books/list", {200, R"({"content": [], "last": true})"});
    await<std::vector<KomgaBook>>([](auto callback) {
        m_client->searchBooks("tome", 25, callback, "L2");
    });
    const Json body = lastBody();
    EQUAL(JsonValue::text(body, "fullTextSearch"), "tome");
    EQUAL(JsonValue::text(JsonValue::object(JsonValue::object(body, "condition"), "libraryId"), "value"),
             "L2");
}

TEST_MAIN
