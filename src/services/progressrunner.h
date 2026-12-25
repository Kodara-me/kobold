// SPDX-License-Identifier: MIT

#pragma once

#include "parental.h"
#include "base/eventloop.h"
#include "base/text.h"

#include <memory>
#include <string>
#include "runner.h"


namespace Kobold
{
class ApiKeyStore;
class HttpClient;
class KomgaClient;
class ProgressSync;
class Settings;
struct ProgressReport;
}

namespace Kobold
{

// `kobold pull-progress [--dry-run] [--device <path>]` (SPEC.md §11).
class ProgressRunner : public Runner
{
public:
    struct Options {
        bool dryRun = false;
        // Empty: detect the Kobo.
        std::string devicePath;
        // --kobo: name or serial of a connected Kobo.
        std::string kobo;
        // Books and series whose names the output leaves out (SPEC-PARENTAL.md §4).
        HiddenContent hidden;
        // Find the adult series to leave out from the settings (the command line, unless
        // unlocked); the application passes hidden instead.
        bool hideAdult = false;
    };

    ProgressRunner(Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient);

    // Emits finished() exactly once.
    ~ProgressRunner();

    void run(const Options &options);

private:
    void report(const ProgressReport &report);
    void fail(int exitCode, const std::string &message);

    Settings *m_settings;
    ApiKeyStore *m_apiKeyStore;
    HttpClient *m_httpClient;
    Options m_options;
    std::string m_kobo;
    std::shared_ptr<KomgaClient> m_client;
    std::unique_ptr<ProgressSync> m_sync;
};

} // namespace Kobold
