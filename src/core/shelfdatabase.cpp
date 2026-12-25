// SPDX-License-Identifier: MIT

#include "shelfdatabase.h"
#include "base/database.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/text.h"

#include <string>
#include <vector>


namespace Kobold
{

namespace
{
ShelfBook bookFrom(const Query &query)
{
    ShelfBook book;
    book.id = query.integer(0);
    book.shelfId = query.integer(1);
    book.path = query.text(2);
    book.size = query.integer(3);
    book.modified = DateTime::fromMilliseconds(query.integer(4));
    book.fingerprint = query.text(5);
    if (!query.isNull(6)) {
        book.missingSince = DateTime::fromMilliseconds(query.integer(6));
    }
    book.mediaType = query.text(7);
    book.metadata = ShelfMetadata::bookFromJson(parseJson(query.text(8)).value.value_or(Json()));
    book.manual = ShelfMetadata::bookFromJson(parseJson(query.text(9)).value.value_or(Json()));
    book.online = ShelfMetadata::bookFromJson(parseJson(query.text(10)).value.value_or(Json()));
    return book;
}

const std::string BookColumns = "id, shelf_id, path, size, modified, fingerprint, missing_since, media_type, metadata, manual, online";

std::string compact(const Json &object)
{
    return toCompactJson(object);
}
}

std::string ShelfBook::sourceOf(const std::string &field) const
{
    if (ShelfMetadata::hasField(manual, field)) {
        return "manual";
    }
    if (ShelfMetadata::hasField(online, field)) {
        return "online";
    }
    if (!ShelfMetadata::hasField(metadata, field)) {
        return {};
    }
    // The names give series, volume and title; the file may say the same.
    const BookMetadata names = ShelfMetadata::fromNames(path);
    if (ShelfMetadata::hasField(names, field) && ShelfMetadata::fieldText(names, field) == ShelfMetadata::fieldText(metadata, field)) {
        return "names";
    }
    return "embedded";
}

ShelfDatabase::ShelfDatabase(const std::string &filePath)
    : m_filePath(filePath)
    , m_database(std::make_unique<Database>())
{
}

ShelfDatabase::~ShelfDatabase() = default;

std::string ShelfDatabase::defaultFilePath()
{
    return (Files::dataFolder() + "/kobold") + "/shelves.sqlite";
}

bool ShelfDatabase::open(std::string *errorString)
{
    Files::createFolders(Files::parentOf(m_filePath));
    Database &database = *m_database;
    if (!database.open(m_filePath, Database::Mode::Create)) {
        *errorString = i18n("cannot open %1: %2", m_filePath, database.lastError());
        return false;
    }
    database.execute("PRAGMA foreign_keys = ON");
    Query versionQuery(database, "PRAGMA user_version");
    const std::int64_t version = versionQuery.next() ? versionQuery.integer(0) : 0;
    versionQuery.reset();
    if (version > SchemaVersion) {
        *errorString = i18n("%1 was written by a newer Kobold", m_filePath);
        return false;
    }
    if (version == 0) {
        const StringList statements{
            "CREATE TABLE shelves (id INTEGER PRIMARY KEY, name TEXT NOT NULL UNIQUE, path TEXT NOT NULL, last_scan INTEGER)",
            "CREATE TABLE books (id INTEGER PRIMARY KEY, shelf_id INTEGER NOT NULL REFERENCES shelves(id) ON DELETE CASCADE, "
                           "path TEXT NOT NULL, size INTEGER NOT NULL, modified INTEGER NOT NULL, fingerprint TEXT NOT NULL, missing_since INTEGER, "
                           "media_type TEXT NOT NULL, metadata TEXT NOT NULL, UNIQUE (shelf_id, path))",
            "CREATE INDEX books_fingerprint ON books (shelf_id, fingerprint)",
            "PRAGMA user_version = 1",
        };
        for (const std::string &statement : statements) {
            if (!database.execute(statement)) {
                *errorString = i18n("cannot create %1: %2", m_filePath, database.lastError());
                return false;
            }
        }
    }
    if (version < 2) {
        // Manual and online values, and series edits (SPEC-SHELF.md §4.3, §4.4).
        const StringList statements{
            "ALTER TABLE books ADD COLUMN manual TEXT NOT NULL DEFAULT '{}'",
            "ALTER TABLE books ADD COLUMN online TEXT NOT NULL DEFAULT '{}'",
            "CREATE TABLE series_edits (shelf_id INTEGER NOT NULL REFERENCES shelves(id) ON DELETE CASCADE, series_key TEXT NOT NULL, "
                           "manual TEXT NOT NULL DEFAULT '{}', online TEXT NOT NULL DEFAULT '{}', PRIMARY KEY (shelf_id, series_key))",
            "PRAGMA user_version = 2",
        };
        database.begin();
        for (const std::string &statement : statements) {
            if (!database.execute(statement)) {
                *errorString = i18n("cannot update %1: %2", m_filePath, database.lastError());
                database.rollback();
                return false;
            }
        }
        database.commit();
    }
    return true;
}

std::vector<Shelf> ShelfDatabase::shelves() const
{
    std::vector<Shelf> shelves;
    Query query(*m_database, "SELECT id, name, path, last_scan FROM shelves ORDER BY name COLLATE NOCASE");
    while (query.next()) {
        Shelf shelf{query.integer(0), query.text(1), query.text(2), {}};
        if (!query.isNull(3)) {
            shelf.lastScan = DateTime::fromMilliseconds(query.integer(3));
        }
        shelves.push_back(shelf);
    }
    return shelves;
}

std::optional<Shelf> ShelfDatabase::shelf(std::int64_t id) const
{
    for (const Shelf &shelf : shelves()) {
        if (shelf.id == id) {
            return shelf;
        }
    }
    return std::nullopt;
}

std::optional<Shelf> ShelfDatabase::addShelf(const std::string &name, const std::string &path, std::string *errorString)
{
    ++m_generation;
    if (Text::trimmed(name).empty()) {
        *errorString = i18n("a shelf needs a name");
        return std::nullopt;
    }
    if (!Files::isFolder(path)) {
        *errorString = i18n("%1 is not a folder", path);
        return std::nullopt;
    }
    Query query(*m_database, "INSERT INTO shelves (name, path) VALUES (?, ?)");
    query.bind(Text::trimmed(name));
    query.bind(Files::absolute(path));
    if (!query.run()) {
        *errorString = i18n("a shelf named \"%1\" already exists", Text::trimmed(name));
        return std::nullopt;
    }
    return shelf(m_database->lastInsertedId());
}

bool ShelfDatabase::renameShelf(std::int64_t id, const std::string &name, std::string *errorString)
{
    ++m_generation;
    Query query(*m_database, "UPDATE shelves SET name = ? WHERE id = ?");
    query.bind(Text::trimmed(name));
    query.bind(id);
    if (Text::trimmed(name).empty() || !query.run()) {
        *errorString = i18n("a shelf named \"%1\" already exists", Text::trimmed(name));
        return false;
    }
    return true;
}

bool ShelfDatabase::removeShelf(std::int64_t id)
{
    ++m_generation;
    Query query(*m_database, "DELETE FROM shelves WHERE id = ?");
    query.bind(id);
    return query.run();
}

void ShelfDatabase::setLastScan(std::int64_t shelfId, const DateTime &when)
{
    Query query(*m_database, "UPDATE shelves SET last_scan = ? WHERE id = ?");
    query.bind(when.milliseconds());
    query.bind(shelfId);
    query.run();
}

std::vector<ShelfBook> ShelfDatabase::books(std::int64_t shelfId) const
{
    std::vector<ShelfBook> books;
    Query query(*m_database, formatted("SELECT %1 FROM books WHERE shelf_id = ? ORDER BY path", BookColumns));
    query.bind(shelfId);
    while (query.next()) {
        books.push_back(bookFrom(query));
    }
    return books;
}

std::optional<ShelfBook> ShelfDatabase::book(std::int64_t id) const
{
    Query query(*m_database, formatted("SELECT %1 FROM books WHERE id = ?", BookColumns));
    query.bind(id);
    if (!query.next()) {
        return std::nullopt;
    }
    return bookFrom(query);
}

bool ShelfDatabase::saveBook(ShelfBook &book)
{
    ++m_generation;
    Query query(*m_database,
                book.id == 0 ? "INSERT INTO books (shelf_id, path, size, modified, fingerprint, missing_since, media_type, metadata, manual, online) "
                               "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"
                             : "UPDATE books SET path = ?, size = ?, modified = ?, fingerprint = ?, missing_since = ?, media_type = ?, "
                               "metadata = ?, manual = ?, online = ? WHERE id = ?");
    if (book.id == 0) {
        query.bind(book.shelfId);
    }
    query.bind(book.path).bind(book.size).bind(book.modified.milliseconds()).bind(book.fingerprint);
    query.bind(book.missingSince.isValid() ? SqlValue(book.missingSince.milliseconds()) : SqlValue());
    query.bind(book.mediaType);
    query.bind(compact(ShelfMetadata::toJson(book.metadata)));
    query.bind(compact(ShelfMetadata::toJson(book.manual)));
    query.bind(compact(ShelfMetadata::toJson(book.online)));
    if (book.id != 0) {
        query.bind(book.id);
    }
    if (!query.run()) {
        return false;
    }
    if (book.id == 0) {
        book.id = m_database->lastInsertedId();
    }
    return true;
}

bool ShelfDatabase::removeBook(std::int64_t id)
{
    ++m_generation;
    Query query(*m_database, "DELETE FROM books WHERE id = ?");
    query.bind(id);
    return query.run();
}

SeriesEdit ShelfDatabase::seriesEdit(std::int64_t shelfId, const std::string &key) const
{
    SeriesEdit edit{shelfId, key, {}, {}};
    Query query(*m_database, "SELECT manual, online FROM series_edits WHERE shelf_id = ? AND series_key = ?");
    query.bind(shelfId);
    query.bind(key);
    if (query.next()) {
        edit.manual = ShelfMetadata::seriesFromJson(parseJson(query.text(0)).value.value_or(Json()));
        edit.online = ShelfMetadata::seriesFromJson(parseJson(query.text(1)).value.value_or(Json()));
    }
    return edit;
}

std::vector<SeriesEdit> ShelfDatabase::seriesEdits(std::int64_t shelfId) const
{
    std::vector<SeriesEdit> edits;
    Query query(*m_database, "SELECT series_key, manual, online FROM series_edits WHERE shelf_id = ? ORDER BY series_key");
    query.bind(shelfId);
    while (query.next()) {
        edits.push_back(SeriesEdit{shelfId,
                                query.text(0),
                                ShelfMetadata::seriesFromJson(parseJson(query.text(1)).value.value_or(Json())),
                                ShelfMetadata::seriesFromJson(parseJson(query.text(2)).value.value_or(Json()))});
    }
    return edits;
}

bool ShelfDatabase::saveSeriesEdit(const SeriesEdit &edit)
{
    ++m_generation;
    if (edit.manual.isEmpty() && edit.online.isEmpty()) {
        Query query(*m_database, "DELETE FROM series_edits WHERE shelf_id = ? AND series_key = ?");
        return query.bind(edit.shelfId).bind(edit.key).run();
    }
    Query query(*m_database, "INSERT OR REPLACE INTO series_edits (shelf_id, series_key, manual, online) VALUES (?, ?, ?, ?)");
    query.bind(edit.shelfId).bind(edit.key);
    query.bind(compact(ShelfMetadata::toJson(edit.manual))).bind(compact(ShelfMetadata::toJson(edit.online)));
    return query.run();
}

bool ShelfDatabase::transaction()
{
    return m_database->begin();
}

bool ShelfDatabase::commit()
{
    return m_database->commit();
}

} // namespace Kobold
