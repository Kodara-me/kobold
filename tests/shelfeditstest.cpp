// SPDX-License-Identifier: MIT

#include "shelfcovers.h"
#include "base/files.h"
#include "support/check.h"
#include "support/png.h"
#include "support/testfiles.h"

#include <string>
#include <vector>
#include "shelfdatabase.h"
#include "shelfedits.h"
#include "shelflibrary.h"
#include "shelfscanner.h"

using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
// A comic of three single-colour pages.
void writeCbz(const std::string &path)
{
    Files::createFolders(Files::parentOf(path));
    ZipWriter zip(path);
    zip.add("01.png", png(Red));
    zip.add("02.png", png(Green));
    zip.add("03.png", png(Blue));
    zip.close();
}
}

std::unique_ptr<Files::TemporaryFolder> m_dir;
std::unique_ptr<ShelfDatabase> m_database;
std::int64_t m_shelf = 0;

std::string folder()
{
    return m_dir->filePath("share");
}

void scan()
{
    ShelfScanner scanner(m_database.get());
    std::optional<ShelfScanReport> finished;
    scanner.finished.connect([&finished](const ShelfScanReport &report) {
        finished = report;
    });
    scanner.scan(m_shelf);
    WAIT_FOR(finished);
}

ShelfBook bookAt(const std::string &path)
{
    for (const ShelfBook &book : m_database->books(m_shelf)) {
        if (book.path == path) {
            return book;
        }
    }
    return {};
}

ShelfSeries seriesNamed(const std::string &name)
{
    ShelfLibrary library(m_database.get());
    for (const ShelfSeries &series : library.series(m_shelf)) {
        if (series.name == name) {
            return series;
        }
    }
    return {};
}

SETUP
{
    Files::removeAll((Files::dataFolder() + "/kobold"));
    Files::removeAll(ShelfCovers::cacheFolder());
    m_dir = std::make_unique<Files::TemporaryFolder>();
    writeCbz(folder() + "/Naruto/Naruto - Tome 01.cbz");
    writeCbz(folder() + "/Naruto/Naruto - Tome 02.cbz");
    m_database = std::make_unique<ShelfDatabase>(m_dir->filePath("shelves.sqlite"));
    std::string error;
    CHECK(m_database->open(&error));
    m_shelf = m_database->addShelf("Home", folder(), &error)->id;
    scan();
}

CLEANUP
{
    m_database.reset();
    m_dir.reset();
}

// SHAC 5: a manual title wins over the file's; clearing it brings the file's back.
TEST(manualValueWinsAndClearingFallsBack)
{
    ShelfBook book = bookAt("Naruto/Naruto - Tome 01.cbz");
    EQUAL(book.effective().title, "Naruto - Tome 01");
    EQUAL(book.sourceOf("title"), "names");

    BookMetadata values;
    values.title = "Uzumaki Naruto";
    values.ageRating = 12;
    std::string error;
    CHECK(ShelfEdits::setBookFields(m_database.get(), {book.id}, ShelfEdits::Layer::Online, values, {"ageRating"}, {}, &error));
    CHECK(ShelfEdits::setBookFields(m_database.get(), {book.id}, ShelfEdits::Layer::Manual, values, {"title"}, {}, &error));
    book = bookAt("Naruto/Naruto - Tome 01.cbz");
    EQUAL(book.effective().title, "Uzumaki Naruto");
    EQUAL(book.sourceOf("title"), "manual");
    EQUAL(book.sourceOf("ageRating"), "online");

    // A rescan rewrites what the file says, never the edits.
    scan();
    EQUAL(bookAt("Naruto/Naruto - Tome 01.cbz").effective().title, "Uzumaki Naruto");

    CHECK(ShelfEdits::setBookFields(m_database.get(), {book.id}, ShelfEdits::Layer::Manual, {}, {}, {"title"}, &error));
    EQUAL(bookAt("Naruto/Naruto - Tome 01.cbz").effective().title, "Naruto - Tome 01");
}

