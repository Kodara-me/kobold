// SPDX-License-Identifier: MIT

#include "komgabook.h"
#include "base/json.h"

#include <string>

namespace Kobold
{

namespace
{
DateTime parseDateTime(const Json &value)
{
    return DateTime::fromIso(JsonValue::asText(value));
}
}

std::optional<KomgaBook> KomgaBook::fromJson(const Json &object)
{
    KomgaBook book;
    book.id = JsonValue::text(object, "id");
    if (book.id.empty()) {
        return std::nullopt;
    }

    book.name = JsonValue::text(object, "name");
    book.url = JsonValue::text(object, "url");
    book.seriesTitle = JsonValue::text(object, "seriesTitle");
    book.seriesId = JsonValue::text(object, "seriesId");
    book.libraryId = JsonValue::text(object, "libraryId");
    book.fileHash = JsonValue::text(object, "fileHash");
    book.fileLastModified = parseDateTime(JsonValue::member(object, "fileLastModified"));
    book.sizeBytes = JsonValue::integer(object, "sizeBytes");

    const Json media = JsonValue::object(object, "media");
    book.mediaType = JsonValue::text(media, "mediaType");
    book.mediaStatus = JsonValue::text(media, "status");
    book.pagesCount = int(JsonValue::integer(media, "pagesCount"));
    book.epubIsKepub = JsonValue::boolean(media, "epubIsKepub");

    const Json metadata = JsonValue::object(object, "metadata");
    book.title = JsonValue::text(metadata, "title");
    book.numberSort = JsonValue::number(metadata, "numberSort");
    const Json authors = JsonValue::array(metadata, "authors");
    for (const Json &author : authors) {
        const Json authorObject = JsonValue::asObject(author);
        book.authors.push_back({JsonValue::text(authorObject, "name"), JsonValue::text(authorObject, "role")});
    }

    const Json progressValue = JsonValue::member(object, "readProgress");
    if (progressValue.is_object()) {
        const Json progress = JsonValue::asObject(progressValue);
        book.readProgress = KomgaReadProgress{
            int(JsonValue::integer(progress, "page")),
            JsonValue::boolean(progress, "completed"),
            parseDateTime(JsonValue::member(progress, "readDate")),
            parseDateTime(JsonValue::member(progress, "lastModified")),
        };
    }

    return book;
}

bool isComicMediaType(const std::string &mediaType)
{
    return mediaType == "application/zip" || mediaType.starts_with("application/x-rar-compressed")
        || mediaType == "application/vnd.rar";
}

bool isSupportedMediaType(const std::string &mediaType)
{
    return mediaType == MediaTypeEpub || mediaType == MediaTypePdf || isComicMediaType(mediaType);
}

} // namespace Kobold
