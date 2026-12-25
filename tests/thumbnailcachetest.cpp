// SPDX-License-Identifier: MIT

#include "thumbnailcache.h"
#include "base/containers.h"
#include "base/datetime.h"
#include "base/files.h"
#include "base/json.h"
#include "base/httpclient.h"
#include "support/check.h"

#include <chrono>
#include <filesystem>
#include <string>
#include "support/fakehttpserver.h"
#include "komgaclient.h"


using namespace Kobold;
using namespace Kobold::Testing;

std::string fetch(ThumbnailCache &cache, ThumbnailCache::Kind kind, const std::string &id)
{
    std::optional<std::string> bytes;
    cache.thumbnail(kind, id, [&bytes](const std::string &b) {
        bytes = b;
    });
    [&]() {
        WAIT_FOR(bytes);
    }();
    return bytes.value_or(std::string());
}

// AAC 8
TEST(cachesOnDisk)
{
    FakeHttpServer server;
    server.setResponse("GET /api/v1/series/S1/thumbnail", {200, "series-jpeg", "image/jpeg"});
    server.setResponse("GET /api/v1/books/B1/thumbnail", {200, "book-jpeg", "image/jpeg"});
    HttpClient httpClient;
    KomgaClient client(&httpClient);
    client.setBaseUrl(server.url());
    client.setApiKey("key");
    Files::TemporaryFolder dir;
    ThumbnailCache cache(&client, dir.path());

    EQUAL(fetch(cache, ThumbnailCache::Kind::Series, "S1"), std::string("series-jpeg"));
    EQUAL(fetch(cache, ThumbnailCache::Kind::Book, "B1"), std::string("book-jpeg"));
    EQUAL(server.requests().size(), 2);
    EQUAL(valueOf(server.requests().front().headers, "x-api-key"), std::string("key"));

    // Second time: from the disk.
    EQUAL(fetch(cache, ThumbnailCache::Kind::Series, "S1"), std::string("series-jpeg"));
    EQUAL(server.requests().size(), 2);
    CHECK(cache.sizeBytes() > 0);

    // Old entries are fetched again.
    std::filesystem::last_write_time(dir.filePath("series-S1"), std::filesystem::file_time_type::clock::now() - std::chrono::days(8));
    fetch(cache, ThumbnailCache::Kind::Series, "S1");
    EQUAL(server.requests().size(), 3);

    cache.clear();
    EQUAL(cache.sizeBytes(), 0);
}

TEST(missingCoverIsEmpty)
{
    FakeHttpServer server;
    HttpClient httpClient;
    KomgaClient client(&httpClient);
    client.setBaseUrl(server.url());
    Files::TemporaryFolder dir;
    ThumbnailCache cache(&client, dir.path());
    CHECK(fetch(cache, ThumbnailCache::Kind::Book, "NOPE").empty());
    EQUAL(cache.sizeBytes(), 0);
}

TEST_MAIN
