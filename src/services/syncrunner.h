// SPDX-License-Identifier: MIT

#pragma once

#include "parental.h"
#include "base/eventloop.h"
#include "base/text.h"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "runner.h"

#include "comicsetup.h"
#include "selectionresolver.h"
#include "syncexecutor.h"


namespace Kobold
{
class ApiKeyStore;
class HttpClient;
class Converter;
class KomgaClient;
class ProgressSync;
class Settings;
struct SyncAction;
class SyncExecutor;
struct SyncReport;
}

namespace Kobold
{

// `kobold sync [--dry-run] [--force-url-change] [--device <path>]` (SPEC.md §9).
// Runs the checks first, then the sync, and prints the plan or a summary.
class SyncRunner : public Runner
{
public:
    struct Options {
        bool dryRun = false;
        bool forceUrlChange = false;
        // Empty: detect the Kobo.
        std::string devicePath;
        // --kobo: name or serial of a connected Kobo.
        std::string kobo;
        // Books and series whose names the output leaves out (SPEC-PARENTAL.md §4).
        HiddenContent hidden;
        // Find the adult series to leave out from the settings (the command line, unless
        // unlocked); the application passes hidden instead.
        bool hideAdult = false;
        // Removals (SPEC-UNSYNC.md): ask through removalsToConfirm(), or use the answers
        // given in advance.
        bool askRemovals = false;
        bool removeDeselected = true;
        bool removeMissing = false;
        // Kept books to remove now ("Remove Now"), already confirmed.
        std::set<std::string> removeNow;
    };

    SyncRunner(Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient);

    // Emits finished() exactly once.
    ~SyncRunner();

    void run(const Options &options);

    // Answers to removalsToConfirm() (SyncExecutor::answerRemovals), or stop before any change.
    void answerRemovals(const std::map<std::string, bool> &remove);
    void cancelRemovals();
    // After a real sync: whether it changed the Kobo, and where the Kobo is mounted
    // (SPEC-MOUNT.md §4, eject after sync).
    bool changedKobo() const
    {
        return m_changedKobo;
    }
    // Books copied with a series, grouped by the Kobo only after a reconnection.
    int seriesPending() const
    {
        return m_seriesPending;
    }
    std::string deviceRoot() const
    {
        return m_deviceRoot;
    }

    // Names left out of the output, known once the run has started.
    HiddenContent hiddenContent() const
    {
        return m_options.hidden;
    }

    // Signals.
    // With askRemovals, before any change; the sync waits for an answer.
    Signal<const std::vector<Kobold::RemovalQuestion> &> removalsToConfirm;
    // Actions of the plan done so far, and their number.
    Signal<int, int> stepped;

private:
    void checkConverter();
    void checkComics();
    void connectToKomga();
    void resolveAndSync();
    void startSync();
    void startPrepared();
    // Sends the progress of EPUB books Komga takes over, then runs the sync.
    void sendProgressBeforeKomga();
    void runExecutor();
    // text, or "a hidden book" for a hidden book.
    std::string hiddenPath(const SyncAction &action, const std::string &text) const;
    void report(const SyncReport &report);
    void fail(int exitCode, const std::string &message);

    Settings *m_settings;
    ApiKeyStore *m_apiKeyStore;
    HttpClient *m_httpClient;
    std::shared_ptr<KomgaClient> m_client;
    std::unique_ptr<Converter> m_converter;
    ComicSetup m_comics;
    ResolvedSelection m_resolved;
    std::unique_ptr<ProgressSync> m_progress;
    std::unique_ptr<SyncExecutor> m_executor;
    Options m_options;
    std::string m_deviceRoot;
    bool m_changedKobo = false;
    int m_seriesPending = 0;
    std::string m_serial;
    std::string m_selectionPath;
    StringList m_selection;
    // Selected files on the computer (SPEC-LOCAL.md).
    StringList m_localFiles;
    Timer m_patience;
};

} // namespace Kobold
