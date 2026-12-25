// SPDX-License-Identifier: MIT

#pragma once

#include "base/json.h"
#include "base/text.h"

#include <string>
#include <optional>

namespace Kobold
{

// Subsets of Komga's LibraryDto, SeriesDto, CollectionDto and ReadListDto (SPEC-LIBRARY.md §2).
// Each fromJson returns std::nullopt when the object has no "id".

struct KomgaLibrary {
    std::string id;
    std::string name;

    static std::optional<KomgaLibrary> fromJson(const Json &object);
};

struct KomgaSeries {
    std::string id;
    std::string libraryId;
    std::string title;
    int booksCount = 0;
    // metadata.readingDirection: LEFT_TO_RIGHT, RIGHT_TO_LEFT, VERTICAL, WEBTOON or empty.
    std::string readingDirection;
    // metadata.ageRating, -1 when not set; metadata.genres (SPEC-PARENTAL.md §2).
    int ageRating = -1;
    StringList genres;

    bool isRightToLeft() const
    {
        return readingDirection == "RIGHT_TO_LEFT";
    }

    static std::optional<KomgaSeries> fromJson(const Json &object);
};

struct KomgaCollection {
    std::string id;
    std::string name;
    bool ordered = false;
    StringList seriesIds;

    static std::optional<KomgaCollection> fromJson(const Json &object);
};

struct KomgaReadList {
    std::string id;
    std::string name;
    bool ordered = false;
    StringList bookIds;

    static std::optional<KomgaReadList> fromJson(const Json &object);
};

} // namespace Kobold
