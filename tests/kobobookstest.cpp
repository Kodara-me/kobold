// SPDX-License-Identifier: MIT

#include "kobobooks.h"
#include "base/checksum.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/json.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>
#include <vector>
#include "kobobooksfixture.h"
#include "manifest.h"

using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
std::string digest(const std::string &path)
{
    return Checksum::sha1(readFile(path));
}

void touch(const std::string &path)
{
    Files::createFolders(Files::parentOf(path));
    writeFile(path, "book");
}

std::string valueOf(const std::string &root, const std::string &column, const std::string &contentId)
{
    return selected(root + "/.kobo/KoboReader.sqlite", formatted("SELECT %1 FROM content WHERE ContentID = ?", column), contentId);
}
}

int count(const std::string &path, const std::string &where)
{
    return int(Text::toInteger(selected(path, "SELECT COUNT(*) FROM content WHERE " + where)).value_or(-1));
}

Files::TemporaryFolder m_dir;
std::string m_root;
std::string m_backups;

const KoboBook *find(const std::vector<KoboBook> &books, const std::string &contentId)
{
    for (const KoboBook &book : books) {
        if (book.contentId == contentId) {
            return &book;
        }
    }
    return nullptr;
}

SETUP
{
    Files::removeAll(m_dir.path());
    Files::createFolders(m_dir.path());
    m_root = m_dir.filePath("KOBOeReader");
    m_backups = m_dir.filePath("backups");
    createKoboBooksDatabase(m_root);
    touch(m_root + "/kobold/A - Kobold.kepub.epub");
    touch(m_root + "/Books/Other.epub");
    Manifest manifest(m_root);
    CHECK(manifest.load());
    ManifestEntry entry;
    entry.komgaBookId = "komga-1";
    entry.path = "kobold/A - Kobold.kepub.epub";
    manifest.upsert(entry);
    CHECK(manifest.save());
}

TEST(listsMyBooksWithTheirOrigin)
{
    const std::string database = m_root + "/.kobo/KoboReader.sqlite";
    const std::string before = digest(database);
    const KoboBooks::ListResult result = KoboBooks(m_root, "N1", m_backups).list();
    CHECK_WITH(result.ok, result.errorString);
    EQUAL(result.books.size(), 4);

    const KoboBook *store = find(result.books, StoreBook);
    CHECK(store);
    EQUAL(store->origin, KoboBook::Origin::Store);
    EQUAL(store->series, "Blood and Ash");
    EQUAL(store->seriesNumber, 5.0);
    CHECK(!store->downloaded);
    EQUAL(store->id.size(), 8);

    const KoboBook *komga = find(result.books, KomgaBook);
    EQUAL(komga->origin, KoboBook::Origin::Komga);
    EQUAL(komga->readStatus, 1);
    EQUAL(komga->percentRead, 40);
    CHECK(komga->lastRead.isValid());

    EQUAL(find(result.books, KoboldFile)->origin, KoboBook::Origin::Kobold);
    EQUAL(find(result.books, KoboldFile)->path, "kobold/A - Kobold.kepub.epub");
    EQUAL(find(result.books, OtherFile)->origin, KoboBook::Origin::Other);
    // Listing never touches the device's database.
    EQUAL(digest(database), before);
}

// SPEC-KOBO-BOOKS.md §2: the Kobo's own thumbnail, where calibre's Kobo driver finds it
// (folders 80/233 computed with its Python qhash).
TEST(findsTheKoboThumbnail)
{
    const std::string database = m_root + "/.kobo/KoboReader.sqlite";
    execute(database, "ALTER TABLE content ADD COLUMN ImageId TEXT");
    execute(database, formatted("UPDATE content SET ImageId = '55555555-5555-4555-8555-555555555555' WHERE ContentID = '%1'", StoreBook));
    const std::string thumbnail = m_root + "/.kobo-images/197/228/55555555-5555-4555-8555-555555555555 - N3_LIBRARY_FULL.parsed";
    touch(thumbnail);

    const KoboBooks::ListResult result = KoboBooks(m_root, "N1", m_backups).list();
    CHECK_WITH(result.ok, result.errorString);
    EQUAL(find(result.books, StoreBook)->thumbnail, thumbnail);
    CHECK(find(result.books, KomgaBook)->thumbnail.empty());
    CHECK(KoboBooks::thumbnailPath(m_root, "other").empty());
}

