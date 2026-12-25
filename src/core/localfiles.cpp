// SPDX-License-Identifier: MIT

#include "localfiles.h"
#include "base/checksum.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>

namespace Kobold::LocalFiles
{

bool isLocalId(const std::string &id)
{
    return id.starts_with(IdPrefix);
}

std::string idFor(const std::string &absolutePath)
{
    return std::string(IdPrefix) + Checksum::sha1(absolutePath).substr(0, 16);
}

std::string mediaTypeFor(const std::string &path)
{
    const std::string lower = Text::toLower(path);
    if (lower.ends_with(".epub")) {
        return std::string(MediaTypeEpub);
    }
    if (lower.ends_with(".pdf")) {
        return std::string(MediaTypePdf);
    }
    if (lower.ends_with(".cbz")) {
        return "application/zip";
    }
    if (lower.ends_with(".cbr")) {
        return "application/x-rar-compressed";
    }
    return {};
}

std::string baseName(const std::string &path)
{
    std::string name = Files::nameOf(path);
    for (const std::string_view extension : {".kepub.epub",
                                              ".epub",
                                              ".pdf",
                                              ".cbz",
                                              ".cbr"}) {
        if (Text::endsWithIgnoringCase(name, extension)) {
            name.resize(name.size() - extension.size());
            break;
        }
    }
    return name;
}

std::optional<KomgaBook> describe(const std::string &absolutePath)
{
    if (!Files::isFile(absolutePath)) {
        return std::nullopt;
    }
    KomgaBook book;
    book.id = idFor(absolutePath);
    book.name = baseName(absolutePath);
    book.title = book.name;
    book.mediaType = mediaTypeFor(absolutePath);
    book.mediaStatus = MediaStatusReady;
    book.epubIsKepub = Text::endsWithIgnoringCase(absolutePath, ".kepub.epub");
    book.sizeBytes = Files::size(absolutePath);
    book.fileLastModified = Files::modified(absolutePath);
    book.fileHash = formatted("%1-%2", book.sizeBytes, book.fileLastModified.milliseconds());
    return book;
}

} // namespace Kobold::LocalFiles
