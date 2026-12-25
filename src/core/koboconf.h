// SPDX-License-Identifier: MIT

#pragma once

#include "base/text.h"

#include <string>
#include <optional>

namespace Kobold
{

// The api_endpoint line of <mount>/.kobo/Kobo/Kobo eReader.conf (SPEC-KOBO-SYNC.md §5.2).
//
// The file is edited line by line: only that line changes, every other byte, the line
// endings and the order are kept. A usual settings library would rewrite the whole file.
namespace KoboConf
{

inline constexpr auto KoboStoreEndpoint = "https://storeapi.kobo.com";

std::string filePath(const std::string &deviceRoot);
// <mount>/.kobold/Kobo eReader.conf.orig, the copy kept before the first change.
std::string originalCopyPath(const std::string &deviceRoot);

// Value of api_endpoint in [OneStoreServices]; std::nullopt when the line is absent.
std::optional<std::string> apiEndpoint(const std::string &content);

// content with api_endpoint set to value. A missing section is appended at the end; a
// missing line is added at the end of the section.
std::string withApiEndpoint(const std::string &content, const std::string &value);

// SideloadedMode in [ApplicationPreferences]: true makes the Kobo read sideloaded books without
// a Kobo account, replaces its Home with My Books and its Discover tab with Activity, and stops
// its sync. false when the line is absent.
bool sideloadedMode(const std::string &content);
// content with SideloadedMode set to true or false; every other byte is kept.
std::string withSideloadedMode(const std::string &content, bool enabled);

struct ReadResult {
    bool ok = false;
    std::string errorString;
    std::string content;
};

// The file must exist: the Kobo creates it on its first start.
ReadResult read(const std::string &deviceRoot);

// Writes content atomically. The first time, the current file is copied to
// originalCopyPath() first; that copy is never overwritten afterwards.
bool write(const std::string &deviceRoot, const std::string &content, std::string *errorString);

} // namespace KoboConf

} // namespace Kobold
