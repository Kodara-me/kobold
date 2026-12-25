// SPDX-License-Identifier: MIT

#pragma once

#include "shelfmetadata.h"
#include "base/eventloop.h"
#include "base/httpclient.h"
#include "base/url.h"

#include <map>
#include <string>
#include <vector>

#include <functional>


namespace Kobold
{

// What to look for (SPEC-SHELF.md §4.3): by ISBN when known, otherwise by title and author.
struct LookupQuery {
    std::string isbn;
    std::string title;
    std::string author;
    // A comic: ComicVine when it has a key. A series: series results.
    bool comic = false;
    bool series = false;
};

struct LookupResult {
    // "openlibrary", "google" or "comicvine".
    std::string source;
    std::string id;
    // "Title — Author (year)", for the list.
    std::string label;
    // For a book; for a series, summary, genres and age go into series too.
    BookMetadata metadata;
    SeriesMetadata series;
    Url coverUrl;
};

// Searches Open Library and Google Books (no account), and ComicVine with the user's key, on
// request only. Nothing is sent otherwise.
class MetadataLookup
{
public:
    using Done = std::function<void(const std::vector<LookupResult> &results, const std::string &errorString)>;

    explicit MetadataLookup(HttpClient *httpClient);

    void setComicVineKey(const std::string &key);
    // Tests: the base address of "openlibrary", "openlibrary-covers", "google" or "comicvine".
    void setBaseUrl(const std::string &source, const Url &url);

    // Books: Open Library, then Google Books. Comics: ComicVine when it has a key, otherwise as
    // books. Calls done once, with every result in that order; errorString when none came.
    void search(const LookupQuery &query, Done done);
    // Downloads a cover found by search(); empty on error.
    void fetchCover(const Url &url, std::function<void(const std::string &data)> done);

    // Pure parsers of the answers, for the tests.
    static std::vector<LookupResult> parseOpenLibrary(const std::string &json, const Url &coversBase, bool series);
    static std::vector<LookupResult> parseGoogleBooks(const std::string &json, bool series);
    static std::vector<LookupResult> parseComicVine(const std::string &json, bool series);

private:
    void get(const Url &url, std::function<void(const std::string &data, const std::string &errorString)> done);
    Url base(const std::string &source) const;

    HttpClient *m_httpClient;
    std::string m_comicVineKey;
    std::map<std::string, Url> m_bases;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