// SHAC 4: renaming a file keeps its manual edits.
TEST(movedFileKeepsItsEdits)
{
    const ShelfBook book = bookAt("Naruto/Naruto - Tome 02.cbz");
    BookMetadata values;
    values.summary = "The exam begins.";
    std::string error;
    CHECK(ShelfEdits::setBookFields(m_database.get(), {book.id}, ShelfEdits::Layer::Manual, values, {"summary"}, {}, &error));
    CHECK(Files::rename(folder() + "/Naruto/Naruto - Tome 02.cbz", folder() + "/Naruto/Naruto T02.cbz"));
    scan();
    const ShelfBook moved = bookAt("Naruto/Naruto T02.cbz");
    EQUAL(moved.id, book.id);
    EQUAL(moved.effective().summary, "The exam begins.");
}

// Several books at once, then a series edit: name, age and direction reach the library and
// the copy's metadata hash.
TEST(seriesAndSeveralBooks)
{
    const ShelfSeries before = seriesNamed("Naruto");
    EQUAL(before.books.size(), 2);
    const std::string hashBefore = ShelfLibrary(m_database.get()).toKomgaBook(before.books.front(), before).fileHash;

    BookMetadata shared;
    shared.authors = {"Masashi Kishimoto"};
    shared.genres = {"Shōnen"};
    std::string error;
    CHECK(ShelfEdits::setBookFields(m_database.get(),
                                      {before.books.at(0).id, before.books.at(1).id},
                                      ShelfEdits::Layer::Manual,
                                      shared,
                                      {"authors", "genres"},
                                      {},
                                      &error));

    SeriesMetadata series;
    series.name = "Naruto (Kana)";
    series.ageRating = 16;
    series.readingDirection = "rtl";
    CHECK(ShelfEdits::setSeriesFields(m_database.get(),
                                        m_shelf,
                                        before.key,
                                        ShelfEdits::Layer::Manual,
                                        series,
                                        {"name", "ageRating", "readingDirection"},
                                        {},
                                        &error));

    ShelfLibrary library(m_database.get());
    const ShelfSeries after = seriesNamed("Naruto (Kana)");
    EQUAL(after.id, before.id);
    const KomgaSeries komga = library.toKomgaSeries(after);
    EQUAL(komga.ageRating, 16);
    EQUAL(komga.readingDirection, "RIGHT_TO_LEFT");
    EQUAL(komga.genres, StringList({"Shōnen"}));
    const KomgaBook book = library.toKomgaBook(after.books.front(), after);
    EQUAL(book.seriesTitle, "Naruto (Kana)");
    EQUAL(book.authors.front().name, "Masashi Kishimoto");
    // What the Kobo shows changed: the book is copied again.
    CHECK(book.fileHash != hashBefore);

    // Clearing the name brings the books' series name back.
    CHECK(ShelfEdits::setSeriesFields(m_database.get(), m_shelf, before.key, ShelfEdits::Layer::Manual, {}, {}, {"name"}, &error));
    EQUAL(seriesNamed("Naruto").id, before.id);
}

// SPEC-SHELF.md §4.4: a cover from another page, or from an image.
TEST(chosenCovers)
{
    const ShelfBook book = bookAt("Naruto/Naruto - Tome 01.cbz");
    const Shelf shelf = *m_database->shelf(m_shelf);
    CHECK(shows(ShelfCovers::cover(book, shelf), Red));
    EQUAL(ShelfMetadata::pageCount(folder() + "/Naruto/Naruto - Tome 01.cbz"), 3);

    BookMetadata values;
    CHECK(ShelfMetadata::setFieldText(&values, "cover", "page:3"));
    std::string error;
    CHECK(ShelfEdits::setBookFields(m_database.get(), {book.id}, ShelfEdits::Layer::Manual, values, {"cover"}, {}, &error));
    CHECK(shows(ShelfCovers::cover(bookAt(book.path), shelf), Blue));

    const std::string image = m_dir->filePath("cover.png");
    writeFile(image, png(Yellow));
    values = BookMetadata();
    values.coverImage = image;
    CHECK(ShelfEdits::setBookFields(m_database.get(), {book.id}, ShelfEdits::Layer::Manual, values, {"cover"}, {}, &error));
    // The image is kept by Kobold: the original can go.
    Files::remove(image);
    const ShelfBook edited = bookAt(book.path);
    CHECK(edited.manual.coverImage.starts_with(ShelfCovers::imagesFolder()));
    CHECK(shows(ShelfCovers::cover(edited, shelf), Yellow));
}

