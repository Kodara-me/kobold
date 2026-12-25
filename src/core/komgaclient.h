// SPDX-License-Identifier: MIT

#pragma once

#include "komgabook.h"
#include "base/eventloop.h"
#include "base/httpclient.h"
#include "base/json.h"
#include "base/text.h"
#include "base/url.h"

#include <set>
#include <string>
#include <vector>
#include "komgatypes.h"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

class UrlQuery;

namespace Kobold
{

struct KomgaError {
    enum class Kind {
        None,
        // Connection failure, DNS error, timeout.
        Network,
        // HTTP 401 or 403: missing, invalid or insufficient API key.
        Unauthorized,
        // HTTP 404.
        NotFound,
        // Any other non-2xx HTTP status.
        Http,
        // 2xx response whose body could not be parsed.
        InvalidResponse,
        // Local file error while saving a download.
        File,
    };

    Kind kind = Kind::None;
    int httpStatus = 0;
    std::string message;

    bool isError() const
    {
        return kind != Kind::None;
    }
};

template<typename T>
struct KomgaResult {
    T value{};
    KomgaError error;

    bool ok() const
    {
        return !error.isError();
    }
};

struct KomgaUser {
    std::string id;
    std::string email;
    StringList roles;
};

// An API key of the current user. The key itself is only known in the answer to its
// creation (SPEC-KOBO-SYNC.md §4.2).
struct KomgaApiKey {
    std::string id;
    std::string comment;
    std::string key;
};

// Books that do not come from Komga (shelves, SPEC-SHELF.md §6), answered by KomgaClient like
// Komga ones so that selection, sync and browsing need no special case.
class BookSource
{
public:
    virtual ~BookSource() = default;
    // True for ids this source answers ("shelf:…").
    virtual bool handles(const std::string &id) const = 0;
    virtual std::optional<KomgaBook> book(const std::string &bookId) const = 0;
    virtual std::optional<KomgaSeries> series(const std::string &seriesId) const = 0;
    virtual std::vector<KomgaBook> seriesBooks(const std::string &seriesId) const = 0;
    // The book's file, empty when unknown.
    virtual std::string filePath(const std::string &bookId) const = 0;
    // JPEG bytes of a cover, empty when none.
    virtual std::string cover(const std::string &id, bool series) const = 0;
};

// Asynchronous client for the Komga REST API (SPEC.md §3, §9, §11).
//
// Every request carries the X-API-Key header. The key is never logged and never sent
// to another origin (redirects are restricted to the same origin).
// Callbacks run on the client's thread and are not called after the client is destroyed.
class KomgaClient
{
public:
    explicit KomgaClient(HttpClient *httpClient);

    Url baseUrl() const;
    // Komga server root, e.g. https://komga.example.org. A sub-path is supported.
    void setBaseUrl(const Url &baseUrl);
    void setApiKey(const std::string &apiKey);
    // Series left out of browsing answers (series lists, books of a series, collection
    // series, read list books, searches), for parental control on the command line
    // (SPEC-PARENTAL.md §4). fetchBook and fetchOneSeries for the sync are not filtered, except
    // that fetchOneSeries reports a hidden series as not found.
    void setHiddenSeries(const std::set<std::string> &seriesIds);
    // Answers the ids it handles instead of Komga.
    void setBookSource(std::shared_ptr<BookSource> source);

    // HTTP basic authentication instead of the API key, for the one request that needs it
    // (SPEC-KOBO-SYNC.md §4.2). Use a dedicated client: cookies are neither stored nor sent,
    // so no session outlives the request.
    void setBasicCredentials(const std::string &email, const std::string &password);
    // Maximum inactivity before a transfer is aborted. Default: 30 seconds.
    void setTransferTimeout(std::chrono::milliseconds timeout);
    // Items per page for paged lists. Default: 500. Every page is always read.
    void setPageSize(int pageSize);

    // GET /api/v2/users/me
    void fetchCurrentUser(std::function<void(const KomgaResult<KomgaUser> &)> callback);

    // GET /api/v1/books/{id}
    void fetchBook(const std::string &bookId, std::function<void(const KomgaResult<KomgaBook> &)> callback);

    // POST /api/v1/books/list with a full-text search, optionally within one library.
    void
    searchBooks(const std::string &text, int maxResults, std::function<void(const KomgaResult<std::vector<KomgaBook>> &)> callback, const std::string &libraryId = std::string());

    // Library browsing (SPEC-LIBRARY.md §6). An empty libraryId means every library.

