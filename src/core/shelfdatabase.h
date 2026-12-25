// SPDX-License-Identifier: MIT

#pragma once

#include "shelfmetadata.h"
#include "base/datetime.h"
#include "base/text.h"

#include <string>
#include <vector>

#include <memory>
#include <optional>

namespace Kobold
{

class Database;

// A folder of books Kobold scans (SPEC-SHELF.md §2).
struct Shelf {
    std::int64_t id = 0;
    std::string name;
    std::string path;
    DateTime lastScan;
};

// A book found on a shelf (SPEC-SHELF.md §3, §5).
struct ShelfBook {
    std::int64_t id = 0;
    std::int64_t shelfId = 0;
    // Relative to the shelf folder, '/' separated.
    std::string path;
    std::int64_t size = 0;
    DateTime modified;
    // Size and SHA-1 of the first MiB: follows a book that moved.
    std::string fingerprint;
    // Set while the file is missing from the folder.
    DateTime missingSince;
    std::string mediaType;
    // Embedded metadata merged over what the names give (SPEC-SHELF.md §4.1, §4.2): what the
    // file says, rewritten by each scan.
    BookMetadata metadata;
    // Values the user typed (§4.4) and online values the user accepted (§4.3); kept by scans.
    BookMetadata manual;
    BookMetadata online;

    // What Kobold shows and sends: manual, then online, then the file (SPEC-SHELF.md §4).
    BookMetadata effective() const
    {
        return ShelfMetadata::merge(manual, ShelfMetadata::merge(online, metadata));
    }
    // "manual", "online", "embedded", "names" or "" (unset).
    std::string sourceOf(const std::string &field) const;
};

// Edits of a series, by the key of its name (SPEC-SHELF.md §4.4).
struct SeriesEdit {
    std::int64_t shelfId = 0;
    std::string key;
    SeriesMetadata manual;
    SeriesMetadata online;

    SeriesMetadata effective() const
    {
        return ShelfMetadata::merge(manual, online);
    }
};

// Shelves and their books in ~/.local/share/kobold/shelves.sqlite (SPEC-SHELF.md §5).
// One instance per thread.
class ShelfDatabase
{
public:
    static constexpr int SchemaVersion = 2;

    explicit ShelfDatabase(const std::string &filePath = defaultFilePath());
    ~ShelfDatabase();
    ShelfDatabase(const ShelfDatabase &) = delete;
    ShelfDatabase &operator=(const ShelfDatabase &) = delete;

    static std::string defaultFilePath();

    // Creates the file and the schema when needed.
    bool open(std::string *errorString);

    std::vector<Shelf> shelves() const;
    std::optional<Shelf> shelf(std::int64_t id) const;
    std::optional<Shelf> addShelf(const std::string &name, const std::string &path, std::string *errorString);
    bool renameShelf(std::int64_t id, const std::string &name, std::string *errorString);
    // Forgets the shelf and its books (never the files).
    bool removeShelf(std::int64_t id);
    void setLastScan(std::int64_t shelfId, const DateTime &when);

    std::vector<ShelfBook> books(std::int64_t shelfId) const;
    std::optional<ShelfBook> book(std::int64_t id) const;
    // Inserts when id is 0 (and sets it), updates otherwise.
    bool saveBook(ShelfBook &book);
    bool removeBook(std::int64_t id);

    // Empty edits when the series has none. Saving empty edits removes them.
    SeriesEdit seriesEdit(std::int64_t shelfId, const std::string &key) const;
    std::vector<SeriesEdit> seriesEdits(std::int64_t shelfId) const;
    bool saveSeriesEdit(const SeriesEdit &edit);

    // Changes after every write, so that readers can cache what they computed.
    std::uint64_t generation() const
    {
        return m_generation;
    }

    bool transaction();
    bool commit();

private:
    std::string m_filePath;
    std::unique_ptr<Database> m_database;
    std::uint64_t m_generation = 0;
};

} // namespace Kobold
