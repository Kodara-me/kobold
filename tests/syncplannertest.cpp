// SPDX-License-Identifier: MIT

#include "syncplanner.h"
#include "base/containers.h"
#include "support/check.h"

#include <string>
#include <vector>
#include "testbooks.h"

using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
ManifestEntry entryFor(const KomgaBook &book, const std::string &path)
{
    ManifestEntry entry;
    entry.komgaBookId = book.id;
    entry.path = path;
    entry.sourceMediaType = book.mediaType;
    entry.komgaFileHash = book.fileHash;
    entry.komgaFileLastModified = book.fileLastModified;
    entry.komgaSizeBytes = book.sizeBytes;
    return entry;
}

SyncPlanInput inputWith(const std::vector<KomgaBook> &books)
{
    SyncPlanInput input;
    input.booksFolder = "kobold";
    for (const KomgaBook &book : books) {
        input.selection.push_back(book.id);
        input.books.insert_or_assign(book.id, book);
    }
    return input;
}

// Marks a book as managed and present at the given path.
void manage(SyncPlanInput &input, const KomgaBook &book, const std::string &path)
{
    input.manifestEntries.push_back(entryFor(book, path));
    input.existingPaths.insert(path);
}
}

TEST(newBookIsAdded)
{
    const KomgaBook book = makeBook("A", "Author", "Title");
    const std::vector<SyncAction> plan = planSync(inputWith({book}));
    EQUAL(plan.size(), 1);
    EQUAL(plan.front().type, SyncAction::Type::Add);
    EQUAL(plan.front().targetPath, "kobold/Author - Title.kepub.epub");
    CHECK(plan.front().needsTransfer);
    CHECK(plan.front().book);
}

// UAC 2: a kept book is neither removed nor updated; selecting it again clears the mark.
TEST(keptBooks)
{
    const KomgaBook book = makeBook("A", "Author", "Title");
    SyncPlanInput deselected = inputWith({});
    manage(deselected, book, "kobold/Author - Title.kepub.epub");
    deselected.manifestEntries.front().kept = true;
    CHECK(planSync(deselected).empty());

    // Remove Now.
    deselected.removeNow.insert("A");
    const std::vector<SyncAction> forced = planSync(deselected);
    EQUAL(forced.size(), 1);
    EQUAL(forced.front().type, SyncAction::Type::Remove);

    SyncPlanInput selectedAgain = inputWith({book});
    manage(selectedAgain, book, "kobold/Author - Title.kepub.epub");
    selectedAgain.manifestEntries.front().kept = true;
    const std::vector<SyncAction> plan = planSync(selectedAgain);
    EQUAL(plan.size(), 1);
    EQUAL(plan.front().type, SyncAction::Type::Update);
    CHECK(plan.front().clearsKept);
    CHECK(!plan.front().needsTransfer);
    EQUAL(plan.front().reason, "selected again");
}

// UAC 3: books Komga no longer has are removal candidates of their own kind.
TEST(missingFromKomga)
{
    const KomgaBook gone = makeBook("G", "Author", "Gone");
    const KomgaBook old = makeBook("O", "Author", "Old");
    SyncPlanInput input = inputWith({});
    input.selection = {"G"};
    input.unavailable["G"] = "not found in Komga";
    input.missingFromKomga = {"G", "O"};
    manage(input, gone, "kobold/Author - Gone.kepub.epub");
    manage(input, old, "kobold/Author - Old.kepub.epub");

    const std::vector<SyncAction> plan = planSync(input);
    EQUAL(plan.size(), 2);
    for (const SyncAction &action : plan) {
        EQUAL(action.type, SyncAction::Type::Remove);
        CHECK(action.missingFromKomga);
        EQUAL(action.stillSelected, action.bookId == "G");
    }
}

// KAC 10: on a Komga-synced Kobo, EPUB books are Komga's; PDF stays with Kobold.
TEST(komgaTakesEpubBooks)
{
    const KomgaBook newEpub = makeBook("A", "Author", "New");
    const KomgaBook oldEpub = makeBook("B", "Author", "Old");
    const KomgaBook pdf = makeBook("C", "Author", "Paper", "application/pdf");
    SyncPlanInput input = inputWith({newEpub, oldEpub, pdf});
    manage(input, oldEpub, "kobold/Author - Old.kepub.epub");
    input.epubSyncedByKomga = true;

    const std::vector<SyncAction> plan = planSync(input);
    EQUAL(plan.size(), 3);
    EQUAL(plan.at(0).type, SyncAction::Type::Remove);
    EQUAL(plan.at(0).bookId, "B");
    EQUAL(plan.at(0).reason, "now synced by Komga");
    EQUAL(plan.at(1).type, SyncAction::Type::Skip);
    EQUAL(plan.at(1).bookId, "A");
    EQUAL(plan.at(1).reason, "synced by Komga");
    EQUAL(plan.at(2).type, SyncAction::Type::Add);
    EQUAL(plan.at(2).bookId, "C");
}

