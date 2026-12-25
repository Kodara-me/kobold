// SPDX-License-Identifier: MIT

#include "shelfedits.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/text.h"

#include <map>
#include <string>
#include <vector>
#include "jsonfile.h"
#include "shelfcovers.h"

namespace Kobold::ShelfEdits
{

namespace
{
// A cover image is kept among Kobold's covers: the original may go away.
bool keepCover(std::string *coverImage, std::string *errorString)
{
    if (coverImage->empty() || coverImage->starts_with(ShelfCovers::imagesFolder() + '/')) {
        return true;
    }
    const std::string stored = ShelfCovers::storeImageFile(*coverImage, errorString);
    if (stored.empty()) {
        return false;
    }
    *coverImage = stored;
    return true;
}

std::string imageData(const std::string &path)
{
    const auto data = path.empty() ? std::nullopt : Files::read(path);
    return data ? Text::base64(*data) : std::string();
}

// Exported covers carry their image; imported ones are stored again here.
Json exportCover(Json object)
{
    const std::string data = imageData(JsonValue::text(object, "coverImage"));
    object.erase("coverImage");
    if (!data.empty()) {
        object["coverImageData"] = data;
    }
    return object;
}

Json importCover(Json object)
{
    const std::string data = Text::fromBase64(JsonValue::text(object, "coverImageData")).value_or(std::string());
    object.erase("coverImageData");
    if (!data.empty()) {
        std::string error;
        const std::string stored = ShelfCovers::storeImage(data, &error);
        if (!stored.empty()) {
            object["coverImage"] = stored;
        }
    }
    return object;
}
}

bool setBookFields(ShelfDatabase *database,
                   const std::vector<std::int64_t> &bookIds,
                   Layer layer,
                   const BookMetadata &values,
                   const StringList &fields,
                   const StringList &cleared,
                   std::string *errorString)
{
    BookMetadata source = values;
    if (contains(fields, "cover") && !keepCover(&source.coverImage, errorString)) {
        return false;
    }
    database->transaction();
    for (const std::int64_t id : bookIds) {
        auto book = database->book(id);
        if (!book) {
            *errorString = i18n("no book %1", id);
            database->commit();
            return false;
        }
        BookMetadata &target = layer == Layer::Manual ? book->manual : book->online;
        for (const std::string &field : fields) {
            ShelfMetadata::copyField(&target, source, field);
        }
        for (const std::string &field : cleared) {
            ShelfMetadata::copyField(&target, BookMetadata(), field);
        }
        if (!database->saveBook(*book)) {
            *errorString = i18n("cannot save the book %1", id);
            database->commit();
            return false;
        }
        ShelfCovers::forget(id);
    }
    return database->commit();
}

bool setSeriesFields(ShelfDatabase *database,
                     std::int64_t shelfId,
                     const std::string &key,
                     Layer layer,
                     const SeriesMetadata &values,
                     const StringList &fields,
                     const StringList &cleared,
                     std::string *errorString)
{
    SeriesMetadata source = values;
    if (contains(fields, "cover") && !keepCover(&source.coverImage, errorString)) {
        return false;
    }
    SeriesEdit edit = database->seriesEdit(shelfId, key);
    SeriesMetadata &target = layer == Layer::Manual ? edit.manual : edit.online;
    for (const std::string &field : fields) {
        ShelfMetadata::copyField(&target, source, field);
    }
    for (const std::string &field : cleared) {
        ShelfMetadata::copyField(&target, SeriesMetadata(), field);
    }
    if (!database->saveSeriesEdit(edit)) {
        *errorString = i18n("cannot save the series");
        return false;
    }
    return true;
}

bool exportEdits(const ShelfDatabase &database, const std::string &filePath, std::string *errorString)
{
    Json books = Json::array();
    Json series = Json::array();
    for (const Shelf &shelf : database.shelves()) {
        for (const ShelfBook &book : database.books(shelf.id)) {
            if (book.manual == BookMetadata() && book.online == BookMetadata()) {
                continue;
            }
            books.push_back(Json::object({{"shelf", shelf.name},
                                     {"fingerprint", book.fingerprint},
                                     {"path", book.path},
                                     {"manual", exportCover(ShelfMetadata::toJson(book.manual))},
                                     {"online", exportCover(ShelfMetadata::toJson(book.online))}}));
        }
        for (const SeriesEdit &edit : database.seriesEdits(shelf.id)) {
            series.push_back(Json::object({{"shelf", shelf.name},
                                      {"key", edit.key},
                                      {"manual", exportCover(ShelfMetadata::toJson(edit.manual))},
                                      {"online", exportCover(ShelfMetadata::toJson(edit.online))}}));
        }
    }
    const Json root = Json::object({{"format", "kobold-shelf-edits"},
                           {"version", 1},
                           {"books", books},
                           {"series", series}});
    return writeJsonObjectFile(filePath, root, errorString);
}

ImportReport importEdits(ShelfDatabase *database, const std::string &filePath)
{
    ImportReport report;
    const JsonFileReadResult file = readJsonObjectFile(filePath);
    if (file.status != JsonFileReadResult::Status::Ok) {
        report.errorString = file.status == JsonFileReadResult::Status::Missing ? i18n("%1 not found", filePath)
                                                                                : i18n("%1 is not a Kobold shelf edits file", filePath);
        return report;
    }
    if (JsonValue::text(file.object, "format") != "kobold-shelf-edits" || JsonValue::integer(file.object, "version") != 1) {
        report.errorString = i18n("%1 is not a Kobold shelf edits file", filePath);
        return report;
    }
    std::map<std::string, Shelf> shelves;
    for (const Shelf &shelf : database->shelves()) {
        shelves.insert_or_assign(Text::caseFolded(shelf.name), shelf);
    }

    database->transaction();
    for (const Json &value : JsonValue::array(file.object, "books")) {
        const Json object = JsonValue::asObject(value);
        const auto shelf = shelves.find(Text::caseFolded(JsonValue::text(object, "shelf")));
        if (shelf == shelves.cend()) {
            ++report.unmatched;
            continue;
        }
        const std::string fingerprint = JsonValue::text(object, "fingerprint");
        const std::string path = JsonValue::text(object, "path");
        const std::vector<ShelfBook> books = database->books(shelf->second.id);
        auto match = std::find_if(books.cbegin(), books.cend(), [&fingerprint](const ShelfBook &book) {
            return !fingerprint.empty() && book.fingerprint == fingerprint;
        });
        if (match == books.cend()) {
            match = std::find_if(books.cbegin(), books.cend(), [&path](const ShelfBook &book) {
                return book.path == path;
            });
        }
        if (match == books.cend()) {
            ++report.unmatched;
            continue;
        }
        ShelfBook book = *match;
        book.manual = ShelfMetadata::bookFromJson(importCover(JsonValue::object(object, "manual")));
        book.online = ShelfMetadata::bookFromJson(importCover(JsonValue::object(object, "online")));
        database->saveBook(book);
        ShelfCovers::forget(book.id);
        ++report.books;
    }
    for (const Json &value : JsonValue::array(file.object, "series")) {
        const Json object = JsonValue::asObject(value);
        const auto shelf = shelves.find(Text::caseFolded(JsonValue::text(object, "shelf")));
        if (shelf == shelves.cend()) {
            continue;
        }
        database->saveSeriesEdit(SeriesEdit{shelf->second.id,
                                            JsonValue::text(object, "key"),
                                            ShelfMetadata::seriesFromJson(importCover(JsonValue::object(object, "manual"))),
                                            ShelfMetadata::seriesFromJson(importCover(JsonValue::object(object, "online")))});
        ++report.series;
    }
    report.ok = database->commit();
    if (!report.ok) {
        report.errorString = i18n("cannot save the imported values");
    }
    return report;
}

} // namespace Kobold::ShelfEdits
