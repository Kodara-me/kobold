// SPDX-License-Identifier: MIT

#pragma once

#include "komgaclient.h"
#include "base/text.h"

#include <map>
#include <string>
#include <vector>
#include "shelfdatabase.h"

#include <optional>

namespace Kobold
{

// A series of a shelf: books grouped by series name; a book without series is a one-shot
// series of its own (SPEC-SHELF.md §4.2, §6).
struct ShelfSeries {
    // "shelf:<shelf id>:s<hash of the name>", or "shelf:<shelf id>:o<book id>" for a one-shot.
    std::string id;
    std::int64_t shelfId = 0;
    // The edited name when there is one, otherwise the name the books give.
    std::string name;
    // Key of the name the books give (empty for a one-shot); it keeps the series edits.
    std::string key;
    // Effective series edits (SPEC-SHELF.md §4.4).
    SeriesMetadata edits;
    // Sorted by volume, then title.
    std::vector<ShelfBook> books;
};

// Shelves seen as a book source (SPEC-SHELF.md §6): ids, series, Komga-shaped books, files and
// covers, read from a ShelfDatabase on the caller's thread.
class ShelfLibrary : public BookSource
{
public:
    static inline const std::string Prefix = "shelf:";

    explicit ShelfLibrary(ShelfDatabase *database);

    static bool isShelfId(const std::string &id);
    static std::string bookId(std::int64_t shelfId, std::int64_t bookId);
    // Key of a series name: the SHA-1 of its folded form, 12 hex digits.
    static std::string seriesKey(const std::string &name);
    // The shelf and book ids of "shelf:<shelf>:<book>"; nullopt for another id.
    static std::optional<std::pair<std::int64_t, std::int64_t>> parseBookId(const std::string &id);
    // The shelf of a shelf id.
    static std::optional<std::int64_t> shelfOf(const std::string &id);

    // The series with this id, or holding this book.
    std::optional<ShelfSeries> findSeries(const std::string &seriesId) const;
    std::optional<std::pair<ShelfSeries, ShelfBook>> findBook(const std::string &bookId) const;

    // Series of a shelf, books missing from the folder left out; sorted by name.
    std::vector<ShelfSeries> series(std::int64_t shelfId) const;
    KomgaBook toKomgaBook(const ShelfBook &book, const ShelfSeries &series) const;
    KomgaSeries toKomgaSeries(const ShelfSeries &series) const;

    // BookSource
    bool handles(const std::string &id) const override;
    std::optional<KomgaBook> book(const std::string &bookId) const override;
    std::optional<KomgaSeries> series(const std::string &seriesId) const override;
    std::vector<KomgaBook> seriesBooks(const std::string &seriesId) const override;
    std::string filePath(const std::string &bookId) const override;
    std::string cover(const std::string &id, bool isSeries) const override;

private:
    // Series of a shelf, computed once per database generation.
    struct Cache {
        bool valid = false;
        std::uint64_t generation = 0;
        std::vector<ShelfSeries> series;
        std::map<std::string, std::size_t> seriesIndex;
        // Book id → series index and book index.
        std::map<std::string, std::pair<std::size_t, std::size_t>> bookIndex;
    };
    const Cache &cached(std::int64_t shelfId) const;

    ShelfDatabase *m_database;
    mutable std::map<std::int64_t, Cache> m_cache;
};

} // namespace Kobold
