// SPDX-License-Identifier: MIT

#include "kobodatabase.h"
#include "base/checksum.h"
#include "base/containers.h"
#include "base/files.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>
#include "kobofixture.h"

using namespace Kobold;
using namespace Kobold::Testing;

static std::string makeKobo(const Files::TemporaryFolder &dir)
{
    const std::string root = dir.filePath("KOBOeReader");
    createKoboDatabase(root,
                       {
                           "('file:///mnt/onboard/kobold/A - Reading.kepub.epub', '6', 1, 47, '2026-10-16T17:53:01Z')",
                           "('file:///mnt/onboard/kobold/A - Done.pdf', '6', 2, 100, '2026-10-08T01:58:41.250')",
                           "('file:///mnt/onboard/kobold/A - Unread.kepub.epub', '6', 0, 0, NULL)",
                           // Chapters and store books are not sideloaded books.
                           "('file:///mnt/onboard/kobold/A - Reading.kepub.epub!!chapter1.xhtml', '9', 0, 0, NULL)",
                           "('0KOMGABOOK001', '6', 1, 47, '2026-10-16T17:53:01Z')",
                       });
    return root;
}

static std::string digest(const std::string &path)
{
    return Checksum::sha1(readFile(path));
}

TEST(readsSideloadedBooks)
{
    Files::TemporaryFolder dir;
    Files::TemporaryFolder work;
    const std::string root = makeKobo(dir);
    const std::string databasePath = root + "/.kobo/KoboReader.sqlite";
    const std::string before = digest(databasePath);

    const KoboDatabase::Result result = KoboDatabase::readSideloadedBooks(root, work.path());
    CHECK_WITH(result.ok, result.errorString);
    EQUAL(result.books.size(), 3);

    const auto find = [&result](const std::string &path) {
        return *std::find_if(result.books.cbegin(), result.books.cend(), [&path](const KoboReadingState &state) {
            return state.path == path;
        });
    };
    const KoboReadingState reading = find("kobold/A - Reading.kepub.epub");
    EQUAL(reading.readStatus, 1);
    EQUAL(reading.percentRead, 47);
    EQUAL(reading.lastRead, DateTime::fromIso("2026-10-16T17:53:01Z"));

    const KoboReadingState done = find("kobold/A - Done.pdf");
    EQUAL(done.readStatus, 2);
    EQUAL(done.lastRead, DateTime::fromIso("2026-10-08T01:58:41.250Z"));

    CHECK(!find("kobold/A - Unread.kepub.epub").lastRead.isValid());

    EQUAL(digest(databasePath), before);
}

TEST(missingDatabaseIsAnError)
{
    Files::TemporaryFolder dir;
    Files::TemporaryFolder work;
    const KoboDatabase::Result result = KoboDatabase::readSideloadedBooks(dir.path(), work.path());
    CHECK(!result.ok);
    CHECK(contains(result.errorString, "not found"));
}

TEST(invalidDatabaseIsAnError)
{
    Files::TemporaryFolder dir;
    Files::TemporaryFolder work;
    Files::createFolders(dir.filePath(".kobo"));
    writeFile(dir.filePath(".kobo/KoboReader.sqlite"), "not a database");

    const KoboDatabase::Result result = KoboDatabase::readSideloadedBooks(dir.path(), work.path());
    CHECK(!result.ok);
}

TEST(parsesKoboDates)
{
    const DateTime expected = DateTime::fromIso("2026-10-16T18:06:32.570Z");
    EQUAL(KoboDatabase::parseDate("2026-10-16T18:06:32.570"), expected);
    EQUAL(KoboDatabase::parseDate("2026-10-16T18:06:32.570Z"), expected);
    CHECK(!KoboDatabase::parseDate(std::string()).isValid());
    CHECK(!KoboDatabase::parseDate("0000-00-00T00:00:00.000").isValid());
}

TEST_MAIN
