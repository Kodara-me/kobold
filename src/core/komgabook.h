// SPDX-License-Identifier: MIT

#pragma once

#include "base/datetime.h"
#include "base/json.h"
#include "base/text.h"

#include <string>
#include <vector>
#include <optional>

namespace Kobold
{

struct KomgaAuthor {
    std::string name;
    std::string role;
};

struct KomgaReadProgress {
    int page = 0;
    bool completed = false;
    DateTime readDate;
    DateTime lastModified;
};

// Subset of Komga's BookDto used by Kobold.
struct KomgaBook {
    std::string id;
    std::string name;
    // Path of the file on the Komga server.
    std::string url;
    std::string seriesId;
    std::string seriesTitle;
    std::string libraryId;
    // Sort key of the book within its series (metadata.numberSort).
    double numberSort = 0;
    std::string title;
    std::vector<KomgaAuthor> authors;
    std::string mediaType;
    std::string mediaStatus;
    int pagesCount = 0;
    bool epubIsKepub = false;
    std::string fileHash;
    DateTime fileLastModified;
    std::int64_t sizeBytes = 0;
    std::optional<KomgaReadProgress> readProgress;

    // Returns std::nullopt when the object has no "id".
    static std::optional<KomgaBook> fromJson(const Json &object);
};

inline constexpr std::string_view MediaTypeEpub = "application/epub+zip";
inline constexpr std::string_view MediaTypePdf = "application/pdf";
inline constexpr std::string_view MediaStatusReady = "READY";

// CBZ and CBR archives, converted with KCC (SPEC-COMICS.md §2).
bool isComicMediaType(const std::string &mediaType);
// EPUB, PDF and comics.
bool isSupportedMediaType(const std::string &mediaType);

} // namespace Kobold
