// SPDX-License-Identifier: MIT

#include "komgatypes.h"
#include "base/json.h"

namespace Kobold
{

std::optional<KomgaLibrary> KomgaLibrary::fromJson(const Json &object)
{
    KomgaLibrary library;
    library.id = JsonValue::text(object, "id");
    if (library.id.empty()) {
        return std::nullopt;
    }
    library.name = JsonValue::text(object, "name");
    return library;
}

std::optional<KomgaSeries> KomgaSeries::fromJson(const Json &object)
{
    KomgaSeries series;
    series.id = JsonValue::text(object, "id");
    if (series.id.empty()) {
        return std::nullopt;
    }
    series.libraryId = JsonValue::text(object, "libraryId");
    const Json metadata = JsonValue::object(object, "metadata");
    series.title = JsonValue::text(metadata, "title");
    series.readingDirection = JsonValue::text(metadata, "readingDirection");
    series.ageRating = int(JsonValue::integer(metadata, "ageRating", -1));
    series.genres = JsonValue::texts(metadata, "genres");
    if (series.title.empty()) {
        series.title = JsonValue::text(object, "name");
    }
    series.booksCount = int(JsonValue::integer(object, "booksCount"));
    return series;
}

std::optional<KomgaCollection> KomgaCollection::fromJson(const Json &object)
{
    KomgaCollection collection;
    collection.id = JsonValue::text(object, "id");
    if (collection.id.empty()) {
        return std::nullopt;
    }
    collection.name = JsonValue::text(object, "name");
    collection.ordered = JsonValue::boolean(object, "ordered");
    collection.seriesIds = JsonValue::texts(object, "seriesIds");
    return collection;
}

std::optional<KomgaReadList> KomgaReadList::fromJson(const Json &object)
{
    KomgaReadList readList;
    readList.id = JsonValue::text(object, "id");
    if (readList.id.empty()) {
        return std::nullopt;
    }
    readList.name = JsonValue::text(object, "name");
    readList.ordered = JsonValue::boolean(object, "ordered");
    readList.bookIds = JsonValue::texts(object, "bookIds");
    return readList;
}

} // namespace Kobold
