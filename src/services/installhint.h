// SPDX-License-Identifier: MIT

#pragma once

#include <string>

// How to install a missing tool on this distribution, for the diagnostics (SPEC-INSTALL.md §4).
// Kobold never downloads a tool itself.
namespace Kobold::InstallHint
{

enum class System {
    Arch,
    Fedora,
    Other,
};
// From the text of an os-release file.
System systemFrom(const std::string &osRelease);
System currentSystem();

std::string kepubify(System system = currentSystem());
std::string kepubifyUpdate(System system = currentSystem());
std::string sevenZip(System system = currentSystem());
std::string kcc(System system = currentSystem());

} // namespace Kobold::InstallHint
