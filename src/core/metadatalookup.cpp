// SPDX-License-Identifier: MIT

#include "metadatalookup.h"
#include "base/containers.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/text.h"
#include "base/url.h"
#include "base/xml.h"

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "base/logging.h"


namespace Kobold
{

namespace
{
constexpr std::size_t MaxResults = 10;

StringList strings(const Json &object, const char *name, std::size_t max = 8)
{
    StringList list;
    for (const std::string &value : JsonValue::texts(object, name)) {
        const std::string text = Text::trimmed(value);
        if (!text.empty() && std::none_of(list.begin(), list.end(), [&text](const std::string &other) {
                return Text::equalsIgnoringCase(other, text);
            })) {
            list.push_back(text);
        }
        if (list.size() >= max) {
            break;
        }
    }
    return list;
}

std::string first(const StringList &list)
{
    return list.empty() ? std::string() : list.front();
}

int toInt(const std::string &text)
{
    return int(std::clamp<std::int64_t>(Text::toInteger(text).value_or(0), -1, 100000));
}

// The address of a service with another path and query.
Url withQuery(Url url, const std::string &path, const UrlQuery &query)
{
    url.path = path;
    url.query = query.toString();
    return url;
}

void add(std::vector<LookupResult> &results, const std::vector<LookupResult> &more)
{
    results.insert(results.end(), more.begin(), more.end());
}

void keepFirst(std::vector<LookupResult> &results)
{
    if (results.size() > MaxResults) {
        results.erase(results.begin() + MaxResults, results.end());
    }
}

// "2004", "2004-05" or "2004-05-01".
Date partialDate(const std::string &text)
{
    StringList parts = Text::split(text.substr(0, 10), '-');
    parts.resize(3);
    const int year = toInt(parts[0]);
    return year > 0 ? Date(year, std::max(1, toInt(parts[1])), std::max(1, toInt(parts[2]))) : Date();
}

// MARC language codes of Open Library.
std::string languageCode(const std::string &code)
{
    static const std::map<std::string, std::string> codes{{"eng", "en"},
                                                {"fre", "fr"},
                                                {"fra", "fr"},
                                                {"ger", "de"},
                                                {"spa", "es"},
                                                {"ita", "it"},
                                                {"jpn", "ja"},
                                                {"por", "pt"},
                                                {"dut", "nl"}};
    return valueOf(codes, code, code);
}

std::string label(const BookMetadata &metadata)
{
    std::string text = metadata.title;
    if (!metadata.authors.empty()) {
        text += " — " + metadata.authors.front();
    }
    if (metadata.releaseDate.isValid()) {
        text += formatted(" (%1)", metadata.releaseDate.year());
    }
    return text;
}

// A book result also proposes its summary, genres and age to a series.
void fillSeries(LookupResult *result)
{
    result->series.summary = result->metadata.summary;
    result->series.genres = result->metadata.genres;
    result->series.ageRating = result->metadata.ageRating;
}
}

MetadataLookup::MetadataLookup(HttpClient *httpClient)
    : m_httpClient(httpClient)
{
}

void MetadataLookup::setComicVineKey(const std::string &key)
{
    m_comicVineKey = key;
}

void MetadataLookup::setBaseUrl(const std::string &source, const Url &url)
{
    m_bases.insert_or_assign(source, url);
}

Url MetadataLookup::base(const std::string &source) const
{
    if (contains(m_bases, source)) {
        return valueOf(m_bases, source);
    }
    if (source == "openlibrary") {
        return Url::parse("https://openlibrary.org");
    }
    if (source == "openlibrary-covers") {
        return Url::parse("https://covers.openlibrary.org");
    }
    if (source == "google") {
        return Url::parse("https://www.googleapis.com");
    }
    return Url::parse("https://comicvine.gamespot.com");
}

void MetadataLookup::get(const Url &url, std::function<void(const std::string &, const std::string &)> done)
{
    HttpRequest request;
    request.url = url;
    // ComicVine refuses requests without a user agent.
    request.headers.emplace_back("User-Agent", "Kobold");
    request.timeout = std::chrono::seconds(20);
    request.sameOriginOnly = false;
    m_httpClient->send(std::move(request), m_lifetime.guard([done = std::move(done)](const HttpResponse &response) {
        if (response.succeeded()) {
            done(response.body, std::string());
        } else {
            done({}, response.error.empty() ? formatted("HTTP %1", response.status) : response.error);
        }
    }));
}

std::vector<LookupResult> MetadataLookup::parseOpenLibrary(const std::string &json, const Url &coversBase, bool series)
{
    std::vector<LookupResult> results;
    const Json docs = JsonValue::array(parseJson(json).value.value_or(Json()), "docs");
    for (const Json &value : docs) {
        const Json doc = JsonValue::asObject(value);
        LookupResult result;
        result.source = "openlibrary";
        result.id = JsonValue::text(doc, "key");
        BookMetadata &m = result.metadata;
        m.title = JsonValue::text(doc, "title");
        m.authors = strings(doc, "author_name");
        m.publisher = first(strings(doc, "publisher", 1));
        m.language = languageCode(first(strings(doc, "language", 1)));
        m.genres = strings(doc, "subject", 5);
        const int year = int(JsonValue::integer(doc, "first_publish_year"));
        if (year > 0) {
            m.releaseDate = Date(year, 1, 1);
        }
        for (const std::string &isbn : strings(doc, "isbn", 20)) {
            if (isbn.size() == 13) {
                m.isbn = isbn;
                break;
            }
        }
        const std::int64_t cover = JsonValue::integer(doc, "cover_i");
        if (cover > 0) {
            result.coverUrl = withQuery(coversBase, formatted("/b/id/%1-L.jpg", cover), {});
        }
        result.label = label(m) + " · Open Library";
        if (series) {
            fillSeries(&result);
        }
        if (!m.title.empty()) {
            results.push_back(result);
        }
    }
    keepFirst(results);
    return results;
}

std::vector<LookupResult> MetadataLookup::parseGoogleBooks(const std::string &json, bool series)
{
    std::vector<LookupResult> results;
    const Json items = JsonValue::array(parseJson(json).value.value_or(Json()), "items");
    for (const Json &value : items) {
        const Json item = JsonValue::asObject(value);
        const Json info = JsonValue::object(item, "volumeInfo");
        LookupResult result;
        result.source = "google";
        result.id = JsonValue::text(item, "id");
        BookMetadata &m = result.metadata;
        m.title = JsonValue::text(info, "title");
        m.authors = strings(info, "authors");
        m.publisher = JsonValue::text(info, "publisher");
        m.releaseDate = partialDate(JsonValue::text(info, "publishedDate"));
        m.summary = textOfHtml(JsonValue::text(info, "description"));
        m.genres = strings(info, "categories", 5);
        m.language = JsonValue::text(info, "language");
        if (JsonValue::text(info, "maturityRating") == "MATURE") {
            m.ageRating = 18;
        }
        for (const Json &identifier : JsonValue::array(info, "industryIdentifiers")) {
            if (JsonValue::text(JsonValue::asObject(identifier), "type") == "ISBN_13") {
                m.isbn = JsonValue::text(JsonValue::asObject(identifier), "identifier");
            }
        }
        const Json images = JsonValue::object(info, "imageLinks");
        std::string cover = JsonValue::text(images, "thumbnail");
        if (cover.empty()) {
            cover = JsonValue::text(images, "smallThumbnail");
        }
        if (!cover.empty()) {
            Url url = Url::parse(cover);
            if (url.scheme == "http") {
                url.scheme = "https";
            }
            result.coverUrl = url;
        }
        result.label = label(m) + " · Google Books";
        if (series) {
            fillSeries(&result);
        }
        if (!m.title.empty()) {
            results.push_back(result);
        }
    }
    keepFirst(results);
    return results;
}

std::vector<LookupResult> MetadataLookup::parseComicVine(const std::string &json, bool series)
{
    std::vector<LookupResult> results;
    const Json items = JsonValue::array(parseJson(json).value.value_or(Json()), "results");
    for (const Json &value : items) {
        const Json item = JsonValue::asObject(value);
        LookupResult result;
        result.source = "comicvine";
        result.id = std::to_string(JsonValue::integer(item, "id"));
        BookMetadata &m = result.metadata;
        const std::string description = textOfHtml(JsonValue::text(item, "description"));
        const std::string deck = JsonValue::text(item, "deck");
        m.summary = description.empty() ? deck : description;
        if (series) {
            m.title = JsonValue::text(item, "name");
            m.publisher = JsonValue::text(JsonValue::object(item, "publisher"), "name");
            const int year = toInt(JsonValue::text(item, "start_year"));
            if (year > 0) {
                m.releaseDate = Date(year, 1, 1);
            }
            result.series.name = m.title;
            result.series.summary = m.summary;
        } else {
            const std::string volume = JsonValue::text(JsonValue::object(item, "volume"), "name");
            const std::string name = JsonValue::text(item, "name");
            m.series = volume;
            m.number = Text::toDouble(JsonValue::text(item, "issue_number"));
            m.title = !name.empty() ? name : m.number ? formatted("%1 #%2", volume, JsonValue::text(item, "issue_number")) : volume;
            m.releaseDate = partialDate(JsonValue::text(item, "cover_date"));
        }
        const std::string cover = JsonValue::text(JsonValue::object(item, "image"), "medium_url");
        if (!cover.empty()) {
            result.coverUrl = Url::parse(cover);
        }
        result.label = (m.series.empty() || series ? label(m) : formatted("%1 — %2", m.series, label(m))) + " · ComicVine";
        if (!m.title.empty()) {
            results.push_back(result);
        }
    }
    keepFirst(results);
    return results;
}

void MetadataLookup::search(const LookupQuery &query, Done done)
{
    if (query.isbn.empty() && Text::trimmed(query.title).empty()) {
        done({}, i18n("give a title or an ISBN to search"));
        return;
    }
    auto results = std::make_shared<std::vector<LookupResult>>();
    auto errors = std::make_shared<StringList>();

    // Books: Open Library, then Google Books.
    const auto books = [this, query, results, errors, done]() {
        UrlQuery olQuery;
        if (!query.isbn.empty()) {
            olQuery.add("isbn", query.isbn);
        } else {
            olQuery.add("title", query.title);
            if (!query.author.empty()) {
                olQuery.add("author", query.author);
            }
        }
        olQuery.add("fields",
                             "key,title,author_name,first_publish_year,publisher,language,subject,isbn,cover_i");
        olQuery.add("limit", std::to_string(MaxResults));
        get(withQuery(base("openlibrary"), "/search.json", olQuery), [this, query, results, errors, done](const std::string &data, const std::string &error) {
            if (!error.empty()) {
                errors->push_back("Open Library: " + error);
            } else {
                add(*results, parseOpenLibrary(data, base("openlibrary-covers"), query.series));
            }
            std::string q = !query.isbn.empty() ? "isbn:" + query.isbn : formatted("intitle:\"%1\"", query.title);
            if (query.isbn.empty() && !query.author.empty()) {
                q += formatted(" inauthor:\"%1\"", query.author);
            }
            UrlQuery googleQuery;
            googleQuery.add("q", q);
            googleQuery.add("maxResults", std::to_string(MaxResults));
            get(withQuery(base("google"), "/books/v1/volumes", googleQuery), [query, results, errors, done](const std::string &data, const std::string &error) {
                if (!error.empty()) {
                    errors->push_back("Google Books: " + error);
                } else {
                    add(*results, parseGoogleBooks(data, query.series));
                }
                done(*results, results->empty() ? (errors->empty() ? i18n("nothing found") : Text::join(*errors, "; ")) : std::string());
            });
        });
    };

    if (!query.comic || m_comicVineKey.empty()) {
        books();
        return;
    }
    UrlQuery cvQuery;
    cvQuery.add("api_key", m_comicVineKey);
    cvQuery.add("format", "json");
    cvQuery.add("resources", query.series ? "volume" : "issue");
    cvQuery.add("query", query.title);
    cvQuery.add("limit", std::to_string(MaxResults));
    get(withQuery(base("comicvine"), "/api/search/", cvQuery), [query, results, books, done](const std::string &data, const std::string &error) {
        if (error.empty()) {
            add(*results, parseComicVine(data, query.series));
        } else {
            // The key is never logged: only the error.
            Log::warning(Log::Category::Komga, "ComicVine: %1", error);
        }
        if (results->empty()) {
            books();
            return;
        }
        done(*results, std::string());
    });
}

void MetadataLookup::fetchCover(const Url &url, std::function<void(const std::string &)> done)
{
    if (!url.isValid()) {
        done({});
        return;
    }
    get(url, [done = std::move(done)](const std::string &data, const std::string &) {
        done(data);
    });
}

} // namespace Kobold