TEST(upToDateBookHasNoAction)
{
    const KomgaBook book = makeBook("A", "Author", "Title");
    SyncPlanInput input = inputWith({book});
    manage(input, book, "kobold/Author - Title.kepub.epub");
    CHECK(planSync(input).empty());
}

TEST(changedHashTriggersUpdate)
{
    KomgaBook book = makeBook("A", "Author", "Title");
    SyncPlanInput input = inputWith({book});
    manage(input, book, "kobold/Author - Title.kepub.epub");
    book.fileHash = "new-hash";
    input.books.insert_or_assign(book.id, book);

    const std::vector<SyncAction> plan = planSync(input);
    EQUAL(plan.size(), 1);
    EQUAL(plan.front().type, SyncAction::Type::Update);
    CHECK(plan.front().needsTransfer);
    EQUAL(plan.front().targetPath, plan.front().currentPath);
}

TEST(changeDetectionWithoutHash)
{
    const struct {
        const char *label;
        bool changeDate;
        bool changeSize;
        bool changed;
    } rows[] = {
        {"same", false, false, false},
        {"date", true, false, true},
        {"size", false, true, true},
    };
    for (const auto &[label, changeDate, changeSize, changed] : rows) {
        currentCase() = label;
        KomgaBook book = makeBook("A", "Author", "Title");
        book.fileHash.clear();
        const ManifestEntry entry = entryFor(book, "kobold/x.kepub.epub");
        if (changeDate) {
            book.fileLastModified = DateTime::fromMilliseconds(book.fileLastModified.milliseconds() + 60000);
        }
        if (changeSize) {
            book.sizeBytes += 1;
        }
        EQUAL(isKomgaFileChanged(entry, book), changed);
    }
}

TEST(hashTakesPrecedenceOverDate)
{
    KomgaBook book = makeBook("A", "Author", "Title");
    const ManifestEntry entry = entryFor(book, "kobold/x.kepub.epub");
    book.fileLastModified = book.fileLastModified.plusDays(1);
    CHECK(!isKomgaFileChanged(entry, book));
}

TEST(missingFileTriggersUpdate)
{
    const KomgaBook book = makeBook("A", "Author", "Title");
    SyncPlanInput input = inputWith({book});
    input.manifestEntries.push_back(entryFor(book, "kobold/Author - Title.kepub.epub"));

    const std::vector<SyncAction> plan = planSync(input);
    EQUAL(plan.size(), 1);
    EQUAL(plan.front().type, SyncAction::Type::Update);
    CHECK(plan.front().needsTransfer);
    EQUAL(plan.front().reason, "file missing on the device");
}

TEST(renamedTitleTriggersRenameOnly)
{
    KomgaBook book = makeBook("A", "Author", "Old Title");
    SyncPlanInput input = inputWith({book});
    manage(input, book, "kobold/Author - Old Title.kepub.epub");
    book.title = "New Title";
    input.books.insert_or_assign(book.id, book);

    const std::vector<SyncAction> plan = planSync(input);
    EQUAL(plan.size(), 1);
    EQUAL(plan.front().type, SyncAction::Type::Update);
    CHECK(!plan.front().needsTransfer);
    EQUAL(plan.front().currentPath, "kobold/Author - Old Title.kepub.epub");
    EQUAL(plan.front().targetPath, "kobold/Author - New Title.kepub.epub");
}

TEST(changedBooksFolderMovesFiles)
{
    const KomgaBook book = makeBook("A", "Author", "Title");
    SyncPlanInput input = inputWith({book});
    manage(input, book, "old/Author - Title.kepub.epub");
    input.booksFolder = "/new/";

    const std::vector<SyncAction> plan = planSync(input);
    EQUAL(plan.size(), 1);
    CHECK(!plan.front().needsTransfer);
    EQUAL(plan.front().targetPath, "new/Author - Title.kepub.epub");
}

TEST(unsupportedFormatIsSkipped)
{
    const KomgaBook book =
        makeBook("C", "Author", "Comic", "application/x-mobipocket-ebook");
    const std::vector<SyncAction> plan = planSync(inputWith({book}));
    EQUAL(plan.size(), 1);
    EQUAL(plan.front().type, SyncAction::Type::Skip);
    CHECK(plan.front().reason.starts_with("unsupported format"));
}

