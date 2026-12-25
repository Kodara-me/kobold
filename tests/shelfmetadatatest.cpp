// SPDX-License-Identifier: MIT

#include "shelfcovers.h"
#include "base/files.h"
#include "support/check.h"
#include "support/png.h"
#include "support/testfiles.h"

#include <string>
#include "shelfmetadata.h"

using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
const std::string Opf = "<?xml version=\"1.0\"?>\n"
    "<package xmlns=\"http://www.idpf.org/2007/opf\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:opf=\"http://www.idpf.org/2007/opf\" version=\"2.0\">\n"
    "  <metadata>\n"
    "    <dc:title>Le Griffon Noir</dc:title>\n"
    "    <dc:creator opf:role=\"aut\">Jane Author</dc:creator>\n"
    "    <dc:creator opf:role=\"ill\">Some Illustrator</dc:creator>\n"
    "    <dc:publisher>Pygmalion</dc:publisher>\n"
    "    <dc:language>fr</dc:language>\n"
    "    <dc:subject>Fantasy</dc:subject>\n"
    "    <dc:subject>Adventure</dc:subject>\n"
    "    <dc:description>&lt;p&gt;A &lt;b&gt;story&lt;/b&gt;.&lt;/p&gt;</dc:description>\n"
    "    <dc:date>2021-01-13T00:00:00Z</dc:date>\n"
    "    <dc:identifier opf:scheme=\"ISBN\">978-2-7564-3430-8</dc:identifier>\n"
    "    <meta name=\"calibre:series\" content=\"Les Griffons\"/>\n"
    "    <meta name=\"calibre:series_index\" content=\"2.0\"/>\n"
    "    <meta name=\"cover\" content=\"cover-img\"/>\n"
    "  </metadata>\n"
    "  <manifest>\n"
    "    <item id=\"cover-img\" href=\"images/cover.png\" media-type=\"image/png\"/>\n"
    "  </manifest>\n"
    "</package>";

const std::string ComicInfo = "<?xml version=\"1.0\"?>\n"
    "<ComicInfo>\n"
    "  <Series>Naruto</Series>\n"
    "  <Number>3</Number>\n"
    "  <Title>Le pire client</Title>\n"
    "  <Writer>Masashi Kishimoto</Writer>\n"
    "  <Genre>Action, Shonen</Genre>\n"
    "  <Tags>ninja</Tags>\n"
    "  <AgeRating>Teen</AgeRating>\n"
    "  <Year>2002</Year>\n"
    "  <Manga>YesAndRightToLeft</Manga>\n"
    "</ComicInfo>";
}

// One page with a black square; readers rebuild the missing table of its objects.
const std::string Pdf = "%PDF-1.4\n"
    "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
    "2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n"
    "3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 300] /Contents 4 0 R >>\nendobj\n"
    "4 0 obj\n<< /Length 18 >>\nstream\n50 50 100 100 re f\nendstream\nendobj\n"
    "5 0 obj\n<< /Title (Meeting Notes) >>\nendobj\n"
    "trailer\n<< /Root 1 0 R /Info 5 0 R /Size 6 >>\n%%EOF\n";

Files::TemporaryFolder m_dir;

// SHAC 3.
TEST(readsEpub)
{
    const std::string path = m_dir.filePath("griffon.epub");
    ZipWriter zip(path);
    zip.add("mimetype", "application/epub+zip");
    zip.add("META-INF/container.xml",
                  "<container><rootfiles><rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles></container>");
    zip.add("OEBPS/content.opf", Opf);
    zip.add("OEBPS/images/cover.png", png(Red));
    zip.close();

    const BookMetadata metadata = ShelfMetadata::readEmbedded(path);
    EQUAL(metadata.title, "Le Griffon Noir");
    EQUAL(metadata.authors, StringList{"Jane Author"});
    EQUAL(metadata.series, "Les Griffons");
    EQUAL(metadata.number, 2.0);
    EQUAL(metadata.publisher, "Pygmalion");
    EQUAL(metadata.genres, (StringList{"Fantasy", "Adventure"}));
    EQUAL(metadata.summary, "A story.");
    EQUAL(metadata.releaseDate, Date(2021, 1, 13));
    EQUAL(metadata.isbn, "9782756434308");

    const Image cover = ShelfMetadata::readCover(path);
    CHECK(!cover.isEmpty());
    CHECK(shows(cover, Red));
}

// Covers are cached and survive the file going away.
TEST(coversAreCached)
{
    const std::string folder = m_dir.filePath("shelf");
    Files::createFolders(folder);
    ZipWriter zip(folder + "/comic.cbz");
    zip.add("01.png", png(Yellow));
    zip.close();

    Shelf shelf{1, "S", folder, {}};
    ShelfBook book;
    book.id = 42;
    book.path = "comic.cbz";
    book.modified = Files::modified(folder + "/comic.cbz");
    ShelfCovers::forget(42);
    CHECK(!ShelfCovers::cover(book, shelf).isEmpty());
    CHECK(Files::exists(ShelfCovers::cachePath(42)));
    CHECK(Files::remove(folder + "/comic.cbz"));
    CHECK(!ShelfCovers::cover(book, shelf).isEmpty());
    ShelfCovers::forget(42);
}

