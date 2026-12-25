// SPDX-License-Identifier: MIT

#pragma once

#include "shelfdatabase.h"
#include "base/image.h"
#include "base/text.h"

#include <string>


namespace Kobold
{

// Covers of shelf books, cached in ~/.cache/kobold/shelves (SPEC-SHELF.md §5). Covers the user
// chose are kept in ~/.local/share/kobold/shelves/covers.
namespace ShelfCovers
{

inline constexpr int MaxHeight = 600;

std::string cacheFolder();
std::string cachePath(std::int64_t bookId);
// Folder of the chosen cover images.
std::string imagesFolder();

// The cover of a book: the chosen image or page when there is one, otherwise the file's,
// cached when missing or older than the file; null when there is none. Reads the file: call
// it off the user interface thread.
Image cover(const ShelfBook &book, const Shelf &shelf);
// The chosen cover of a series; null when the series shows its first book's.
Image seriesCover(const SeriesMetadata &series);
void forget(std::int64_t bookId);

// Keeps a copy of an image (scaled to MaxHeight, JPEG) among the chosen covers and returns its
// path; empty with errorString when the data is not an image.
std::string storeImage(const std::string &data, std::string *errorString);
std::string storeImageFile(const std::string &path, std::string *errorString);

} // namespace ShelfCovers

} // namespace Kobold
