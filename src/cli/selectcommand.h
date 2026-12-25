// SPDX-License-Identifier: MIT

#pragma once

#include "komgaclient.h"
#include "base/eventloop.h"
#include "base/text.h"

#include <map>
#include <set>
#include <string>
#include "selectionresolver.h"

#include <memory>


namespace Kobold
{
class ApiKeyStore;
class HttpClient;
class SelectionStore;
class Settings;
}

namespace Kobold::Cli
{

// `kobold select add|remove|list|search` (SPEC.md §4, SPEC-SELECTION.md §3).
class SelectCommand
{
public:
    struct Options {
        // --library: narrows name resolution and search.
        std::string library;
        // --series, --collection, --readlist: the group to follow or stop following.
        std::string series;
        std::string collection;
        std::string readList;
        // --volumes, with --series only.
        bool hasVolumes = false;
        std::string volumes;
        // --kobo and --device: whose selection (SPEC-DEVICES.md §3).
        std::string kobo;
        std::string devicePath;
        // --unlock with the right PIN: show adult content (SPEC-PARENTAL.md §4).
        bool unlocked = false;
    };

    SelectCommand(Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient);
    ~SelectCommand();

    // arguments: the words after "select". Emits finished() exactly once.
    void run(const StringList &arguments, const Options &options);

    // Signals.
    Signal<int> finished;

private:
    enum class GroupKind {
        Series,
        Collection,
        ReadList,
    };

    void add(const StringList &bookIds);
    void remove(const StringList &bookIds);
    void addGroup(GroupKind kind, const std::string &argument, const std::string &volumes);
    void removeGroup(GroupKind kind, const std::string &argument);
    // Resolves argument (id or name) to a group id of that kind.
    void findGroup(GroupKind kind, const std::string &argument, std::function<void(const std::string &id)> found);
    void addFiles(const StringList &paths);
    void removeFiles(const StringList &paths);
    void printLocalFiles();
    void list();
    void search(const std::string &text);

    // Resolves --library (empty when not given), then calls done with the library id.
    void withLibrary(std::function<void(const std::string &libraryId)> done);
    // Resolves the effective selection; on failure reports it and finishes.
    void withResolvedSelection(std::function<void(const ResolvedSelection &)> done);
    // Fetches every id, then calls done with the books found and the errors by id.
    void fetchBooks(const StringList &bookIds, std::function<void(const std::map<std::string, KomgaBook> &, const std::map<std::string, KomgaError> &)> done);
    void withKomga(std::function<void()> onReady);
    void printBook(const KomgaBook &book, bool selected);
    void fail(int exitCode, const std::string &message);

    Settings *m_settings;
    ApiKeyStore *m_apiKeyStore;
    HttpClient *m_httpClient;
    std::shared_ptr<KomgaClient> m_client;
    std::unique_ptr<SelectionStore> m_selection;
    Options m_options;
    // Adult series hidden while locked.
    std::set<std::string> m_hiddenSeries;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold::Cli
