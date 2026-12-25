// SPDX-License-Identifier: MIT

#include "kobostorage.h"
#include "base/files.h"
#include "kobobooks.h"
#include "kobobooksfixture.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <chrono>
#include <filesystem>
#include <string>

using namespace Kobold;
using namespace Kobold::Testing;

// SPEC-KOBO-BOOKS.md §5.1: a Kobo can show old parts of its database after it changed it.
namespace
{
constexpr std::size_t PageSize = 4096;
const std::string Serial = "N428000000001";

std::unique_ptr<Files::TemporaryFolder> m_dir;
std::string m_root;
std::string m_database;
int m_rereads = 0;

// The Kobo writes its library while it is away, and minutes pass.
void koboWrites(const std::string &content)
{
    const auto before = std::filesystem::last_write_time(m_database);
    writeFile(m_database, content);
    std::filesystem::last_write_time(m_database, before + std::chrono::seconds(100));
}

// What the Kobo holds after it imported books, from a copy of its database.
std::string afterAnImport()
{
    const std::string path = m_dir->filePath("import.sqlite");
    writeFile(path, readFile(m_database));
    for (int i = 0; i < 40; ++i) {
        execute(path, formatted("INSERT INTO content VALUES ('file:///mnt/onboard/kobold/%1.epub', '6', '%2', '', NULL, NULL, 'true', 0, 0, NULL, 0, '')", i, std::string(900, 'x')));
    }
    return readFile(path);
}

// The first pages as the computer read them before, the others new.
std::string mixed(const std::string &before, const std::string &after)
{
    return before + after.substr(before.size());
}

bool prepare(std::string *error, const std::string &shownAfterwards = {})
{
    return KoboStorage::prepare(m_root, error, [&](const std::string &root) {
        ++m_rereads;
        EQUAL(root, m_root);
        if (!shownAfterwards.empty()) {
            const auto time = std::filesystem::last_write_time(m_database);
            writeFile(m_database, shownAfterwards);
            std::filesystem::last_write_time(m_database, time);
        }
    });
}
}

SETUP
{
    Files::removeAll(Files::dataFolder() + "/kobold");
    m_dir = std::make_unique<Files::TemporaryFolder>();
    m_root = m_dir->filePath("KOBOeReader");
    m_database = m_root + "/.kobo/KoboReader.sqlite";
    m_rereads = 0;
    createKoboBooksDatabase(m_root);
    writeFile(m_root + "/.kobo/version", Serial + ",4.9.77,4.38.21908,4.9.77,4.9.77,00000000-0000-0000-0000-000000000390\n");
}

TEST(readsAgainOnlyWhatTheKoboChanged)
{
    std::string error;
    CHECK(KoboStorage::needsReread(m_root));
    CHECK(prepare(&error));
    CHECK(prepare(&error));
    EQUAL(m_rereads, 1);
    koboWrites(afterAnImport());
    CHECK(KoboStorage::needsReread(m_root));
    CHECK_WITH(prepare(&error), error);
    EQUAL(m_rereads, 2);
    CHECK(!KoboStorage::needsReread(m_root));
}

TEST(findsTheRealDatabaseBehindAnOldView)
{
    std::string error;
    CHECK(prepare(&error));
    const std::string before = readFile(m_database);
    const std::string after = afterAnImport();
    CHECK(after.size() > before.size() + PageSize);
    koboWrites(mixed(before, after));
    CHECK_WITH(prepare(&error, after), error);
    CHECK(readFile(m_database) == after);
}

TEST(refusesAViewThatStaysOld)
{
    std::string error;
    CHECK(prepare(&error));
    const std::string before = readFile(m_database);
    koboWrites(mixed(before, afterAnImport()));
    CHECK(!prepare(&error));
    CHECK_WITH(error.find("turn it off completely") != std::string::npos, error);
    // Asked again: still refused, and still not known.
    CHECK(!prepare(&error));
    EQUAL(m_rereads, 3);

    // Written since, but nothing new is shown.
    koboWrites(before);
    CHECK(!prepare(&error));
}

// Summer time or a journey is not a change.
TEST(acceptsAnotherTimeZone)
{
    std::string error;
    CHECK(prepare(&error));
    std::filesystem::last_write_time(m_database, std::filesystem::last_write_time(m_database) + std::chrono::hours(1));
    CHECK(prepare(&error));
    EQUAL(m_rereads, 1);
}

TEST(neverWritesFromAnOldView)
{
    std::string error;
    CHECK(prepare(&error));
    const std::string shown = mixed(readFile(m_database), afterAnImport());
    koboWrites(shown);
    KoboBooks books(m_root, Serial, m_dir->filePath("backups"));
    const KoboBooks::ApplyResult result = books.setSeries({{"kobold/A - Kobold.kepub.epub", KoboBooks::Series{"Series", 1}}});
    CHECK(!result.ok);
    CHECK_WITH(result.errorString.find("turn it off completely") != std::string::npos, result.errorString);
    CHECK(!books.list().ok);
    CHECK(books.backup(&error).empty());
    CHECK(books.backups().empty());
    CHECK(readFile(m_database) == shown);
}

TEST(leavesNoFileBesideTheDatabase)
{
    execute(m_database, "PRAGMA journal_mode = WAL");
    execute(m_database, "ALTER TABLE content ADD COLUMN SeriesID TEXT");
    KoboBooks books(m_root, Serial, m_dir->filePath("backups"));
    const KoboBooks::ApplyResult result = books.setSeries({{"kobold/A - Kobold.kepub.epub", KoboBooks::Series{"Series", 1}}});
    CHECK_WITH(result.ok, result.errorString);
    EQUAL(result.changed, 1);
    CHECK(!Files::exists(m_database + "-wal"));
    CHECK(!Files::exists(m_database + "-shm"));
    // Its own change is known: nothing to read again.
    CHECK(!KoboStorage::needsReread(m_root));
}

TEST_MAIN
