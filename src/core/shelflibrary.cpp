// SPDX-License-Identifier: MIT

#include "shelflibrary.h"
#include "base/checksum.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/json.h"
#include "base/text.h"

#include <map>
#include <string>
#include <vector>
#include "parental.h"
#include "shelfcovers.h"


#include <algorithm>

namespace Kobold
{

namespace
{
std::string metadataHash(const BookMetadata &metadata, const std::string &seriesName, const std::string &direction)
{
    // Changing what the Kobo shows copies the book again (SPEC-SHELF.md §6).
    const std::string text = metadata.title + '|' + Text::join(metadata.authors, ",") + '|' + seriesName
        + '|' + Text::fromDouble(metadata.number.value_or(-1)) + '|' + direction;
    return Checksum::sha1(text).substr(0, 8);
}
}

std::string ShelfLibrary::seriesKey(const std::string &name)
{
    return Checksum::sha1(foldForComparison(Text::trimmed(name))).substr(0, 12);
}

std::optional<std::pair<std::int64_t, std::int64_t>> ShelfLibrary::parseBookId(const std::string &id)
{
    if (!isShelfId(id)) {
        return std::nullopt;
    }
    const StringList parts = Text::split(id.substr(Prefix.size()), ':');
    if (parts.size() != 2) {
        return std::nullopt;
    }
    const auto shelfId = Text::toInteger(parts[0]);
    const auto bookId = Text::toInteger(parts[1]);
    if (!shelfId || !bookId) {
        return std::nullopt;
    }
    return std::make_pair(*shelfId, *bookId);
}

ShelfLibrary::ShelfLibrary(ShelfDatabase *database)
    : m_database(database)
{
}

bool ShelfLibrary::isShelfId(const std::string &id)
{
    return id.starts_with(Prefix);
}

std::string ShelfLibrary::bookId(std::int64_t shelfId, std::int64_t bookId)
{
    return std::string(Prefix) + std::to_string(shelfId) + ':' + std::to_string(bookId);
}

const ShelfLibrary::Cache &ShelfLibrary::cached(std::int64_t shelfId) const
{
    Cache &cache = m_cache[shelfId];
    if (!cache.valid || cache.generation != m_database->generation()) {
        cache.valid = true;
        cache.generation = m_database->generation();
        cache.series = series(shelfId);
        cache.seriesIndex.clear();
        cache.bookIndex.clear();
        for (std::size_t i = 0; i < cache.series.size(); ++i) {
            cache.seriesIndex.insert_or_assign(cache.series.at(i).id, i);
            for (std::size_t j = 0; j < cache.series.at(i).books.size(); ++j) {
                const ShelfBook &book = cache.series.at(i).books.at(j);
                cache.bookIndex.insert_or_assign(bookId(book.shelfId, book.id), std::pair(i, j));
            }
        }
    }
    return cache;
}

std::vector<ShelfSeries> ShelfLibrary::series(std::int64_t shelfId) const
{
    std::map<std::string, ShelfSeries> byKey;
    std::vector<ShelfSeries> oneShots;
    const std::string prefix = std::string(Prefix) + std::to_string(shelfId) + ':';
    for (const ShelfBook &book : m_database->books(shelfId)) {
        if (book.missingSince.isValid()) {
            continue;
        }
        const BookMetadata metadata = book.effective();
        if (Text::trimmed(metadata.series).empty()) {
            oneShots.push_back(ShelfSeries{prefix + 'o' + std::to_string(book.id), shelfId, metadata.title, {}, {}, {book}});
            continue;
        }
        const std::string key = seriesKey(metadata.series);
        auto it = byKey.find(key);
        if (it == byKey.end()) {
            it = byKey.insert_or_assign(key, ShelfSeries{prefix + 's' + key, shelfId, Text::trimmed(metadata.series), key, {}, {}}).first;
        }
        it->second.books.push_back(book);
    }
    for (const SeriesEdit &edit : m_database->seriesEdits(shelfId)) {
        const auto it = byKey.find(edit.key);
        if (it != byKey.end()) {
            it->second.edits = edit.effective();
            if (!it->second.edits.name.empty()) {
                it->second.name = it->second.edits.name;
            }
        }
    }

    std::vector<ShelfSeries> all;
    for (auto &[key, item] : byKey) {
        all.push_back(std::move(item));
    }
    all.insert(all.end(), oneShots.begin(), oneShots.end());
    for (ShelfSeries &series : all) {
        std::sort(series.books.begin(), series.books.end(), [](const ShelfBook &a, const ShelfBook &b) {
            const BookMetadata ma = a.effective();
            const BookMetadata mb = b.effective();
            const double na = ma.number.value_or(1e9);
            const double nb = mb.number.value_or(1e9);
            if (na != nb) {
                return na < nb;
            }
            return Text::compareNaturally(ma.sortTitle.empty() ? ma.title : ma.sortTitle, mb.sortTitle.empty() ? mb.title : mb.sortTitle) < 0;
        });
    }
    std::sort(all.begin(), all.end(), [](const ShelfSeries &a, const ShelfSeries &b) {
        const std::string left = !a.edits.sortName.empty() ? a.edits.sortName
            : a.key.empty() && !a.books.empty() && !a.books.front().effective().sortTitle.empty() ? a.books.front().effective().sortTitle
                                                                                                         : a.name;
        const std::string right = !b.edits.sortName.empty() ? b.edits.sortName
            : b.key.empty() && !b.books.empty() && !b.books.front().effective().sortTitle.empty() ? b.books.front().effective().sortTitle
                                                                                                         : b.name;
        return Text::compareNaturally(left, right) < 0;
    });
    return all;
}

KomgaBook ShelfLibrary::toKomgaBook(const ShelfBook &book, const ShelfSeries &series) const
{
    const BookMetadata metadata = book.effective();
    KomgaBook komga;
    komga.id = bookId(book.shelfId, book.id);
    komga.name = metadata.title;
    komga.title = metadata.title;
    komga.seriesId = series.id;
    komga.seriesTitle = series.name;
    komga.libraryId = std::string(Prefix) + std::to_string(book.shelfId);
    komga.numberSort = metadata.number.value_or(0);
    for (const std::string &author : metadata.authors) {
        komga.authors.push_back(KomgaAuthor{author, "writer"});
    }
    komga.mediaType = book.mediaType;
    komga.mediaStatus = MediaStatusReady;
    komga.epubIsKepub = Text::endsWithIgnoringCase(book.path, ".kepub.epub");
    const std::string direction = !series.edits.readingDirection.empty() ? series.edits.readingDirection : metadata.readingDirection;
    komga.fileHash = book.fingerprint + '-' + metadataHash(metadata, series.name, direction);
    komga.fileLastModified = book.modified;
    komga.sizeBytes = book.size;
    return komga;
}

KomgaSeries ShelfLibrary::toKomgaSeries(const ShelfSeries &series) const
{
    KomgaSeries komga;
    komga.id = series.id;
    komga.libraryId = std::string(Prefix) + std::to_string(series.shelfId);
    komga.title = series.name;
    komga.booksCount = int(series.books.size());
    for (const ShelfBook &book : series.books) {
        const BookMetadata metadata = book.effective();
        if (metadata.readingDirection == "rtl") {
            komga.readingDirection = "RIGHT_TO_LEFT";
        }
        komga.ageRating = std::max(komga.ageRating, metadata.ageRating);
        for (const std::string &genre : metadata.genres) {
            const bool known = std::any_of(komga.genres.begin(), komga.genres.end(), [&genre](const std::string &other) {
                return Text::equalsIgnoringCase(other, genre);
            });
            if (!known) {
                komga.genres.push_back(genre);
            }
        }
    }
    // What the series editor says wins over what its books say.
    if (!series.edits.readingDirection.empty()) {
        komga.readingDirection = series.edits.readingDirection == "rtl" ? "RIGHT_TO_LEFT" : "LEFT_TO_RIGHT";
    }
    if (series.edits.ageRating >= 0) {
        komga.ageRating = series.edits.ageRating;
    }
    if (!series.edits.genres.empty()) {
        komga.genres = series.edits.genres;
    }
    return komga;
}

std::optional<std::int64_t> ShelfLibrary::shelfOf(const std::string &id)
{
    if (!isShelfId(id)) {
        return std::nullopt;
    }
    const std::string rest = id.substr(Prefix.size());
    return Text::toInteger(rest.substr(0, rest.find(':')));
}

std::optional<ShelfSeries> ShelfLibrary::findSeries(const std::string &seriesId) const
{
    const auto shelfId = shelfOf(seriesId);
    if (!shelfId) {
        return std::nullopt;
    }
    const Cache &cache = cached(*shelfId);
    const auto it = cache.seriesIndex.find(seriesId);
    if (it == cache.seriesIndex.cend()) {
        return std::nullopt;
    }
    return cache.series.at(it->second);
}

std::optional<std::pair<ShelfSeries, ShelfBook>> ShelfLibrary::findBook(const std::string &id) const
{
    const auto shelfId = shelfOf(id);
    if (!shelfId) {
        return std::nullopt;
    }
    const Cache &cache = cached(*shelfId);
    const auto it = cache.bookIndex.find(id);
    if (it == cache.bookIndex.cend()) {
        return std::nullopt;
    }
    const ShelfSeries &item = cache.series.at(it->second.first);
    return std::make_pair(item, item.books.at(it->second.second));
}

bool ShelfLibrary::handles(const std::string &id) const
{
    return isShelfId(id);
}

std::optional<KomgaBook> ShelfLibrary::book(const std::string &id) const
{
    const auto found = findBook(id);
    if (!found) {
        return std::nullopt;
    }
    return toKomgaBook(found->second, found->first);
}

std::optional<KomgaSeries> ShelfLibrary::series(const std::string &seriesId) const
{
    const auto found = findSeries(seriesId);
    if (!found) {
        return std::nullopt;
    }
    return toKomgaSeries(*found);
}

std::vector<KomgaBook> ShelfLibrary::seriesBooks(const std::string &seriesId) const
{
    std::vector<KomgaBook> books;
    if (const auto found = findSeries(seriesId)) {
        for (const ShelfBook &book : found->books) {
            books.push_back(toKomgaBook(book, *found));
        }
    }
    return books;
}

std::string ShelfLibrary::filePath(const std::string &id) const
{
    const auto found = findBook(id);
    const auto shelf = found ? m_database->shelf(found->second.shelfId) : std::nullopt;
    if (!shelf) {
        return {};
    }
    return Files::joined(shelf->path, found->second.path);
}

std::string ShelfLibrary::cover(const std::string &id, bool isSeries) const
{
    std::optional<ShelfBook> book;
    Image image;
    if (isSeries) {
        if (const auto found = findSeries(id); found && !found->books.empty()) {
            book = found->books.front();
            image = ShelfCovers::seriesCover(found->edits);
        }
    } else if (const auto found = findBook(id)) {
        book = found->second;
    }
    const auto shelf = book ? m_database->shelf(book->shelfId) : std::nullopt;
    if (!shelf) {
        return {};
    }
    if (image.isEmpty()) {
        image = ShelfCovers::cover(*book, *shelf);
    }
    if (image.isEmpty()) {
        return {};
    }
    return image.toJpeg(85);
}

} // namespace Kobold
