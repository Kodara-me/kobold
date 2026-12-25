// SPDX-License-Identifier: MIT

#pragma once

#include "komgabook.h"
#include <string>

namespace Kobold::Testing
{

inline KomgaBook makeBook(const std::string &id, const std::string &author, const std::string &title, const std::string &mediaType = "application/epub+zip")
{
    KomgaBook book;
    book.id = id;
    book.name = title;
    book.seriesTitle = "Series";
    book.title = title;
    if (!author.empty()) {
        book.authors.push_back({author, "writer"});
    }
    book.mediaType = mediaType;
    book.mediaStatus = "READY";
    book.pagesCount = 100;
    book.fileHash = "hash-" + id;
    book.fileLastModified = DateTime::fromIso("2026-09-01T10:00:00Z");
    book.sizeBytes = 1000;
    return book;
}

} // namespace Kobold::Testing
