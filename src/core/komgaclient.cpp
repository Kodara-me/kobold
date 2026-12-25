// SPDX-License-Identifier: MIT

#include "komgaclient.h"
#include "base/containers.h"
#include "base/eventloop.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/url.h"

#include <set>
#include <string>
#include <vector>
#include "base/logging.h"

#include "kobold_version.h"


#include <memory>

namespace Kobold
{

namespace
{
// Maps an answer to an error; Kind::None for a complete 2xx one.
KomgaError errorFrom(const HttpResponse &response, const std::string &outputPath)
{
    if (response.succeeded()) {
        return KomgaError{KomgaError::Kind::None, response.status, {}};
    }
    KomgaError error;
    error.httpStatus = response.status;
    if (response.fileFailed) {
        error.kind = KomgaError::Kind::File;
        error.message = i18n("cannot write %1: %2", outputPath, response.error);
    } else if (response.status == 401 || response.status == 403) {
        error.kind = KomgaError::Kind::Unauthorized;
        error.message = i18n("authentication refused by Komga (HTTP %1)", response.status);
    } else if (response.status == 404) {
        error.kind = KomgaError::Kind::NotFound;
        error.message = i18n("not found in Komga");
    } else if (response.timedOut) {
        error.kind = KomgaError::Kind::Network;
        error.message = i18n("request to Komga timed out or was cancelled");
    } else if (response.status >= 300) {
        error.kind = KomgaError::Kind::Http;
        error.message = i18n("Komga returned HTTP %1", response.status);
    } else {
        // No answer, or one that stopped before its end.
        error.kind = KomgaError::Kind::Network;
        error.message = i18n("cannot reach Komga: %1", response.error);
    }
    return error;
}

KomgaError invalidResponse(const std::string &detail)
{
    return KomgaError{KomgaError::Kind::InvalidResponse, 0, i18n("invalid response from Komga: %1", detail)};
}

void setHeader(HttpRequest &request, std::string_view name, const std::string &value)
{
    for (auto &[headerName, headerValue] : request.headers) {
        if (headerName == name) {
            headerValue = value;
        }
    }
}

// {"<field>": {"operator": "is", "value": "<value>"}}
Json isCondition(const std::string &field, const std::string &value)
{
    return Json::object({{field, Json::object({{"operator", "is"}, {"value", value}})}});
}

// Converts parsed JSON objects with T::fromJson, dropping objects without an id.
template<typename T>
KomgaResult<std::vector<T>> convertItems(const KomgaResult<std::vector<Json>> &pages)
{
    KomgaResult<std::vector<T>> result;
    result.error = pages.error;
    for (const Json &object : pages.value) {
        if (const auto item = T::fromJson(object)) {
            result.value.push_back(*item);
        }
    }
    return result;
}

std::optional<Json> parseObject(const std::string &data, KomgaError *error)
{
    JsonParsed parsed = parseJson(data);
    if (!parsed.value || !parsed.value->is_object()) {
        *error = invalidResponse(parsed.value ? i18n("expected a JSON object") : parsed.error);
        return std::nullopt;
    }
    return std::move(parsed.value);
}
}

KomgaClient::KomgaClient(HttpClient *httpClient)
    : m_httpClient(httpClient)
{
}

Url KomgaClient::baseUrl() const
{
    return m_baseUrl;
}

void KomgaClient::setBaseUrl(const Url &baseUrl)
{
    m_baseUrl = baseUrl;
}

void KomgaClient::setApiKey(const std::string &apiKey)
{
    m_apiKey = apiKey;
}

void KomgaClient::setBasicCredentials(const std::string &email, const std::string &password)
{
    m_basicCredentials = Text::base64(email + ':' + password);
}

void KomgaClient::setHiddenSeries(const std::set<std::string> &seriesIds)
{
    m_hiddenSeries = seriesIds;
}

void KomgaClient::setBookSource(std::shared_ptr<BookSource> source)
{
    m_bookSource = std::move(source);
}

template<typename T, typename Answer>
bool KomgaClient::fromSource(const std::string &id, std::function<void(const KomgaResult<T> &)> &callback, Answer answer)
{
    if (!m_bookSource || !m_bookSource->handles(id)) {
        return false;
    }
    KomgaResult<T> result;
    if (!answer(&result.value)) {
        result.error = KomgaError{KomgaError::Kind::NotFound, 404, i18n("not found in the library")};
    }
    m_lifetime.later([result, callback = std::move(callback)]() {
        callback(result);
    });
    return true;
}

void KomgaClient::setTransferTimeout(std::chrono::milliseconds timeout)
{
    m_transferTimeout = timeout;
}

void KomgaClient::setPageSize(int pageSize)
{
    m_pageSize = std::max(1, pageSize);
}

HttpRequest KomgaClient::makeRequest(const std::string &path, const UrlQuery &query) const
{
    HttpRequest request;
    request.url = m_baseUrl.withPath(path);
    request.url.query = query.toString();
    if (m_basicCredentials.empty()) {
        request.headers.emplace_back("X-API-Key", m_apiKey);
    } else {
        request.headers.emplace_back("Authorization", "Basic " + m_basicCredentials);
    }
    request.headers.emplace_back("Accept", "application/json");
    request.headers.emplace_back("User-Agent", "kobold/" KOBOLD_VERSION_STRING);
    request.timeout = m_transferTimeout;
    return request;
}

HttpRequest KomgaClient::makeRequest(const std::string &method, const std::string &path, const Json &body, const UrlQuery &query) const
{
    HttpRequest request = makeRequest(path, query);
    request.method = method;
    request.body = toCompactJson(body);
    request.headers.emplace_back("Content-Type", "application/json");
    return request;
}

void KomgaClient::send(HttpRequest request, std::function<void(const HttpResponse &, const KomgaError &)> callback)
{
    const std::string method = request.method;
    const std::string path = request.url.path;
    const std::string outputPath = request.outputPath;
    m_httpClient->send(std::move(request), m_lifetime.guard([method, path, outputPath, callback = std::move(callback)](const HttpResponse &response) {
        const KomgaError error = errorFrom(response, outputPath);
        // A missing book is an expected answer, reported by the caller.
        if (error.isError() && error.kind != KomgaError::Kind::NotFound) {
            Log::warning(Log::Category::Komga, "request failed: %1 %2: %3", method, path, error.message);
        } else {
            Log::debug(Log::Category::Komga, "request done: %1 %2: %3", method, path, error.httpStatus);
        }
        callback(response, error);
    }));
}

void KomgaClient::sendForError(HttpRequest request, std::function<void(const KomgaError &)> callback)
{
    send(std::move(request), [callback = std::move(callback)](const HttpResponse &, const KomgaError &error) {
        callback(error);
    });
}

template<typename T>
void KomgaClient::sendForObject(HttpRequest request, std::function<void(const KomgaResult<T> &)> callback, std::function<void(const Json &, KomgaResult<T> &)> convert)
{
    send(std::move(request), [callback = std::move(callback), convert = std::move(convert)](const HttpResponse &response, const KomgaError &error) {
        KomgaResult<T> result;
        result.error = error;
        if (result.ok()) {
            if (const auto object = parseObject(response.body, &result.error)) {
                convert(*object, result);
            }
        }
        callback(result);
    });
}

template<typename T>
void KomgaClient::sendForArray(HttpRequest request,
                               const std::string &invalid,
                               std::function<void(const KomgaResult<T> &)> callback,
                               std::function<void(const Json &, T &)> add)
{
    send(std::move(request), [invalid, callback = std::move(callback), add = std::move(add)](const HttpResponse &response, const KomgaError &error) {
        KomgaResult<T> result;
        result.error = error;
        if (result.ok()) {
            const Json document = parseJson(response.body).value.value_or(Json());
            if (!document.is_array()) {
                result.error = invalidResponse(invalid);
            }
            for (const Json &value : JsonValue::asArray(document)) {
                add(value, result.value);
            }
        }
        callback(result);
    });
}

std::string KomgaClient::bookPath(const std::string &bookId, const std::string &suffix) const
{
    return "/api/v1/books/" + Text::percentEncoded(bookId) + suffix;
}

void KomgaClient::fetchCurrentUser(std::function<void(const KomgaResult<KomgaUser> &)> callback)
{
    sendForObject<KomgaUser>(makeRequest("/api/v2/users/me"), std::move(callback), [](const Json &object, KomgaResult<KomgaUser> &result) {
        result.value.id = JsonValue::text(object, "id");
        result.value.email = JsonValue::text(object, "email");
        result.value.roles = JsonValue::texts(object, "roles");
    });
}

void KomgaClient::fetchBook(const std::string &bookId, std::function<void(const KomgaResult<KomgaBook> &)> callback)
{
    if (fromSource<KomgaBook>(bookId, callback, [this, &bookId](KomgaBook *value) {
            const auto book = m_bookSource->book(bookId);
            if (book) {
                *value = *book;
            }
            return book.has_value();
        })) {
        return;
    }
    sendForObject<KomgaBook>(makeRequest(bookPath(bookId)), std::move(callback), [](const Json &object, KomgaResult<KomgaBook> &result) {
        if (const auto book = KomgaBook::fromJson(object)) {
            result.value = *book;
        } else {
            result.error = invalidResponse(i18n("book without id"));
        }
    });
}

void KomgaClient::searchBooks(const std::string &text,
                              int maxResults,
                              std::function<void(const KomgaResult<std::vector<KomgaBook>> &)> callback,
                              const std::string &libraryId)
{
    UrlQuery query;
    query.add("size", std::to_string(maxResults));
    Json search = Json::object({{"fullTextSearch", text}});
    if (!libraryId.empty()) {
        search["condition"] = isCondition("libraryId", libraryId);
    }
    sendForObject<std::vector<KomgaBook>>(makeRequest("POST", "/api/v1/books/list", search, query),
                                          std::move(callback),
                                          [this](const Json &object, KomgaResult<std::vector<KomgaBook>> &result) {
                                              for (const Json &value : JsonValue::array(object, "content")) {
                                                  if (const auto book = KomgaBook::fromJson(value); book && !contains(m_hiddenSeries, book->seriesId)) {
                                                      result.value.push_back(*book);
                                                  }
                                              }
                                          });
}

void KomgaClient::fetchAllPages(const std::string &path, const UrlQuery &query, const std::optional<Json> &body, PagesCallback callback)
{
    fetchPage(path, query, body, 0, std::make_shared<std::vector<Json>>(), std::move(callback));
}

void KomgaClient::fetchPage(const std::string &path,
                            const UrlQuery &query,
                            const std::optional<Json> &body,
                            int page,
                            std::shared_ptr<std::vector<Json>> items,
                            PagesCallback callback)
{
    UrlQuery pageQuery = query;
    pageQuery.add("page", std::to_string(page));
    pageQuery.add("size", std::to_string(m_pageSize));
    HttpRequest request = body ? makeRequest("POST", path, *body, pageQuery) : makeRequest(path, pageQuery);
    send(std::move(request), [this, path, query, body, page, items, callback = std::move(callback)](const HttpResponse &response, const KomgaError &error) {
        KomgaResult<std::vector<Json>> result;
        result.error = error;
        const auto object = result.ok() ? parseObject(response.body, &result.error) : std::nullopt;
        if (!object) {
            callback(result);
            return;
        }

        const Json &content = JsonValue::array(*object, "content");
        items->insert(items->end(), content.begin(), content.end());
        // A page without "last" or without content ends the list, so a malformed answer
        // cannot loop forever.
        if (!JsonValue::boolean(*object, "last", true) && !content.empty()) {
            fetchPage(path, query, body, page + 1, items, callback);
            return;
        }
        result.value = std::move(*items);
        callback(result);
    });
}

void KomgaClient::fetchLibraries(std::function<void(const KomgaResult<std::vector<KomgaLibrary>> &)> callback)
{
    sendForArray<std::vector<KomgaLibrary>>(makeRequest("/api/v1/libraries"),
                                            i18n("expected a JSON array of libraries"),
                                            std::move(callback),
                                            [](const Json &value, std::vector<KomgaLibrary> &libraries) {
                                                if (const auto library = KomgaLibrary::fromJson(value)) {
                                                    libraries.push_back(*library);
                                                }
                                            });
}

void KomgaClient::fetchSeries(const std::string &libraryId, std::function<void(const KomgaResult<std::vector<KomgaSeries>> &)> callback)
{
    Json body = Json::object();
    if (!libraryId.empty()) {
        body["condition"] = isCondition("libraryId", libraryId);
    }
    fetchAllPages("/api/v1/series/list", UrlQuery(), body, [this, callback = std::move(callback)](const KomgaResult<std::vector<Json>> &pages) {
        KomgaResult<std::vector<KomgaSeries>> result = convertItems<KomgaSeries>(pages);
        std::erase_if(result.value, [this](const KomgaSeries &series) {
            return contains(m_hiddenSeries, series.id);
        });
        callback(result);
    });
}

template<typename T>
void KomgaClient::fetchObject(const std::string &path, std::function<void(const KomgaResult<T> &)> callback)
{
    sendForObject<T>(makeRequest(path), std::move(callback), [](const Json &object, KomgaResult<T> &result) {
        if (const auto item = T::fromJson(object)) {
            result.value = *item;
        } else {
            result.error = invalidResponse(i18n("object without id"));
        }
    });
}

void KomgaClient::fetchOneSeries(const std::string &seriesId, std::function<void(const KomgaResult<KomgaSeries> &)> callback)
{
    if (fromSource<KomgaSeries>(seriesId, callback, [this, &seriesId](KomgaSeries *value) {
            const auto series = m_bookSource->series(seriesId);
            if (series) {
                *value = *series;
            }
            return series.has_value() && !contains(m_hiddenSeries, seriesId);
        })) {
        return;
    }
    if (contains(m_hiddenSeries, seriesId)) {
        m_lifetime.later([callback = std::move(callback)]() {
            KomgaResult<KomgaSeries> result;
            result.error = KomgaError{KomgaError::Kind::NotFound, 404, i18n("not found in Komga")};
            callback(result);
        });
        return;
    }
    fetchObject<KomgaSeries>("/api/v1/series/" + Text::percentEncoded(seriesId), std::move(callback));
}

void KomgaClient::fetchOneCollection(const std::string &collectionId, std::function<void(const KomgaResult<KomgaCollection> &)> callback)
{
    fetchObject<KomgaCollection>("/api/v1/collections/" + Text::percentEncoded(collectionId), std::move(callback));
}

void KomgaClient::fetchOneReadList(const std::string &readListId, std::function<void(const KomgaResult<KomgaReadList> &)> callback)
{
    fetchObject<KomgaReadList>("/api/v1/readlists/" + Text::percentEncoded(readListId), std::move(callback));
}

void KomgaClient::countSeries(const std::string &libraryId, std::function<void(const KomgaResult<int> &)> callback)
{
    Json body = Json::object();
    if (!libraryId.empty()) {
        body["condition"] = isCondition("libraryId", libraryId);
    }
    UrlQuery query;
    query.add("size", "1");
    sendForObject<int>(makeRequest("POST", "/api/v1/series/list", body, query), std::move(callback), [](const Json &object, KomgaResult<int> &result) {
        result.value = int(JsonValue::integer(object, "totalElements"));
    });
}

void KomgaClient::fetchSeriesBooks(const std::string &seriesId, std::function<void(const KomgaResult<std::vector<KomgaBook>> &)> callback)
{
    if (fromSource<std::vector<KomgaBook>>(seriesId, callback, [this, &seriesId](std::vector<KomgaBook> *value) {
            if (!m_bookSource->series(seriesId)) {
                return false;
            }
            if (!contains(m_hiddenSeries, seriesId)) {
                *value = m_bookSource->seriesBooks(seriesId);
            }
            return true;
        })) {
        return;
    }
    UrlQuery query;
    query.add("sort", "metadata.numberSort,asc");
    const Json body = Json::object({{"condition", isCondition("seriesId", seriesId)}});
    fetchAllPages("/api/v1/books/list", query, std::optional<Json>(std::in_place, body), [this, callback = std::move(callback)](const KomgaResult<std::vector<Json>> &pages) {
        KomgaResult<std::vector<KomgaBook>> result = convertItems<KomgaBook>(pages);
        std::erase_if(result.value, [this](const KomgaBook &book) {
            return contains(m_hiddenSeries, book.seriesId);
        });
        callback(result);
    });
}

void KomgaClient::fetchCollections(const std::string &libraryId, std::function<void(const KomgaResult<std::vector<KomgaCollection>> &)> callback)
{
    UrlQuery query;
    if (!libraryId.empty()) {
        query.add("library_id", libraryId);
    }
    fetchAllPages("/api/v1/collections", query, std::nullopt, [callback = std::move(callback)](const KomgaResult<std::vector<Json>> &pages) {
        callback(convertItems<KomgaCollection>(pages));
    });
}

void KomgaClient::fetchCollectionSeries(const std::string &collectionId,
                                        const std::string &libraryId,
                                        std::function<void(const KomgaResult<std::vector<KomgaSeries>> &)> callback)
{
    UrlQuery query;
    if (!libraryId.empty()) {
        query.add("library_id", libraryId);
    }
    const std::string path = "/api/v1/collections/" + Text::percentEncoded(collectionId) + "/series";
    fetchAllPages(path, query, std::nullopt, [this, callback = std::move(callback)](const KomgaResult<std::vector<Json>> &pages) {
        KomgaResult<std::vector<KomgaSeries>> result = convertItems<KomgaSeries>(pages);
        std::erase_if(result.value, [this](const KomgaSeries &series) {
            return contains(m_hiddenSeries, series.id);
        });
        callback(result);
    });
}

void KomgaClient::fetchReadLists(const std::string &libraryId, std::function<void(const KomgaResult<std::vector<KomgaReadList>> &)> callback)
{
    UrlQuery query;
    if (!libraryId.empty()) {
        query.add("library_id", libraryId);
    }
    fetchAllPages("/api/v1/readlists", query, std::nullopt, [callback = std::move(callback)](const KomgaResult<std::vector<Json>> &pages) {
        callback(convertItems<KomgaReadList>(pages));
    });
}

void KomgaClient::fetchReadListBooks(const std::string &readListId, const std::string &libraryId, std::function<void(const KomgaResult<std::vector<KomgaBook>> &)> callback)
{
    UrlQuery query;
    if (!libraryId.empty()) {
        query.add("library_id", libraryId);
    }
    const std::string path = "/api/v1/readlists/" + Text::percentEncoded(readListId) + "/books";
    fetchAllPages(path, query, std::nullopt, [this, callback = std::move(callback)](const KomgaResult<std::vector<Json>> &pages) {
        KomgaResult<std::vector<KomgaBook>> result = convertItems<KomgaBook>(pages);
        std::erase_if(result.value, [this](const KomgaBook &book) {
            return contains(m_hiddenSeries, book.seriesId);
        });
        callback(result);
    });
}

void KomgaClient::fetchBytes(const std::string &path, std::function<void(const KomgaResult<std::string> &)> callback)
{
    HttpRequest request = makeRequest(path);
    setHeader(request, "Accept", "image/*");
    send(std::move(request), [callback = std::move(callback)](const HttpResponse &response, const KomgaError &error) {
        KomgaResult<std::string> result;
        result.error = error;
        if (result.ok()) {
            result.value = response.body;
        }
        callback(result);
    });
}

void KomgaClient::fetchSeriesThumbnail(const std::string &seriesId, std::function<void(const KomgaResult<std::string> &)> callback)
{
    if (fromSource<std::string>(seriesId, callback, [this, &seriesId](std::string *value) {
            *value = m_bookSource->cover(seriesId, true);
            return !value->empty();
        })) {
        return;
    }
    fetchBytes("/api/v1/series/" + Text::percentEncoded(seriesId) + "/thumbnail", std::move(callback));
}

void KomgaClient::fetchBookThumbnail(const std::string &bookId, std::function<void(const KomgaResult<std::string> &)> callback)
{
    if (fromSource<std::string>(bookId, callback, [this, &bookId](std::string *value) {
            *value = m_bookSource->cover(bookId, false);
            return !value->empty();
        })) {
        return;
    }
    fetchBytes(bookPath(bookId, "/thumbnail"), std::move(callback));
}

void KomgaClient::downloadBookFile(const std::string &bookId, const std::string &destinationPath, std::function<void(const KomgaError &)> callback)
{
    // A shelf book is copied from its folder (SPEC-SHELF.md §6).
    if (m_bookSource && m_bookSource->handles(bookId)) {
        const std::string source = m_bookSource->filePath(bookId);
        m_lifetime.later([source, destinationPath, callback = std::move(callback)]() {
            Files::remove(destinationPath);
            if (source.empty() || !Files::copy(source, destinationPath)) {
                callback(KomgaError{KomgaError::Kind::File, 0, i18n("cannot read %1", source)});
                return;
            }
            callback(KomgaError{});
        });
        return;
    }
    // Under another name until it is complete.
    const std::string partialPath = destinationPath + ".download";
    Files::remove(partialPath);
    HttpRequest request = makeRequest(bookPath(bookId, "/file"));
    setHeader(request, "Accept", "*/*");
    request.outputPath = partialPath;
    send(std::move(request), [partialPath, destinationPath, callback = std::move(callback)](const HttpResponse &, const KomgaError &received) {
        KomgaError error = received;
        if (!error.isError()) {
            if (!Files::flush(partialPath) || !Files::remove(destinationPath) || !Files::rename(partialPath, destinationPath)) {
                error = KomgaError{KomgaError::Kind::File, 0, i18n("cannot write %1: %2", destinationPath, Files::lastError())};
            }
        }
        if (error.isError()) {
            Files::remove(partialPath);
        }
        callback(error);
    });
}

namespace
{
std::optional<KomgaApiKey> apiKeyFromJson(const Json &object)
{
    KomgaApiKey key;
    key.id = JsonValue::text(object, "id");
    key.comment = JsonValue::text(object, "comment");
    key.key = JsonValue::text(object, "key");
    if (key.id.empty()) {
        return std::nullopt;
    }
    return key;
}
}

void KomgaClient::fetchGenres(std::function<void(const KomgaResult<StringList> &)> callback)
{
    sendForArray<StringList>(makeRequest("/api/v1/genres"), i18n("expected a JSON array of genres"), std::move(callback), [](const Json &value, StringList &genres) {
        genres.push_back(JsonValue::asText(value));
    });
}

void KomgaClient::createApiKey(const std::string &comment, std::function<void(const KomgaResult<KomgaApiKey> &)> callback)
{
    const Json body = Json::object({{"comment", comment}});
    sendForObject<KomgaApiKey>(makeRequest("POST", "/api/v2/users/me/api-keys", body), std::move(callback), [](const Json &object, KomgaResult<KomgaApiKey> &result) {
        const auto key = apiKeyFromJson(object);
        if (key && !key->key.empty()) {
            result.value = *key;
        } else {
            result.error = invalidResponse(i18n("API key without id or value"));
        }
    });
}

void KomgaClient::fetchApiKeys(std::function<void(const KomgaResult<std::vector<KomgaApiKey>> &)> callback)
{
    sendForArray<std::vector<KomgaApiKey>>(makeRequest("/api/v2/users/me/api-keys"),
                                           i18n("expected a JSON array of API keys"),
                                           std::move(callback),
                                           [](const Json &value, std::vector<KomgaApiKey> &keys) {
                                               if (const auto key = apiKeyFromJson(value)) {
                                                   keys.push_back(*key);
                                               }
                                           });
}

void KomgaClient::deleteApiKey(const std::string &keyId, std::function<void(const KomgaError &)> callback)
{
    HttpRequest request = makeRequest("/api/v2/users/me/api-keys/" + Text::percentEncoded(keyId));
    request.method = "DELETE";
    sendForError(std::move(request), std::move(callback));
}

void KomgaClient::deleteSyncPoints(const std::string &keyId, std::function<void(const KomgaError &)> callback)
{
    UrlQuery query;
    query.add("key_id", keyId);
    HttpRequest request = makeRequest("/api/v1/syncpoints/me", query);
    request.method = "DELETE";
    sendForError(std::move(request), std::move(callback));
}

void KomgaClient::updateReadProgress(const std::string &bookId,
                                     std::optional<int> page,
                                     std::optional<bool> completed,
                                     std::function<void(const KomgaError &)> callback)
{
    // Shelf books have no server to send progress to (SPEC-SHELF.md §6).
    if (m_bookSource && m_bookSource->handles(bookId)) {
        m_lifetime.later([callback = std::move(callback)]() {
            callback(KomgaError{});
        });
        return;
    }
    Json body = Json::object();
    if (page) {
        body["page"] = *page;
    }
    if (completed) {
        body["completed"] = *completed;
    }

    sendForError(makeRequest("PATCH", bookPath(bookId, "/read-progress"), body), std::move(callback));
}

} // namespace Kobold