// SHAC 9: export, then import on a clean database, brings the edits back.
TEST(exportThenImport)
{
    const ShelfSeries series = seriesNamed("Naruto");
    BookMetadata values;
    values.title = "Uzumaki Naruto";
    std::string error;
    CHECK(ShelfEdits::setBookFields(m_database.get(), {series.books.front().id}, ShelfEdits::Layer::Manual, values, {"title"}, {}, &error));
    SeriesMetadata seriesValues;
    seriesValues.summary = "A ninja.";
    CHECK(ShelfEdits::setSeriesFields(m_database.get(), m_shelf, series.key, ShelfEdits::Layer::Online, seriesValues, {"summary"}, {}, &error));

    const std::string file = m_dir->filePath("edits.json");
    CHECK_WITH(ShelfEdits::exportEdits(*m_database, file, &error), error);

    // Another computer: a new database, the same share under the same shelf name.
    ShelfDatabase other(m_dir->filePath("other.sqlite"));
    CHECK(other.open(&error));
    const std::int64_t shelf = other.addShelf("Home", folder(), &error)->id;
    ShelfScanner scanner(&other);
    std::optional<ShelfScanReport> finished;
    scanner.finished.connect([&finished](const ShelfScanReport &report) {
        finished = report;
    });
    scanner.scan(shelf);
    WAIT_FOR(finished);

    const ShelfEdits::ImportReport report = ShelfEdits::importEdits(&other, file);
    CHECK_WITH(report.ok, report.errorString);
    EQUAL(report.books, 1);
    EQUAL(report.series, 1);
    EQUAL(report.unmatched, 0);
    ShelfLibrary library(&other);
    const std::vector<ShelfSeries> imported = library.series(shelf);
    EQUAL(imported.size(), 1);
    EQUAL(imported.front().books.front().effective().title, "Uzumaki Naruto");
    EQUAL(imported.front().edits.summary, "A ninja.");

    CHECK(!ShelfEdits::importEdits(&other, m_dir->filePath("shelves.sqlite")).ok);
}

// A database of schema 1 is updated in place and keeps its books.
TEST(updatesSchemaOne)
{
    const std::string path = m_dir->filePath("old.sqlite");
    execute(path, "CREATE TABLE shelves (id INTEGER PRIMARY KEY, name TEXT NOT NULL UNIQUE, path TEXT NOT NULL, last_scan INTEGER)");
    execute(path, "CREATE TABLE books (id INTEGER PRIMARY KEY, shelf_id INTEGER NOT NULL REFERENCES shelves(id) ON DELETE CASCADE, "
                                          "path TEXT NOT NULL, size INTEGER NOT NULL, modified INTEGER NOT NULL, fingerprint TEXT NOT NULL, missing_since INTEGER, "
                                          "media_type TEXT NOT NULL, metadata TEXT NOT NULL, UNIQUE (shelf_id, path))");
    execute(path, "INSERT INTO shelves VALUES (1, 'Old', '/nowhere', NULL)");
    execute(path, "INSERT INTO books VALUES (1, 1, 'a.epub', 1, 0, 'f', NULL, 'application/epub+zip', '{\"title\":\"A\"}')");
    execute(path, "PRAGMA user_version = 1");

    ShelfDatabase database(path);
    std::string error;
    CHECK_WITH(database.open(&error), error);
    ShelfBook book = *database.book(1);
    EQUAL(book.effective().title, "A");
    book.manual.title = "B";
    CHECK(database.saveBook(book));
    EQUAL(database.book(1)->effective().title, "B");
}

TEST(fieldText)
{
    BookMetadata metadata;
    CHECK(ShelfMetadata::setFieldText(&metadata, "number", "2,5"));
    EQUAL(*metadata.number, 2.5);
    CHECK(!ShelfMetadata::setFieldText(&metadata, "ageRating", "old"));
    CHECK(ShelfMetadata::setFieldText(&metadata, "releaseDate", "1999"));
    EQUAL(metadata.releaseDate, Date(1999, 1, 1));
    CHECK(!ShelfMetadata::setFieldText(&metadata, "readingDirection", "up"));
    CHECK(ShelfMetadata::setFieldText(&metadata, "authors", "A, B"));
    EQUAL(ShelfMetadata::fieldText(metadata, "authors"), "A, B");
    EQUAL(ShelfMetadata::bookFromJson(ShelfMetadata::toJson(metadata)), metadata);
}

TEST_MAIN