TEST(readsEpub3Collections)
{
    const BookMetadata metadata = ShelfMetadata::parseOpf("<package><metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">\n"
"            <dc:title>Book</dc:title><dc:creator id=\"c1\">A</dc:creator><meta refines=\"#c1\" property=\"role\">aut</meta>\n"
"            <dc:creator id=\"c2\">B</dc:creator><meta refines=\"#c2\" property=\"role\">trl</meta>\n"
"            <meta property=\"belongs-to-collection\" id=\"s1\">Saga</meta><meta refines=\"#s1\" property=\"group-position\">4</meta>\n"
"            </metadata></package>");
    EQUAL(metadata.series, "Saga");
    EQUAL(metadata.number, 4.0);
    EQUAL(metadata.authors, StringList{"A"});
}

// SHAC 2.
TEST(readsComicInfo)
{
    const std::string path = m_dir.filePath("naruto.cbz");
    ZipWriter zip(path);
    zip.add("ComicInfo.xml", ComicInfo);
    zip.add("page10.png", png(Blue));
    zip.add("page2.png", png(Green));
    zip.close();

    const BookMetadata metadata = ShelfMetadata::readEmbedded(path);
    EQUAL(metadata.series, "Naruto");
    EQUAL(metadata.number, 3.0);
    EQUAL(metadata.authors, StringList{"Masashi Kishimoto"});
    EQUAL(metadata.genres, (StringList{"Action", "Shonen"}));
    EQUAL(metadata.ageRating, 13);
    EQUAL(metadata.readingDirection, "rtl");
    EQUAL(metadata.releaseDate, Date(2002, 1, 1));
    // Natural order: page2 before page10.
    CHECK(shows(ShelfMetadata::readCover(path), Green));
}

TEST(ageRatings)
{
    const struct {
        const char *label;
        std::string rating;
        int age;
    } rows[] = {
        {"adults", "Adults Only 18+", 18},
        {"r18", "R18+", 18},
        {"mature", "Mature 17+", 17},
        {"ma15", "MA15+", 15},
        {"teen", "Teen", 13},
        {"everyone10", "Everyone 10+", 10},
        {"everyone", "Everyone", 0},
        {"unknown", "Unknown", -1},
    };
    for (const auto &[label, rating, age] : rows) {
        currentCase() = label;
        EQUAL(ShelfMetadata::ageFromRating(rating), age);
    }
}

TEST(readsPdf)
{
    const std::string path = m_dir.filePath("notes.pdf");
    writeFile(path, Pdf);
    EQUAL(ShelfMetadata::readEmbedded(path).title, "Meeting Notes");
    CHECK(!ShelfMetadata::readCover(path).isEmpty());
}

// SHAC 2: names when the file carries nothing.
TEST(names)
{
    const struct {
        const char *label;
        std::string path;
        std::string series;
        double number;
        std::string title;
    } rows[] = {
        {"folder and tome", "Naruto/Naruto - Tome 03.cbz", "Naruto", 3.0, "Naruto - Tome 03"},
        {"vol", "Akira/Akira Vol. 2.cbr", "Akira", 2.0, "Akira Vol. 2"},
        {"hash", "Batman/Batman #12.cbz", "Batman", 12.0, "Batman #12"},
        {"t", "Asterix/Asterix_T05.cbz", "Asterix", 5.0, "Asterix T05"},
        {"root with volume", "Kaamelott - Tome 4.cbz", "Kaamelott", 4.0, "Kaamelott - Tome 4"},
        {"root one-shot", "A Gift.epub", std::string(), -1.0, "A Gift"},
        {"dots", "Some.Book.Title.epub", std::string(), -1.0, "Some Book Title"},
    };
    for (const auto &[label, path, series, number, title] : rows) {
        currentCase() = label;
        const BookMetadata metadata = ShelfMetadata::fromNames(path);
        EQUAL(metadata.series, series);
        EQUAL(metadata.title, title);
        EQUAL(metadata.number.value_or(-1.0), number);
    }
}

TEST(mergePrefersPrimary)
{
    BookMetadata embedded;
    embedded.title = "Embedded";
    BookMetadata names;
    names.title = "Name";
    names.series = "Series";
    names.number = 3;
    const BookMetadata merged = ShelfMetadata::merge(embedded, names);
    EQUAL(merged.title, "Embedded");
    EQUAL(merged.series, "Series");
    EQUAL(merged.number, 3.0);
}

TEST_MAIN