TEST(notReadyIsSkipped)
{
    KomgaBook book = makeBook("A", "Author", "Title");
    book.mediaStatus = "ERROR";
    const std::vector<SyncAction> plan = planSync(inputWith({book}));
    EQUAL(plan.size(), 1);
    EQUAL(plan.front().type, SyncAction::Type::Skip);
    CHECK(contains(plan.front().reason, "ERROR"));
}

TEST(unavailableManagedBookIsSkippedNotRemoved)
{
    const KomgaBook book = makeBook("A", "Author", "Title");
    SyncPlanInput input = inputWith({book});
    manage(input, book, "kobold/Author - Title.kepub.epub");
    input.books.clear();
    input.unavailable.insert_or_assign(book.id, "not found in Komga");

    const std::vector<SyncAction> plan = planSync(input);
    EQUAL(plan.size(), 1);
    EQUAL(plan.front().type, SyncAction::Type::Skip);
    EQUAL(plan.front().reason, "not found in Komga");
}

TEST(deselectedBookIsRemovedFirst)
{
    const KomgaBook kept = makeBook("K", "Author", "New");
    const KomgaBook dropped = makeBook("D", "Author", "Old");
    SyncPlanInput input = inputWith({kept});
    manage(input, dropped, "kobold/Author - Old.kepub.epub");

    const std::vector<SyncAction> plan = planSync(input);
    EQUAL(plan.size(), 2);
    EQUAL(plan.at(0).type, SyncAction::Type::Remove);
    EQUAL(plan.at(0).bookId, "D");
    EQUAL(plan.at(0).currentPath, "kobold/Author - Old.kepub.epub");
    EQUAL(plan.at(1).type, SyncAction::Type::Add);
}

TEST(unmanagedFilesAreNeverPlannedAndNeverOverwritten)
{
    const KomgaBook book = makeBook("0ABCDEFGH", "Author", "Title");
    SyncPlanInput input = inputWith({book});
    input.existingPaths.insert("kobold/author - title.KEPUB.EPUB");
    input.existingPaths.insert("kobold/Something Else.epub");

    const std::vector<SyncAction> plan = planSync(input);
    EQUAL(plan.size(), 1);
    EQUAL(plan.front().type, SyncAction::Type::Add);
    EQUAL(plan.front().targetPath, "kobold/Author - Title [0ABCDE].kepub.epub");
}

TEST(managedBookKeepsItsNameOverNewBook)
{
    const KomgaBook managed = makeBook("ZZZ111", "Author", "Title");
    const KomgaBook fresh = makeBook("AAA222", "Author", "Title");
    SyncPlanInput input = inputWith({fresh, managed});
    manage(input, managed, "kobold/Author - Title.kepub.epub");

    const std::vector<SyncAction> plan = planSync(input);
    EQUAL(plan.size(), 1);
    EQUAL(plan.front().bookId, "AAA222");
    EQUAL(plan.front().targetPath, "kobold/Author - Title [AAA222].kepub.epub");
}

TEST(twoNewBooksWithSameNameGetDistinctPaths)
{
    const KomgaBook first = makeBook("AAA111", "Author", "Title");
    const KomgaBook second = makeBook("BBB222", "Author", "Title");
    const std::vector<SyncAction> plan = planSync(inputWith({first, second}));
    EQUAL(plan.size(), 2);
    EQUAL(plan.at(0).targetPath, "kobold/Author - Title.kepub.epub");
    EQUAL(plan.at(1).targetPath, "kobold/Author - Title [BBB222].kepub.epub");
}

TEST(removedPathCanBeReused)
{
    const KomgaBook dropped = makeBook("OLD", "Author", "Title");
    const KomgaBook fresh = makeBook("NEW", "Author", "Title");
    SyncPlanInput input = inputWith({fresh});
    manage(input, dropped, "kobold/Author - Title.kepub.epub");

    const std::vector<SyncAction> plan = planSync(input);
    EQUAL(plan.size(), 2);
    EQUAL(plan.at(1).type, SyncAction::Type::Add);
    EQUAL(plan.at(1).targetPath, "kobold/Author - Title.kepub.epub");
}

TEST(noFreeNameIsSkipped)
{
    const KomgaBook book = makeBook("0ABCDEFGH", "Author", "Title");
    SyncPlanInput input = inputWith({book});
    input.existingPaths = {
        "kobold/Author - Title.kepub.epub",
        "kobold/Author - Title [0ABCDE].kepub.epub",
        "kobold/Author - Title [0ABCDEFGH].kepub.epub",
    };
    const std::vector<SyncAction> plan = planSync(input);
    EQUAL(plan.size(), 1);
    EQUAL(plan.front().type, SyncAction::Type::Skip);
}

TEST_MAIN
