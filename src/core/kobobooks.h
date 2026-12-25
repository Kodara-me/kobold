// SPDX-License-Identifier: MIT

#pragma once

#include "base/datetime.h"
#include "base/text.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace Kobold
{

class Database;

// A book the Kobo knows (SPEC-KOBO-BOOKS.md §2).
struct KoboBook {
    enum class Origin {
        Store,
        Komga,
        Kobold,
        Other,
    };

    // Short id for the command line: the first 8 hex digits of the SHA-1 of contentId.
    std::string id;
    std::string contentId;
    std::string title;
    std::string authors;
    std::string series;
    double seriesNumber = -1;
    Origin origin = Origin::Other;
    bool downloaded = false;
    // 0 unread, 1 reading, 2 finished.
    int readStatus = 0;
    int percentRead = 0;
    DateTime lastRead;
    bool hidden = false;
    // Files only: path relative to the device root (the original path when hidden).
    std::string path;
    // The Kobo's own thumbnail of the book, absolute; empty when it has none.
    std::string thumbnail;

    bool isFile() const
    {
        return !path.empty();
    }
};

// Leaves out the books of adult series while parental control is locked (SPEC-PARENTAL.md).
// The Kobo knows no genres or ages: a book is matched by its series, or for a file by its
// title and path, against the adult series titles.
struct KoboBooksAdultFilter {
    bool active = false;
    // The adult series could not be read: every Komga and Kobold book is left out.
    bool unknown = false;
    // Adult series titles, folded (foldForComparison).
    std::set<std::string> titles;

    bool hides(const KoboBook &book) const;
};

// One recorded change (SPEC-KOBO-BOOKS.md §4).
struct KoboBookHistoryEntry {
    std::string batch;
    DateTime date;
    std::string contentId;
    std::string title;
    // "visibility", "file", "readStatus", "series" ("<name>\x1f<number>\x1f<SeriesID>") or
    // "deleted" ("present:<path on the Kobo>" and "deleted:<backup holding the rows and the file>").
    std::string field;
    std::string before;
    std::string after;
    // For an undo: the batch it reverts.
    std::string undoes;
};

struct KoboBackup {
    std::string path;
    DateTime date;
};

// Lists the books of a Kobo and changes their visibility or read status, always after a
// backup, with a history that can be undone (SPEC-KOBO-BOOKS.md). Only for a mounted Kobo that
// nothing else is using.
class KoboBooks
{
public:
    enum class Change {
        Hide,
        Show,
        MarkRead,
        MarkUnread,
        // Not for store books, which the store would bring back (SPEC-KOBO-BOOKS.md §3.1).
        Delete,
    };

    struct ListResult {
        bool ok = false;
        std::string errorString;
        std::vector<KoboBook> books;
    };

    struct ApplyResult {
        bool ok = false;
        std::string errorString;
        int changed = 0;
        // setSeries: books with a series the Kobo has not imported yet (no row in its library).
        int pending = 0;
        std::string batch;
        std::string backup;
    };

    KoboBooks(const std::string &deviceRoot, const std::string &serial, const std::string &backupsRoot = defaultBackupsRoot());

    // ~/.local/share/kobold/backups
    static std::string defaultBackupsRoot();

    ListResult list() const;
    // Backs up, then applies every change in one transaction; on error puts the backup back.
    ApplyResult apply(const std::vector<std::pair<std::string, Change>> &changes);
    // A series to give a sideloaded book (SPEC-KOBO-BOOKS.md §3.2).
    struct Series {
        std::string name;
        double number = 0;
    };
    // Sets the series of sideloaded books the Kobo already imported (path relative to the
    // root → series), so that it groups them: the Kobo groups by content.SeriesID, which it
    // leaves empty for sideloaded books. SeriesID gets the series name, as calibre's Kobo driver
    // does. Books not imported yet, or already right, are left alone; a backup comes first.
    ApplyResult setSeries(const std::map<std::string, Series> &series);
    // Books the Kobo imported from a file that was replaced since (SPEC-KOBO-BOOKS.md §3.3): the
    // firmware keeps the record it made from the old file. For each path (relative to the root) whose
    // recorded size differs from the file, a book nobody started is forgotten by the Kobo, which
    // imports it again from the new file; a book with progress, bookmarks or shelves keeps its
    // record and gets the new size. A backup comes first.
    ApplyResult refreshChanged(const StringList &paths);
    // The series Kobold's manifest on this device keeps for its books, by path; read offline.
    static std::map<std::string, Series> manifestSeries(const std::string &deviceRoot);
    // Reverts a batch from the history (the latest not undone yet when empty), after a backup.
    ApplyResult undo(const std::string &batch = std::string());
    std::vector<KoboBookHistoryEntry> history() const;
    // The batch undo() reverts by default; empty when there is none.
    std::string lastUndoableBatch() const;
    bool isUndone(const std::string &batch) const;

    // Copies the database (and its -wal/-shm files) and checks the copy. Returns the folder.
    std::string backup(std::string *errorString) const;
    std::vector<KoboBackup> backups() const;
    // Backs up the current state, then puts that backup back.
    ApplyResult restore(const std::string &backupPath);
    // Keeps backups younger than 90 days, and always the five most recent.
    void prune() const;

    // Files hidden on this device: original path -> hidden path, both relative to the root.
    // The sync treats them as present, and removes the hidden copy with the book.
    static std::map<std::string, std::string> hiddenFiles(const std::string &deviceRoot);

    // Where the Kobo keeps the thumbnail of an image id (content.ImageId):
    // .kobo-images/<h & 0xff>/<(h >> 8) & 0xff>/<id> - N3_LIBRARY_GRID.parsed, h being Qt 3's
    // qHash of the id, as calibre's Kobo driver writes them. Empty when none exists.
    static std::string thumbnailPath(const std::string &deviceRoot, const std::string &imageId);

private:
    std::string databasePath() const;
    std::string serialFolder() const;
    std::string historyPath() const;
    std::string hiddenIndexPath() const;
    bool appendHistory(const std::vector<KoboBookHistoryEntry> &entries, std::string *errorString) const;
    // Deletes the book's rows; moves its file into the backup folder.
    bool deleteBook(Database &database, const std::string &contentId, std::string *errorString);
    // Applies before/after values; reverse swaps them (undo).
    ApplyResult write(const std::vector<KoboBookHistoryEntry> &entries, const std::string &batch, bool reverse);

    std::string m_deviceRoot;
    std::string m_serial;
    std::string m_backupsRoot;
};

} // namespace Kobold
