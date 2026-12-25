// SPDX-License-Identifier: MIT

#pragma once

#include "base/text.h"


namespace Kobold
{
class ApiKeyStore;
class HttpClient;
class Settings;
}

namespace Kobold::Cli
{

struct ShelfCommandOptions {
    // The parental PIN was given: adult series are shown.
    bool unlocked = false;
    // shelf edit: "<field>=<value>" to set, fields to clear.
    StringList sets;
    StringList unsets;
    // shelf lookup: the result to apply (1 is the first) and the fields ("all" for every one).
    int pick = 0;
    StringList fields;
    bool yes = false;
    HttpClient *httpClient = nullptr;
};

// `kobold shelf add|remove|rename|scan|list|series|books|show|edit|lookup|export|import|
// set-comicvine-key` (SPEC-SHELF.md §7). Returns the exit code.
int runShelfCommand(Settings *settings, const StringList &arguments, const ShelfCommandOptions &options);

} // namespace Kobold::Cli
