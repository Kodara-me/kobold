// SPDX-License-Identifier: MIT

#include "selectionresolver.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/httpclient.h"
#include "support/check.h"

#include <string>
#include "support/fakehttpserver.h"
#include "komgaclient.h"
#include "selectionstore.h"


using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
Json book(const std::string &id, const std::string &seriesId, double number)
{
    return Json::object({
        {"id", id},
        {"seriesId", seriesId},
        {"metadata", Json::object({{"title", id}, {"numberSort", number}})},
    });
}

std::string page(const Json &content)
{
    return toCompactJson(Json::object({{"content", content}, {"last", true}}));
}
}

std::unique_ptr<Files::TemporaryFolder> m_dir;
std::unique_ptr<FakeHttpServer> m_server;
std::unique_ptr<HttpClient> m_httpClient;
std::unique_ptr<KomgaClient> m_client;
std::unique_ptr<SelectionStore> m_selection;

ResolvedSelection resolve()
{
    std::optional<ResolvedSelection> result;
    resolveSelection(m_client.get(), *m_selection, [&result](const ResolvedSelection &r) {
        result = r;
    });
    [&]() {
        WAIT_FOR(result);
    }();
    return result.value_or(ResolvedSelection{});
}

SETUP
{
    m_dir = std::make_unique<Files::TemporaryFolder>();
    m_selection = std::make_unique<SelectionStore>(m_dir->filePath("selection.json"));
    CHECK(m_selection->load());

    m_server = std::make_unique<FakeHttpServer>();
    m_server->setResponse("GET /api/v1/series/NARUTO", {200, R"({"id": "NARUTO", "metadata": {"title": "Naruto"}})"});
    m_server->setResponse("GET /api/v1/series/RANMA", {200, R"({"id": "RANMA", "metadata": {"title": "Ranma"}})"});
    // Books of a series, chosen from the seriesId condition of the request.
    m_server->setHandler("POST /api/v1/books/list", [](const FakeHttpServer::Request &request) {
        const std::string seriesId = JsonValue::text(JsonValue::object(JsonValue::object(parseJson(request.body).value.value_or(Json()), "condition"), "seriesId"), "value");
        Json books = Json::array();
        const int count = seriesId == "NARUTO" ? 12 : 3;
        for (int i = 1; i <= count; ++i) {
            books.push_back(book(formatted("%1-%2", seriesId, i), seriesId, i));
        }
        return FakeHttpServer::Response{200, page(books)};
    });
    m_server->setResponse("GET /api/v1/collections/BEST", {200, R"({"id": "BEST", "name": "Best", "seriesIds": ["RANMA"]})"});
    m_server->setResponse("GET /api/v1/collections/BEST/series", {200, R"({"content": [{"id": "RANMA", "metadata": {"title": "Ranma"}}], "last": true})"});
    m_server->setResponse("GET /api/v1/readlists/KOBO", {200, R"({"id": "KOBO", "name": "Kobo", "bookIds": ["X1"]})"});
    m_server->setResponse("GET /api/v1/readlists/KOBO/books", {200, page(Json::array({book("X1", "OTHER", 1)}))});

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
    m_selection.reset();
    m_dir.reset();
}

TEST(directBooksOnlyNeedNoRequest)
{
    m_selection->add("B");
    m_selection->add("A");
    const ResolvedSelection result = resolve();
    CHECK(result.ok());
    EQUAL(result.bookIds, StringList({"A", "B"}));
    CHECK(m_server->requests().empty());
}

// SAC 2, 6
TEST(seriesRangeAndDuplicates)
{
    m_selection->add("NARUTO-2");
    m_selection->followSeries("NARUTO", "1-3,10-");
    const ResolvedSelection result = resolve();
    CHECK_WITH(result.ok(), result.errorString);
    EQUAL(result.groups.size(), 1);
    EQUAL(result.groups.front().name, "Naruto");
    EQUAL(result.groups.front().books.size(), 6);
    EQUAL(result.bookIds.size(), 6);
    EQUAL(result.bookIds.front(), "NARUTO-2");
    CHECK(contains(result, "NARUTO-12"));
    CHECK(!contains(result, "NARUTO-5"));
    EQUAL(result.groupOf("NARUTO-10")->description(), "series Naruto");
    EQUAL(result.groupOf("ELSEWHERE"), nullptr);
}

// SAC 5
TEST(collectionsAndReadLists)
{
    m_selection->followCollection("BEST");
    m_selection->followReadList("KOBO");
    const ResolvedSelection result = resolve();
    CHECK_WITH(result.ok(), result.errorString);
    EQUAL(result.groups.size(), 2);
    EQUAL(result.groups.at(0).description(), "collection Best");
    EQUAL(result.groups.at(0).books.size(), 3);
    EQUAL(result.groups.at(1).description(), "read list Kobo");
    EQUAL(result.bookIds.size(), 4);
}

// SAC 9
TEST(deletedSeriesIsGroupMissing)
{
    m_selection->followSeries("GONE", std::string());
    const ResolvedSelection result = resolve();
    EQUAL(result.status, ResolvedSelection::Status::GroupMissing);
    CHECK_WITH(contains(result.errorString, "kobold select remove --series GONE"), result.errorString);
    CHECK(result.bookIds.empty());
}

// SAC 10
TEST(komgaErrorStopsResolution)
{
    m_selection->add("A");
    m_selection->followReadList("KOBO");
    m_server->setResponse("GET /api/v1/readlists/KOBO/books", {500, "{}"});
    const ResolvedSelection result = resolve();
    EQUAL(result.status, ResolvedSelection::Status::KomgaError);
    CHECK(result.bookIds.empty());
}

TEST(emptyGroupIsNotAnError)
{
    m_server->setResponse("GET /api/v1/readlists/KOBO/books", {200, page({})});
    m_selection->followReadList("KOBO");
    const ResolvedSelection result = resolve();
    CHECK(result.ok());
    CHECK(result.bookIds.empty());
}

TEST_MAIN
