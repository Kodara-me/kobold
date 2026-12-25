// SPDX-License-Identifier: MIT

#pragma once

#include "deviceidentity.h"
#include "base/eventloop.h"

#include <string>

#include <functional>
#include <memory>


namespace Kobold
{
class ComicConverter;
class Settings;
}

namespace Kobold
{

// Whether comics can be converted for a device, and how (SPEC-COMICS.md §4, §6).
struct ComicSetup {
    DeviceIdentity identity;
    ComicProfileChoice choice;
    // Set when kcc-c2e was found and works; child of the parent given to prepareComics.
    // Null when comics cannot be converted.
    std::shared_ptr<ComicConverter> converter;
    std::string kccVersion;
    // Profile to convert with; empty when comics are skipped.
    std::string profile;
    // Why comics are skipped, when profile is empty.
    std::string unavailableReason;
};

// Reads the device identity, resolves the profile and probes kcc-c2e; done is called once, unless
// owner is destroyed before.
void prepareComics(const Lifetime &owner, Settings *settings, const std::string &deviceRoot, std::function<void(const ComicSetup &)> done);

// "Clara 2E (386)", "unknown model (999)" or "unknown model".
std::string modelDescription(const DeviceIdentity &identity);

} // namespace Kobold
