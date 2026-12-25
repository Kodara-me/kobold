// SPDX-License-Identifier: MIT

#pragma once

#include "base/text.h"

#include <string>
#include <optional>

namespace Kobold
{

// Writes title, authors and series into the package document of an EPUB or KEPUB copy, so
// that the Kobo shows what Kobold shows (SPEC-SHELF.md §6). The series uses calibre:series and
// calibre:series_index, which the Kobo reads. Never used on the original files.
struct EpubMetadata {
    std::string title;
    StringList authors;
    std::string series;
    std::optional<double> number;
};

namespace EpubMetadataWriter
{

// Rewrites the OPF text: replaces the first dc:title, every dc:creator and the calibre series
// metadata, keeping everything else.
std::string rewriteOpf(const std::string &opf, const EpubMetadata &metadata);

// Rewrites the EPUB file in place (through a temporary file). Returns false with errorString.
bool write(const std::string &epubPath, const EpubMetadata &metadata, std::string *errorString);

} // namespace EpubMetadataWriter

} // namespace Kobold
