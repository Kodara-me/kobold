// SPDX-License-Identifier: MIT

#pragma once

#include "komgaclient.h"
#include "base/eventloop.h"
#include "base/text.h"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>


namespace Kobold
{
class ApiKeyStore;
class HttpClient;
class Settings;
}

namespace Kobold::Cli
{

// `kobold library libraries|series|collections|collection|readlists|readlist`
// (SPEC-LIBRARY.md). Read-only.
class LibraryCommand
{
public:
    LibraryCommand(Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient);

    // arguments: the words after "library"; library: value of --library, or empty.
    // Emits finished() exactly once.
    // kobo, devicePath: whose selection gives the markers (SPEC-DEVICES.md §3).
    void run(const StringList &arguments, const std::string &library, const std::string &kobo = std::string(), const std::string &devicePath = std::string());
    // The parental PIN was given: show adult series (SPEC-PARENTAL.md §4).
    void setUnlocked(bool unlocked);

    // Signals.
    Signal<int> finished;

private:
    void start();
    void fetchLibrariesAndDispatch();
    void dispatch();
    void listLibraries();
    void listSeries();
    void showSeries(const std::string &argument);
    void listCollections();
    void showCollection(const std::string &argument);
    void showCollectionSeries(const std::vector<KomgaSeries> &series, std::size_t index, int books, int selected);
    void listReadLists();
    void showReadList(const std::string &argument);

    void printBooks(const std::vector<KomgaBook> &books, const std::string &indent = std::string());
    void printBookCount(int books, int selected);
    // "Title" or "Title [Library]" when the server has several libraries.
    std::string seriesName(const KomgaSeries &series) const;
    std::string libraryName(const std::string &libraryId) const;
    bool showLibraries() const;

    // Reports a Komga error (exit code 4) and returns true when result failed.
    template<typename T>
    bool failed(const KomgaResult<T> &result);
    void fail(int exitCode, const std::string &message);

    Settings *m_settings;
    ApiKeyStore *m_apiKeyStore;
    HttpClient *m_httpClient;
    std::shared_ptr<KomgaClient> m_client;
    StringList m_arguments;
    std::string m_libraryArgument;
    std::string m_libraryId;
    std::vector<KomgaLibrary> m_libraries;
    std::set<std::string> m_selection;
    bool m_unlocked = false;
    // Adult series hidden while locked.
    std::vector<KomgaSeries> m_hiddenSeries;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold::Cli
