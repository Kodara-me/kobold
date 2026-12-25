// SPDX-License-Identifier: MIT

#include "bookformat.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>

#include "komgabook.h"
#include "syncexecutor.h"

namespace Kobold
{

std::string formatName(const std::string &mediaType)
{
    if (mediaType == MediaTypeEpub) {
        return "EPUB";
    }
    if (mediaType == MediaTypePdf) {
        return "PDF";
    }
    if (mediaType == "application/zip") {
        return "CBZ";
    }
    if (mediaType.starts_with("application/x-rar-compressed") || mediaType == "application/vnd.rar") {
        return "CBR";
    }
    return mediaType.empty() ? "?" : mediaType;
}

std::string formatName(const KomgaBook &book)
{
    if (!book.mediaType.empty()) {
        return formatName(book.mediaType);
    }
    const std::string extension = Text::toUpper(book.url.substr(book.url.rfind('.') + 1));
    return extension.empty() || extension == Text::toUpper(book.url) ? "?" : extension + '?';
}

std::string bookLine(const KomgaBook &book, bool selected, const std::string &indent)
{
    return formatted("%1%2 %3  %4  %5", indent, selected ? "*" : " ", Text::padded(book.id, 13), Text::padded(formatName(book), 5), bookLabel(book));
}

} // namespace Kobold
