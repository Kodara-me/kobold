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

struct KoboBooksCommandOptions {
    std::string kobo;
    std::string devicePath;
    bool yes = false;
    bool unlocked = false;
    bool hiddenOnly = false;
    bool visibleOnly = false;
    std::string origin;
    std::string search;
};

// True for the device subcommands this handles: books, hide, show, mark-read, mark-unread,
// history, undo, backups, restore (SPEC-KOBO-BOOKS.md §7).
bool isKoboBooksCommand(const std::string &action);

// Runs one of them synchronously; returns the exit code.
int runKoboBooksCommand(Settings *settings,
                        ApiKeyStore *apiKeyStore,
                        HttpClient *httpClient,
                        const StringList &arguments,
                        const KoboBooksCommandOptions &options);

} // namespace Kobold::Cli
