// SPDX-License-Identifier: MIT

#pragma once

#include "base/datetime.h"
#include "base/json.h"
#include "base/image.h"
#include "base/text.h"

#include <string>

#include <optional>

namespace Kobold
{

// Metadata of a book on a shelf (SPEC-SHELF.md §4). Empty fields are unknown.
struct BookMetadata {
    std::string title;
    // Sorts the book in its series or shelf; the title when empty.
    std::string sortTitle;
    StringList authors;
    std::string series;
    std::optional<double> number;
    std::string summary;
    std::string publisher;
    std::string language;
    StringList genres;
    StringList tags;
    // -1 when unknown.
    int ageRating = -1;
    Date releaseDate;
    std::string isbn;
    // "rtl" for comics read right to left, empty otherwise.
    std::string readingDirection;
    // Cover chosen instead of the file's (SPEC-SHELF.md §4.4): an image kept by Kobold, or a
    // page of a comic or PDF (0 is the first). Never read from a file.
    std::string coverImage;
    int coverPage = -1;

    bool operator==(const BookMetadata &other) const = default;
};

// Fields of a series that are not those of its books (SPEC-SHELF.md §4.4). Empty fields are
// unknown: the series then shows what its books say.
struct SeriesMetadata {
    std::string name;
    std::string sortName;
    std::string summary;
    StringList genres;
    int ageRating = -1;
    std::string readingDirection;
    std::string coverImage;

    bool isEmpty() const
    {
        return *this == SeriesMetadata();
    }
    bool operator==(const SeriesMetadata &other) const = default;
};

// Reading metadata and covers from shelf files (SPEC-SHELF.md §4.1, §4.2).
namespace ShelfMetadata
{

// Field by field: the value of primary when known, otherwise the one of fallback.
BookMetadata merge(const BookMetadata &primary, const BookMetadata &fallback);
SeriesMetadata merge(const SeriesMetadata &primary, const SeriesMetadata &fallback);

// Field names, as in JSON, the command line and the editors.
StringList bookFields();
StringList seriesFields();
// Whether a field is set in metadata.
bool hasField(const BookMetadata &metadata, const std::string &field);
bool hasField(const SeriesMetadata &metadata, const std::string &field);
// Copies one field from source (unset when source does not have it).
void copyField(BookMetadata *target, const BookMetadata &source, const std::string &field);
void copyField(SeriesMetadata *target, const SeriesMetadata &source, const std::string &field);
// A field as text, for display ("" when unset); lists are joined with ", ".
std::string fieldText(const BookMetadata &metadata, const std::string &field);
std::string fieldText(const SeriesMetadata &metadata, const std::string &field);
// Sets a field from text (lists split on commas); false when the text is not valid for it
// (a number, an age, a date, a direction).
bool setFieldText(BookMetadata *metadata, const std::string &field, const std::string &text);
bool setFieldText(SeriesMetadata *metadata, const std::string &field, const std::string &text);

Json toJson(const BookMetadata &metadata);
BookMetadata bookFromJson(const Json &object);
Json toJson(const SeriesMetadata &metadata);
SeriesMetadata seriesFromJson(const Json &object);

// Pure parsers, for EPUB package documents and ComicInfo.xml.
BookMetadata parseOpf(const std::string &opf);
BookMetadata parseComicInfo(const std::string &xml);
// Age from a ComicInfo AgeRating ("Adults Only 18+", "Teen", "M"…); -1 when unknown.
int ageFromRating(const std::string &rating);

// Series, volume and title guessed from the path relative to the shelf, e.g.
// "Naruto/Naruto - Tome 03.cbz" (SPEC-SHELF.md §4.2).
BookMetadata fromNames(const std::string &relativePath);
// The volume number in a file name, if any.
std::optional<double> volumeInName(const std::string &baseName);

// Embedded metadata of a file, by its extension (EPUB, CBZ, CBR, PDF).
BookMetadata readEmbedded(const std::string &path);
// The cover: EPUB cover image, first comic page, first PDF page. Null when none.
Image readCover(const std::string &path);
// A page of a comic (images in name order) or PDF, 0 being the first; null otherwise.
Image readPage(const std::string &path, int index);
// Pages readPage() can return: images of a comic, pages of a PDF; 0 for EPUB.
int pageCount(const std::string &path);

} // namespace ShelfMetadata

} // namespace Kobold
