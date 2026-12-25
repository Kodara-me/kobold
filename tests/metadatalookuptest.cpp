// SPDX-License-Identifier: MIT

#include "support/fakehttpserver.h"
#include "base/containers.h"
#include "base/json.h"
#include "base/url.h"
#include "base/httpclient.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>
#include <vector>
#include "metadatalookup.h"


using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
const std::string OpenLibrary = R"({"docs": [{"key": "/works/OL1W", "title": "Le Griffon Noir", "author_name": ["Mercedes Lackey"],
    "first_publish_year": 1994, "publisher": ["Pocket"], "language": ["fre"], "subject": ["Fantasy", "Magic"],
    "isbn": ["2266000000", "9782266000000"], "cover_i": 42}]})";

const std::string Google = R"({"items": [{"id": "G1", "volumeInfo": {"title": "Le Griffon Noir", "authors": ["Mercedes Lackey"],
    "publisher": "Pocket", "publishedDate": "2003-05", "description": "<p>A <b>mage</b>.</p>", "categories": ["Fiction"],
    "language": "fr", "maturityRating": "NOT_MATURE",
    "industryIdentifiers": [{"type": "ISBN_10", "identifier": "2266000000"}, {"type": "ISBN_13", "identifier": "9782266000001"}],
    "imageLinks": {"thumbnail": "http://books.google.com/cover.jpg"}}}]})";

const std::string ComicVineIssues = R"({"results": [{"id": 77, "name": "", "issue_number": "3", "volume": {"name": "Astérix"},
    "cover_date": "1963-01-01", "description": "<p>Gaul.</p>", "image": {"medium_url": "https://cv/3.jpg"}}]})";

const std::string ComicVineVolumes = R"({"results": [{"id": 9, "name": "Astérix", "start_year": "1961", "publisher": {"name": "Dargaud"},
    "deck": "Gauls against Rome.", "image": {"medium_url": "https://cv/a.jpg"}}]})";
}

TEST(parsesOpenLibrary)
{
    const std::vector<LookupResult> results = MetadataLookup::parseOpenLibrary(OpenLibrary, Url::parse("https://covers.example"), false);
    EQUAL(results.size(), 1);
    const BookMetadata &m = results.front().metadata;
    EQUAL(m.title, "Le Griffon Noir");
    EQUAL(m.authors, StringList({"Mercedes Lackey"}));
    EQUAL(m.language, "fr");
    EQUAL(m.isbn, "9782266000000");
    EQUAL(m.releaseDate, Date(1994, 1, 1));
    EQUAL(results.front().coverUrl, Url::parse("https://covers.example/b/id/42-L.jpg"));
    CHECK(contains(results.front().label, "Open Library"));
}

TEST(parsesGoogleBooks)
{
    const std::vector<LookupResult> results = MetadataLookup::parseGoogleBooks(Google, true);
    EQUAL(results.size(), 1);
    const LookupResult &result = results.front();
    EQUAL(result.metadata.summary, "A mage.");
    EQUAL(result.metadata.releaseDate, Date(2003, 5, 1));
    EQUAL(result.metadata.isbn, "9782266000001");
    EQUAL(result.metadata.ageRating, -1);
    EQUAL(result.coverUrl.scheme, "https");
    // For a series, the summary and genres are proposed to the series too.
    EQUAL(result.series.summary, "A mage.");
    EQUAL(result.series.genres, StringList({"Fiction"}));
}

TEST(parsesComicVine)
{
    const std::vector<LookupResult> issues = MetadataLookup::parseComicVine(ComicVineIssues, false);
    EQUAL(issues.size(), 1);
    EQUAL(issues.front().metadata.series, "Astérix");
    EQUAL(*issues.front().metadata.number, 3.0);
    EQUAL(issues.front().metadata.title, "Astérix #3");
    EQUAL(issues.front().metadata.summary, "Gaul.");

    const std::vector<LookupResult> volumes = MetadataLookup::parseComicVine(ComicVineVolumes, true);
    EQUAL(volumes.front().series.name, "Astérix");
    EQUAL(volumes.front().series.summary, "Gauls against Rome.");
    EQUAL(volumes.front().metadata.publisher, "Dargaud");
}

// Books: Open Library, then Google Books; comics: ComicVine with a key, the books sources
// without one. Nothing else is asked.
TEST(searchesInOrder)
{
    FakeHttpServer server;
    server.setResponse("GET /search.json", {200, OpenLibrary});
    server.setResponse("GET /books/v1/volumes", {200, Google});
    server.setResponse("GET /api/search/", {200, ComicVineIssues});
    HttpClient httpClient;
    MetadataLookup lookup(&httpClient);
    for (const char *source : {"openlibrary", "openlibrary-covers", "google", "comicvine"}) {
        lookup.setBaseUrl(source, server.url());
    }

    std::vector<LookupResult> results;
    bool done = false;
    lookup.search(LookupQuery{std::string(), "Le Griffon Noir", "Lackey", false, false},
                  [&](const std::vector<LookupResult> &found, const std::string &) {
                      results = found;
                      done = true;
                  });
    WAIT_FOR(done);
    EQUAL(results.size(), 2);
    EQUAL(results.at(0).source, "openlibrary");
    EQUAL(results.at(1).source, "google");
    EQUAL(server.requests().back().query("q"), "intitle:\"Le Griffon Noir\" inauthor:\"Lackey\"");

    // A comic without a ComicVine key goes to the books sources.
    done = false;
    lookup.search(LookupQuery{std::string(), "Astérix", std::string(), true, false}, [&](const std::vector<LookupResult> &found, const std::string &) {
        results = found;
        done = true;
    });
    WAIT_FOR(done);
    EQUAL(results.front().source, "openlibrary");
    for (const auto &request : server.requests()) {
        CHECK(!request.target.starts_with("/api/search/"));
    }

    lookup.setComicVineKey("KEY");
    done = false;
    lookup.search(LookupQuery{std::string(), "Astérix", std::string(), true, false}, [&](const std::vector<LookupResult> &found, const std::string &) {
        results = found;
        done = true;
    });
    WAIT_FOR(done);
    EQUAL(results.size(), 1);
    EQUAL(results.front().source, "comicvine");
    EQUAL(valueOf(server.requests().back().headers, "user-agent"), std::string("Kobold"));

    // Neither a title nor an ISBN: nothing is sent.
    const std::size_t sent = server.requests().size();
    std::string error;
    lookup.search(LookupQuery{}, [&](const std::vector<LookupResult> &, const std::string &message) {
        error = message;
    });
    CHECK(!error.empty());
    EQUAL(server.requests().size(), sent);
}

TEST_MAIN
