// SPDX-License-Identifier: MIT

#include "shelfdatabase.h"
#include "base/files.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>
#include "shelfscanner.h"

using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
void writeCbz(const std::string &path, const std::string &comicInfo = std::string())
{
    Files::createFolders(Files::parentOf(path));
    ZipWriter zip(path);
    if (!comicInfo.empty()) {
        zip.add("ComicInfo.xml", comicInfo);
    }
    zip.add("page1.txt", path);
    zip.close();
}

void writePlain(const std::string &path, const std::string &content)
{
    Files::createFolders(Files::parentOf(path));
    writeFile(path, content);
}
}

std::unique_ptr<Files::TemporaryFolder> m_dir;
std::unique_ptr<ShelfDatabase> m_database;
std::int64_t m_shelf = 0;

std::string folder()
{
    return m_dir->filePath("share");
}

ShelfScanReport scan(int forgetAfterDays = ShelfScanner::DefaultForgetAfterDays)
{
    ShelfScanner scanner(m_database.get());
    std::optional<ShelfScanReport> finished;
    scanner.finished.connect([&finished](const ShelfScanReport &report) {
        finished = report;
    });
    scanner.scan(m_shelf, forgetAfterDays);
    WAIT_FOR(finished);
    return *finished;
}

std::optional<ShelfBook> bookAt(const std::string &path)
{
    for (const ShelfBook &book : m_database->books(m_shelf)) {
        if (book.path == path) {
            return book;
        }
    }
    return std::nullopt;
}

SETUP
{
    m_dir = std::make_unique<Files::TemporaryFolder>();
    Files::createFolders(folder());
    writeCbz(folder() + "/Naruto/Naruto - Tome 03.cbz");
    writeCbz(folder() + "/Naruto/Naruto - Tome 04.cbz");
    writeCbz(folder() + "/Divers/Bonus.cbz", "<ComicInfo><Series>Extras</Series><Number>2</Number></ComicInfo>");
    writeCbz(folder() + "/Divers/Croquis.cbz");
    writePlain(folder() + "/notes.txt", "not a book");
    m_database = std::make_unique<ShelfDatabase>(m_dir->filePath("shelves.sqlite"));
    std::string error;
    CHECK_WITH(m_database->open(&error), error);
    const auto shelf = m_database->addShelf("Share", folder(), &error);
    CHECK_WITH(shelf, error);
    m_shelf = shelf->id;
}

CLEANUP
{
    m_database.reset();
    m_dir.reset();
}

// SHAC 1, 2: books and metadata from the folder; the folder is never written.
TEST(scansTheFolder)
{
    const DateTime before = Files::modified(folder() + "/Naruto");
    const ShelfScanReport report = scan();
    CHECK(report.ok);
    EQUAL(report.added, 4);
    EQUAL(m_database->books(m_shelf).size(), 4);

    const auto naruto = bookAt("Naruto/Naruto - Tome 03.cbz");
    CHECK(naruto);
    EQUAL(naruto->metadata.series, "Naruto");
    EQUAL(naruto->metadata.number, 3.0);
    EQUAL(naruto->mediaType, "application/zip");

    // Embedded metadata wins; a file in a folder with numbers keeps the folder series.
    EQUAL(bookAt("Divers/Bonus.cbz")->metadata.series, "Extras");
    EQUAL(bookAt("Divers/Croquis.cbz")->metadata.series, "Divers");
    EQUAL(Files::modified(folder() + "/Naruto"), before);
    CHECK(!Files::exists(folder() + "/.kobold"));
}

TEST(folderWithoutNumbersHoldsOneShots)
{
    writeCbz(folder() + "/Gifts/A Present.cbz");
    writeCbz(folder() + "/Gifts/Another One.cbz");
    scan();
    CHECK(bookAt("Gifts/A Present.cbz")->metadata.series.empty());
}

// SHAC 4: a rescan reads only what changed; a renamed file keeps its id.
TEST(rescanIsIncremental)
{
    scan();
    const std::int64_t id = bookAt("Naruto/Naruto - Tome 04.cbz")->id;
    writeCbz(folder() + "/Naruto/Naruto - Tome 05.cbz");
    CHECK(Files::rename(folder() + "/Naruto/Naruto - Tome 04.cbz", folder() + "/Naruto/Naruto T04.cbz"));

    const ShelfScanReport report = scan();
    EQUAL(report.added, 1);
    EQUAL(report.moved, 1);
    EQUAL(report.updated, 0);
    EQUAL(report.unchanged, 3);
    EQUAL(bookAt("Naruto/Naruto T04.cbz")->id, id);
}

TEST(missingFilesAreMarkedThenForgotten)
{
    scan();
    CHECK(Files::remove(folder() + "/Divers/Croquis.cbz"));
    ShelfScanReport report = scan();
    EQUAL(report.missing, 1);
    CHECK(bookAt("Divers/Croquis.cbz")->missingSince.isValid());

    report = scan(0);
    EQUAL(report.forgotten, 1);
    CHECK(!bookAt("Divers/Croquis.cbz"));
}

// SHAC 8: an unmounted share changes nothing.
TEST(unavailableFolderChangesNothing)
{
    scan();
    CHECK(Files::rename(folder(), folder() + "-away"));
    const ShelfScanReport report = scan(0);
    CHECK(!report.ok);
    CHECK(report.unavailable);
    EQUAL(m_database->books(m_shelf).size(), 4);
}

TEST(shelvesAreManaged)
{
    std::string error;
    CHECK(!m_database->addShelf("Share", folder(), &error));
    CHECK(!m_database->addShelf("Other", m_dir->filePath("none"), &error));
    CHECK(m_database->renameShelf(m_shelf, "Network", &error));
    EQUAL(m_database->shelf(m_shelf)->name, "Network");
    scan();
    CHECK(m_database->removeShelf(m_shelf));
    CHECK(m_database->books(m_shelf).empty());
    CHECK(Files::exists(folder() + "/Naruto/Naruto - Tome 03.cbz"));
}

TEST_MAIN