// SPEC-KOBO-BOOKS.md §3.2: the series of imported sideloaded books, undoable; books the Kobo
// has not imported are left alone.
TEST(setsSeriesAndUndoes)
{
    const std::string database = m_root + "/.kobo/KoboReader.sqlite";
    KoboBooks books(m_root, "N1", m_backups);
    // A firmware without SeriesID: nothing to do.
    KoboBooks::ApplyResult result = books.setSeries({{"kobold/A - Kobold.kepub.epub", {"Astérix", 3}}});
    CHECK(result.ok);
    EQUAL(result.changed, 0);

    execute(database, "ALTER TABLE content ADD COLUMN SeriesID TEXT");
    execute(database, "ALTER TABLE content ADD COLUMN SeriesNumberFloat REAL");
    result = books.setSeries({{"kobold/A - Kobold.kepub.epub", {"Astérix", 3}},
                              {"kobold/Not imported.kepub.epub", {"Astérix", 4}}});
    CHECK_WITH(result.ok, result.errorString);
    EQUAL(result.changed, 1);
    EQUAL(result.pending, 1); // Not imported yet: grouped after the next connection.
    EQUAL(valueOf(m_root, "SeriesID", KoboldFile), "Astérix");
    EQUAL(valueOf(m_root, "SeriesNumber", KoboldFile), "3");
    EQUAL(valueOf(m_root, "SeriesNumberFloat", KoboldFile), "3.0");
    EQUAL(books.setSeries({{"kobold/A - Kobold.kepub.epub", {"Astérix", 3}}}).changed, 0);

    pause(std::chrono::milliseconds(2));
    CHECK(books.undo().ok);
    EQUAL(valueOf(m_root, "SeriesID", KoboldFile), std::string());
    EQUAL(valueOf(m_root, "Series", KoboldFile), std::string());
}

TEST(hidesAndShowsWithABackupAndUndo)
{
    KoboBooks books(m_root, "N1", m_backups);
    const KoboBooks::ApplyResult hidden =
        books.apply({{StoreBook, KoboBooks::Change::Hide}, {KomgaBook, KoboBooks::Change::Hide}, {OtherFile, KoboBooks::Change::Hide}});
    CHECK_WITH(hidden.ok, hidden.errorString);
    EQUAL(hidden.changed, 3);
    CHECK(Files::exists(hidden.backup + "/KoboReader.sqlite"));
    EQUAL(books.backups().size(), 1);

    EQUAL(valueOf(m_root, "___ExpirationStatus", StoreBook), "3");
    EQUAL(valueOf(m_root, "___ExpirationStatus", KomgaBook), "3");
    CHECK(!Files::exists(m_root + "/Books/Other.epub"));
    CHECK(Files::exists(m_root + "/.kobold/hidden/Books/Other.epub"));
    EQUAL(JsonValue::member(KoboBooks::hiddenFiles(m_root), "Books/Other.epub"), ".kobold/hidden/Books/Other.epub");

    // Hidden books are still listed, as hidden.
    const KoboBooks::ListResult listed = books.list();
    EQUAL(listed.books.size(), 4);
    CHECK(find(listed.books, StoreBook)->hidden);
    CHECK(find(listed.books, OtherFile)->hidden);
    CHECK(!find(listed.books, KoboldFile)->hidden);

    // Nothing to do changes nothing and makes no backup.
    const KoboBooks::ApplyResult again = books.apply({{StoreBook, KoboBooks::Change::Hide}});
    CHECK(again.ok);
    EQUAL(again.changed, 0);
    EQUAL(books.backups().size(), 1);

    EQUAL(books.history().size(), 3);
    pause(std::chrono::milliseconds(2)); // a distinct batch and backup folder name
    const KoboBooks::ApplyResult undone = books.undo();
    CHECK_WITH(undone.ok, undone.errorString);
    EQUAL(undone.changed, 3);
    EQUAL(valueOf(m_root, "___ExpirationStatus", StoreBook), "0");
    CHECK(Files::exists(m_root + "/Books/Other.epub"));
    CHECK(KoboBooks::hiddenFiles(m_root).empty());
    EQUAL(books.history().size(), 6);
    EQUAL(books.backups().size(), 2);
}

TEST(changesTheReadStatus)
{
    KoboBooks books(m_root, "N1", m_backups);
    const KoboBooks::ApplyResult result = books.apply({{KomgaBook, KoboBooks::Change::MarkRead}, {OtherFile, KoboBooks::Change::MarkUnread}});
    CHECK_WITH(result.ok, result.errorString);
    EQUAL(result.changed, 2);
    EQUAL(valueOf(m_root, "ReadStatus", KomgaBook), "2");
    EQUAL(valueOf(m_root, "___PercentRead", KomgaBook), "100");
    EQUAL(valueOf(m_root, "ReadStatus", OtherFile), "0");

    pause(std::chrono::milliseconds(2));
    CHECK(books.undo(result.batch).ok);
    EQUAL(valueOf(m_root, "ReadStatus", KomgaBook), "1");
    EQUAL(valueOf(m_root, "___PercentRead", KomgaBook), "40");
    EQUAL(valueOf(m_root, "ReadStatus", OtherFile), "2");
}

