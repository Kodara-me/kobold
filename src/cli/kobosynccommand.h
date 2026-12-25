// SPDX-License-Identifier: MIT

#pragma once

#include "base/text.h"

#include <string>


namespace Kobold
{
class ApiKeyStore;
class HttpClient;
class Settings;
}

namespace Kobold::Cli
{

struct KoboSyncCommandOptions {
    bool dryRun = false;
    bool keyFromStdin = false;
    bool create = false;
    bool deleteOld = false;
    bool deleteKey = false;
    bool yes = false;
    std::string kobo;
    std::string devicePath;
};

// `kobold kobo-sync status|install|uninstall|reinstall|set-key|reset`
// (SPEC-KOBO-SYNC.md §7). Returns the exit code.
int runKoboSyncCommand(Settings *settings,
                       ApiKeyStore *apiKeyStore,
                       HttpClient *httpClient,
                       const StringList &arguments,
                       const KoboSyncCommandOptions &options);

} // namespace Kobold::Cli
