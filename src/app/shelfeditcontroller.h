// SPDX-License-Identifier: MIT

#pragma once

#include "metadatalookup.h"
#include "base/eventloop.h"

#include <string>
#include <vector>
#include "shelfdatabase.h"
#include "shelflibrary.h"
#include "rowlist.h"

#include <functional>

namespace Kobold
{

class ApiKeyStore;
class HttpClient;

// The metadata editors of shelf books and series (SPEC-SHELF.md §4.3, §4.4): one book, several
// books (shared fields), or a series, with the source of each value, the cover choice and the
// online lookup.
class ShelfEditController
{
public:
    struct Context {
        std::function<ShelfDatabase *()> database;
        std::function<ShelfLibrary *()> library;
        HttpClient *httpClient = nullptr;
        // The keychain entry of the ComicVine key; a real one when null.
        ApiKeyStore *comicVineKeys = nullptr;
        // Called after every change: the application reloads what it shows.
        std::function<void(const StringList &bookIds, const StringList &seriesIds)> changed;
        // Tests: the address of every lookup source.
        Url lookupBaseUrl;
    };

    explicit ShelfEditController(const Context &context);

    // Tests: an in-memory key store, and a local server for every lookup source.
    void setComicVineKeyStore(ApiKeyStore *store)
    {
        m_context.comicVineKeys = store;
    }
    void setLookupBaseUrl(const Url &url);

    std::string kind() const
    {
        return m_kind;
    }
    std::string title() const;
    StringList ids() const
    {
        return m_ids;
    }
    const RowList &fields() const
    {
        return m_fields;
    }
    int pageCount() const
    {
        return m_pageCount;
    }
    std::string coverChoice() const;
    int coverPage() const;
    std::string coverUrl() const;
    bool busy() const
    {
        return m_busy;
    }
    std::string errorString() const
    {
        return m_errorString;
    }
    std::string message() const
    {
        return m_message;
    }
    std::string lookupText() const;
    const RowList &results() const
    {
        return m_results;
    }
    const RowList &comparison() const
    {
        return m_comparison;
    }
    bool hasComicVineKey() const
    {
        return !m_comicVineKey.empty();
    }

    // Opens one book, several books of a shelf, or a series; returns an error message.
    std::string openBooks(const StringList &bookIds);
    std::string openSeries(const std::string &seriesId);
    // Sets manual values from text (field → text); returns an error message.
    std::string save(const std::map<std::string, std::string> &values);
    // Clears the manual value: the next source shows again.
    std::string clear(const std::string &field);
    // Cover from a page (0 is the first), an image file, or back to the file's.
    std::string setCoverPage(int page);
    std::string setCoverImage(const std::string &file);
    std::string resetCover();

    // Online lookup (§4.3): results, then the comparison of one, then the chosen fields.
    void search(const std::string &text);
    void choose(int index);
    void setCompared(const std::string &field, bool checked);
    // copyToVolumes: a series' genres and age also go to its books.
    void applyLookup(bool copyToVolumes);

    // Settings → Shelves (§5, §4.3).
    std::string exportEdits(const std::string &file);
    std::string importEdits(const std::string &file);
    void setComicVineKey(const std::string &key);
    void loadComicVineKey();

    // Signals.
    Signal<> targetChanged;
    Signal<> busyChanged;
    Signal<> resultChanged;
    Signal<> comicVineKeyChanged;
    // After applyLookup() or a failed search.
    Signal<bool> lookupFinished;

private:
    struct Target {
        std::vector<ShelfBook> books;
        std::optional<ShelfSeries> series;
    };
    Target target() const;
    void rebuild();
    void notify();
    void setBusy(bool busy);
    void setResult(const std::string &error, const std::string &message = std::string());
    ApiKeyStore *keyStore();
    std::string saveCover(const BookMetadata &values, const SeriesMetadata &seriesValues, bool clearing);

    Context m_context;
    std::string m_kind;
    StringList m_ids;
    int m_pageCount = 0;
    bool m_busy = false;
    std::string m_errorString;
    std::string m_message;
    std::string m_comicVineKey;
    std::unique_ptr<ApiKeyStore> m_ownKeyStore;
    std::unique_ptr<MetadataLookup> m_lookup;
    std::vector<LookupResult> m_found;
    int m_chosen = -1;
    RowList m_fields;
    RowList m_results;
    RowList m_comparison;
    int m_coverStamp = 0;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
