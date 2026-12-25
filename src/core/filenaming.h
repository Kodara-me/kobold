// SPDX-License-Identifier: MIT

#pragma once

#include "base/text.h"

#include <string>

namespace Kobold
{

struct KomgaBook;

// File naming on the device (SPEC.md §7).
namespace FileNaming
{

inline constexpr std::size_t MaxFileNameBytes = 200;

// First author with role "writer", else the first author, else the series title.
std::string primaryAuthor(const KomgaBook &book);

// Replaces characters forbidden on FAT file systems and control characters with '_',
// trims leading and trailing spaces and dots. Never returns an empty string.
std::string sanitize(const std::string &component);

// "kepub.epub" for EPUB and comics, "pdf" for PDF, empty for unsupported media types.
std::string extensionFor(const std::string &mediaType);

// Truncates to at most maxBytes UTF-8 bytes without splitting a character.
std::string truncateUtf8(const std::string &text, std::size_t maxBytes);

// Candidate file names in order of preference:
// "<Author> - <Title>.<ext>", then with " [<first 6 chars of id>]", then with " [<id>]".
// Each candidate is at most MaxFileNameBytes UTF-8 bytes.
StringList candidateFileNames(const KomgaBook &book);

} // namespace FileNaming

} // namespace Kobold
