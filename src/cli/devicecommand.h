// SPDX-License-Identifier: MIT

#pragma once

#include "base/text.h"

#include <string>

namespace Kobold
{
class Settings;
}

namespace Kobold::Cli
{

// `kobold device [list | rename <name>]` (SPEC.md §12, SPEC-DEVICES.md §2.1). Synchronous;
// returns the exit code.
// Also `device mount` and `device eject [--all]` (SPEC-MOUNT.md §5).
int runDeviceCommand(Settings *settings, const StringList &arguments, const std::string &kobo, const std::string &devicePath, bool all = false);

// Ejects the Kobo mounted there (SPEC-MOUNT.md §4); returns the exit code.
int ejectKobo(Settings *settings, const std::string &mountPoint);

} // namespace Kobold::Cli