    // GET /api/v1/libraries
    void fetchLibraries(std::function<void(const KomgaResult<std::vector<KomgaLibrary>> &)> callback);
    // POST /api/v1/series/list
    void fetchSeries(const std::string &libraryId, std::function<void(const KomgaResult<std::vector<KomgaSeries>> &)> callback);
    // GET /api/v1/series/{id}
    void fetchOneSeries(const std::string &seriesId, std::function<void(const KomgaResult<KomgaSeries> &)> callback);
    // POST /api/v1/series/list?size=1, reading totalElements.
    void countSeries(const std::string &libraryId, std::function<void(const KomgaResult<int> &)> callback);
    // POST /api/v1/books/list restricted to one series, by book number.
    void fetchSeriesBooks(const std::string &seriesId, std::function<void(const KomgaResult<std::vector<KomgaBook>> &)> callback);
    // GET /api/v1/collections/{id}
    void fetchOneCollection(const std::string &collectionId, std::function<void(const KomgaResult<KomgaCollection> &)> callback);
    // GET /api/v1/readlists/{id}
    void fetchOneReadList(const std::string &readListId, std::function<void(const KomgaResult<KomgaReadList> &)> callback);
    // GET /api/v1/collections
    void fetchCollections(const std::string &libraryId, std::function<void(const KomgaResult<std::vector<KomgaCollection>> &)> callback);
    // GET /api/v1/collections/{id}/series
    void fetchCollectionSeries(const std::string &collectionId, const std::string &libraryId, std::function<void(const KomgaResult<std::vector<KomgaSeries>> &)> callback);
    // GET /api/v1/readlists
    void fetchReadLists(const std::string &libraryId, std::function<void(const KomgaResult<std::vector<KomgaReadList>> &)> callback);
    // GET /api/v1/readlists/{id}/books
    void fetchReadListBooks(const std::string &readListId, const std::string &libraryId, std::function<void(const KomgaResult<std::vector<KomgaBook>> &)> callback);

    // GET /api/v1/series/{id}/thumbnail and /api/v1/books/{id}/thumbnail: image bytes.
    void fetchSeriesThumbnail(const std::string &seriesId, std::function<void(const KomgaResult<std::string> &)> callback);
    void fetchBookThumbnail(const std::string &bookId, std::function<void(const KomgaResult<std::string> &)> callback);

    // GET /api/v1/books/{id}/file, streamed to destinationPath. The file only appears once
    // the download is complete; on error nothing is left behind.
    void downloadBookFile(const std::string &bookId, const std::string &destinationPath, std::function<void(const KomgaError &)> callback);

    // GET /api/v1/genres: every genre of the libraries the user can see.
    void fetchGenres(std::function<void(const KomgaResult<StringList> &)> callback);

    // API keys and Kobo sync points (SPEC-KOBO-SYNC.md §4, §5.6).
    // POST /api/v2/users/me/api-keys
    void createApiKey(const std::string &comment, std::function<void(const KomgaResult<KomgaApiKey> &)> callback);
    // GET /api/v2/users/me/api-keys
    void fetchApiKeys(std::function<void(const KomgaResult<std::vector<KomgaApiKey>> &)> callback);
    // DELETE /api/v2/users/me/api-keys/{keyId}
    void deleteApiKey(const std::string &keyId, std::function<void(const KomgaError &)> callback);
    // DELETE /api/v1/syncpoints/me?key_id={keyId}
    void deleteSyncPoints(const std::string &keyId, std::function<void(const KomgaError &)> callback);

    // PATCH /api/v1/books/{id}/read-progress with the given fields.
    void updateReadProgress(const std::string &bookId, std::optional<int> page, std::optional<bool> completed, std::function<void(const KomgaError &)> callback);

private:
    using PagesCallback = std::function<void(const KomgaResult<std::vector<Json>> &)>;

    // GET path and returns the raw body.
    void fetchBytes(const std::string &path, std::function<void(const KomgaResult<std::string> &)> callback);
    // GET path and converts the JSON object with T::fromJson.
    template<typename T>
    void fetchObject(const std::string &path, std::function<void(const KomgaResult<T> &)> callback);

    HttpRequest makeRequest(const std::string &path, const UrlQuery &query = {}) const;
    // With a JSON body.
    HttpRequest makeRequest(const std::string &method, const std::string &path, const Json &body, const UrlQuery &query = {}) const;
    // Every request goes through here: maps the answer to an error, and logs it without its secrets.
    void send(HttpRequest request, std::function<void(const HttpResponse &, const KomgaError &)> callback);
    void sendForError(HttpRequest request, std::function<void(const KomgaError &)> callback);
    // convert fills the result from the JSON object of a successful answer.
    template<typename T>
    void sendForObject(HttpRequest request, std::function<void(const KomgaResult<T> &)> callback, std::function<void(const Json &, KomgaResult<T> &)> convert);
    // add takes each value of the JSON array of a successful answer.
    template<typename T>
    void sendForArray(HttpRequest request, const std::string &invalid, std::function<void(const KomgaResult<T> &)> callback, std::function<void(const Json &, T &)> add);
    // Reads every page of a paged list. With a body the request is a POST, otherwise a GET.
    void fetchAllPages(const std::string &path, const UrlQuery &query, const std::optional<Json> &body, PagesCallback callback);
    void fetchPage(const std::string &path,
                   const UrlQuery &query,
                   const std::optional<Json> &body,
                   int page,
                   std::shared_ptr<std::vector<Json>> items,
                   PagesCallback callback);
    std::string bookPath(const std::string &bookId, const std::string &suffix = std::string()) const;

    HttpClient *m_httpClient;
    Url m_baseUrl;
    std::string m_apiKey;
    std::string m_basicCredentials;
    std::set<std::string> m_hiddenSeries;
    std::shared_ptr<BookSource> m_bookSource;
    // True (and answers on the next event loop turn) when the book source handles id.
    template<typename T, typename Answer>
    bool fromSource(const std::string &id, std::function<void(const KomgaResult<T> &)> &callback, Answer answer);
    std::chrono::milliseconds m_transferTimeout{30000};
    int m_pageSize = 500;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
