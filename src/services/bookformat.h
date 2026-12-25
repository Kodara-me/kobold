// SPDX-License-Identifier: MIT

#pragma once

#include "base/text.h"

#include <string>

namespace Kobold
{
struct KomgaBook;
}

namespace Kobold
{

// Short format name for a Komga media type: EPUB, PDF, CBZ, CBR, or the type itself.
std::string formatName(const std::string &mediaType);

// Format of a book; while Komga has not analyzed the file yet, its extension followed by "?".
std::string formatName(const KomgaBook &book);

// "<* or space> <id> <format> <label>", as printed by select search and library commands.
std::string bookLine(const KomgaBook &book, bool selected, const std::string &indent = std::string());

} // namespace Kobold
