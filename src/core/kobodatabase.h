// SPDX-License-Identifier: MIT

#pragma once

#include "base/datetime.h"
#include "base/text.h"

#include <string>
#include <vector>

namespace Kobold
{

// Reading state of a sideloaded book, from the content table of KoboReader.sqlite.
struct KoboReadingState {
    std::string contentId;
    // Relative to the device root, '/' separated.
    std::string path;
    // 0 unread, 1 reading, 2 finished.
    int readStatus = 0;
    int percentRead = 0;
    DateTime lastRead;
};

// Read-only access to .kobo/KoboReader.sqlite (SPEC.md §11).
namespace KoboDatabase
{

inline constexpr std::string_view SideloadedPrefix = "file:///mnt/onboard/";

struct Result {
    bool ok = false;
    std::string errorString;
    std::vector<KoboReadingState> books;
};

// Copies the database (and its WAL files) into workDirectory, opens the copy read-only and
// returns the sideloaded books (ContentType 6, ContentID starting with file:///mnt/onboard/).
// The database on the device is never opened.
Result readSideloadedBooks(const std::string &deviceRoot, const std::string &workDirectory);

// Kobo dates are ISO 8601, with or without a "Z"; both are UTC.
DateTime parseDate(const std::string &value);

} // namespace KoboDatabase

} // namespace Kobold