// SPEC-KOBO-BOOKS.md §3.1: Komga books and files are deleted with their rows, their file kept
// in the backup; store books are not. Undo brings everything back.
TEST(deletesAndUndoes)
{
    const std::string database = m_root + "/.kobo/KoboReader.sqlite";
    execute(database, "ALTER TABLE content ADD COLUMN BookID TEXT");
    execute(database, formatted("INSERT INTO content (ContentID, ContentType, BookID, ___UserID) VALUES ('%1!ch1', '9', '%1', '')", KomgaBook));
    touch(m_root + "/.kobo/kepub/" + KomgaBook);

    KoboBooks books(m_root, "N1", m_backups);
    CHECK(books.apply({{OtherFile, KoboBooks::Change::Hide}}).ok);
    pause(std::chrono::milliseconds(2));
    const KoboBooks::ApplyResult deleted =
        books.apply({{KomgaBook, KoboBooks::Change::Delete}, {OtherFile, KoboBooks::Change::Delete}, {StoreBook, KoboBooks::Change::Delete}});
    CHECK_WITH(deleted.ok, deleted.errorString);
    EQUAL(deleted.changed, 2);
    EQUAL(count(database, formatted("ContentID = '%1' OR BookID = '%1'", KomgaBook)), 0);
    EQUAL(count(database, formatted("ContentID = '%1'", OtherFile)), 0);
    EQUAL(count(database, formatted("ContentID = '%1'", StoreBook)), 1);
    CHECK(!Files::exists(m_root + "/.kobo/kepub/" + KomgaBook));
    CHECK(!Files::exists(m_root + "/.kobold/hidden/Books/Other.epub"));
    CHECK(Files::exists(deleted.backup + "/files/.kobo/kepub/" + KomgaBook));
    CHECK(KoboBooks::hiddenFiles(m_root).empty());
    EQUAL(books.list().books.size(), 2);

    pause(std::chrono::milliseconds(2));
    const KoboBooks::ApplyResult undone = books.undo();
    CHECK_WITH(undone.ok, undone.errorString);
    EQUAL(count(database, formatted("ContentID = '%1' OR BookID = '%1'", KomgaBook)), 2);
    EQUAL(count(database, formatted("ContentID = '%1'", OtherFile)), 1);
    CHECK(Files::exists(m_root + "/.kobo/kepub/" + KomgaBook));
    // A file deleted while hidden comes back shown.
    CHECK(Files::exists(m_root + "/Books/Other.epub"));
    EQUAL(books.list().books.size(), 4);
}

TEST(restoresABackupExactly)
{
    KoboBooks books(m_root, "N1", m_backups);
    const std::string database = m_root + "/.kobo/KoboReader.sqlite";
    const std::string original = digest(database);
    const KoboBooks::ApplyResult hidden = books.apply({{StoreBook, KoboBooks::Change::Hide}});
    CHECK(hidden.ok);
    CHECK(digest(database) != original);

    pause(std::chrono::milliseconds(2));
    const KoboBooks::ApplyResult restored = books.restore(hidden.backup);
    CHECK_WITH(restored.ok, restored.errorString);
    EQUAL(digest(database), original);
    // The state before restoring was backed up too.
    EQUAL(books.backups().size(), 2);
}

TEST(refusesADamagedBackup)
{
    KoboBooks books(m_root, "N1", m_backups);
    const std::string damaged = m_dir.filePath("damaged");
    Files::createFolders(damaged);
    writeFile(damaged + "/KoboReader.sqlite", "not a database");
    const std::string before = digest(m_root + "/.kobo/KoboReader.sqlite");
    CHECK(!books.restore(damaged).ok);
    EQUAL(digest(m_root + "/.kobo/KoboReader.sqlite"), before);
}

TEST(prunesOldBackupsButKeepsFive)
{
    KoboBooks books(m_root, "N1", m_backups);
    const DateTime old = DateTime::now().plusDays(-200);
    for (int i = 0; i < 7; ++i) {
        Files::createFolders(m_backups + "/N1/" + DateTime::fromMilliseconds(old.milliseconds() + i * 1000).toStamp());
    }
    books.prune();
    EQUAL(books.backups().size(), 5);
}

TEST_MAIN
