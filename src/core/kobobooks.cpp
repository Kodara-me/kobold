// SPDX-License-Identifier: MIT

#include "kobobooks.h"
#include "base/database.h"
#include "base/checksum.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/text.h"

#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>
#include "jsonfile.h"
#include "kobodatabase.h"
#include "kobostorage.h"
#include "manifest.h"
#include "parental.h"


namespace Kobold
{

namespace
{
constexpr int HiddenExpirationStatus = 3;
constexpr int KeepBackupsDays = 90;
constexpr int KeepBackupsAtLeast = 5;
const std::string HiddenFolder = ".kobold/hidden/";
const std::string KepubFolder = ".kobo/kepub/";

// Rows of a book, by table and column; tables or columns this firmware lacks are skipped.
const std::vector<std::pair<std::string, std::string>> BookRows{{"content", "ContentID"},
                                                  {"content", "BookID"},
                                                  {"volume_shortcovers", "volumeId"},
                                                  {"ShelfContent", "ContentId"},
                                                  {"content_keys", "volumeId"},
                                                  {"Bookmark", "VolumeID"}};

bool hasColumn(Database &database, const std::string &table, const std::string &column)
{
    Query query(database, formatted("PRAGMA table_info(\"%1\")", table));
    while (query.next()) {
        if (Text::compareIgnoringCase(query.text(1), column) == 0) {
            return true;
        }
    }
    return false;
}

// Moves a file, also across file systems (the Kobo and the computer).
bool moveAcross(const std::string &from, const std::string &to)
{
    Files::createFolders(Files::parentOf(to));
    Files::remove(to);
    if (Files::rename(from, to)) {
        return true;
    }
    return Files::copy(from, to) && Files::remove(from);
}

struct SavedRow {
    std::string table;
    StringList columns;
    std::vector<SqlValue> values;
};

// The rows of a book in a backup, to put them back.
std::vector<SavedRow> savedRows(const std::string &backupDatabase, const std::string &contentId)
{
    std::vector<SavedRow> rows;
    Database database;
    if (!database.open(backupDatabase, Database::Mode::ReadOnly)) {
        return rows;
    }
    for (const auto &[table, column] : BookRows) {
        if (!hasColumn(database, table, column)) {
            continue;
        }
        Query query(database, formatted("SELECT * FROM \"%1\" WHERE \"%2\" = ?", table, column));
        query.bind(contentId);
        while (query.next()) {
            SavedRow row{table, {}, {}};
            for (int i = 0; i < query.columnCount(); ++i) {
                row.columns.push_back(query.columnName(i));
                row.values.push_back(query.value(i));
            }
            rows.push_back(row);
        }
    }
    return rows;
}
const StringList DatabaseFiles{"KoboReader.sqlite", "KoboReader.sqlite-wal", "KoboReader.sqlite-shm"};

// A UUID, as the store gives its books; Komga's ids are something else.
bool isStoreId(const std::string &contentId)
{
    if (contentId.size() != 36) {
        return false;
    }
    for (std::size_t i = 0; i < contentId.size(); ++i) {
        const char character = contentId[i];
        const bool isDash = i == 8 || i == 13 || i == 18 || i == 23;
        if (isDash ? character != '-' : !((character >= '0' && character <= '9') || (character >= 'a' && character <= 'f'))) {
            return false;
        }
    }
    return true;
}

// The parts of a recorded series: its name, the number and the id.
constexpr char PartSeparator = 0x1f;

// The index lists each hidden file once.
void forgetHidden(Json &hidden, const std::string &path)
{
    Json kept = Json::array();
    for (const Json &value : hidden) {
        if (JsonValue::text(value, "path") != path) {
            kept.push_back(value);
        }
    }
    hidden = std::move(kept);
}

std::string shortId(const std::string &contentId)
{
    return Checksum::sha1(contentId).substr(0, 8);
}

bool integrityOk(const std::string &path)
{
    Database database;
    if (!database.open(path, Database::Mode::ReadOnly)) {
        return false;
    }
    Query query(database, "PRAGMA integrity_check");
    return query.next() && query.text(0) == "ok";
}

bool copyDatabase(const std::string &fromFolder, const std::string &toFolder, std::string *errorString)
{
    Files::createFolders(toFolder);
    for (const std::string &name : DatabaseFiles) {
        const std::string source = Files::joined(fromFolder, name);
        const std::string target = Files::joined(toFolder, name);
        Files::remove(target);
        if (Files::exists(source) && !Files::copy(source, target)) {
            *errorString = i18n("cannot copy %1", source);
            return false;
        }
    }
    return true;
}

Json readArray(const std::string &path)
{
    const JsonFileReadResult result = readJsonObjectFile(path);
    return JsonValue::array(result.object, "entries");
}

bool writeArray(const std::string &path, const Json &array, std::string *errorString)
{
    return writeJsonObjectFile(path, Json::object({{"version", 1}, {"entries", array}}), errorString);
}

KoboBookHistoryEntry entryFrom(const Json &object)
{
    return KoboBookHistoryEntry{JsonValue::text(object, "batch"),
                                DateTime::fromIso(JsonValue::text(object, "date")),
                                JsonValue::text(object, "contentId"),
                                JsonValue::text(object, "title"),
                                JsonValue::text(object, "field"),
                                JsonValue::text(object, "before"),
                                JsonValue::text(object, "after"),
                                JsonValue::text(object, "undoes")};
}

Json entryTo(const KoboBookHistoryEntry &entry)
{
    return Json::object({{"batch", entry.batch},
                       {"date", entry.date.toIso()},
                       {"contentId", entry.contentId},
                       {"title", entry.title},
                       {"field", entry.field},
                       {"before", entry.before},
                       {"after", entry.after},
                       {"undoes", entry.undoes}});
}
}

bool KoboBooksAdultFilter::hides(const KoboBook &book) const
{
    if (!active) {
        return false;
    }
    if (unknown) {
        return book.origin == KoboBook::Origin::Komga || book.origin == KoboBook::Origin::Kobold;
    }
    if (!book.series.empty() && contains(titles, foldForComparison(book.series))) {
        return true;
    }
    // Files without series metadata: their name or title usually carries the series.
    const std::string text = foldForComparison(book.title + ' ' + book.path);
    for (const std::string &title : titles) {
        if (title.size() >= 4 && contains(text, title)) {
            return true;
        }
    }
    return false;
}

KoboBooks::KoboBooks(const std::string &deviceRoot, const std::string &serial, const std::string &backupsRoot)
    : m_deviceRoot(deviceRoot)
    , m_serial(serial)
    , m_backupsRoot(backupsRoot)
{
}

std::string KoboBooks::defaultBackupsRoot()
{
    return Files::dataFolder() + "/kobold" + "/backups";
}

std::map<std::string, std::string> KoboBooks::hiddenFiles(const std::string &deviceRoot)
{
    std::map<std::string, std::string> files;
    for (const Json &value : readArray(Files::joined(deviceRoot, ".kobold/hidden.json"))) {
        const std::string path = JsonValue::text(JsonValue::asObject(value), "path");
        if (!path.empty()) {
            files.insert_or_assign(path, HiddenFolder + path);
        }
    }
    return files;
}

std::string KoboBooks::thumbnailPath(const std::string &deviceRoot, const std::string &imageId)
{
    if (imageId.empty()) {
        return {};
    }
    // Qt 3's qHash, which the Kobo's firmware uses to spread its images.
    std::uint32_t hash = 0;
    for (const char byte : imageId) {
        hash = (hash << 4) + std::uint8_t(byte);
        hash ^= (hash & 0xf0000000u) >> 23;
        hash &= 0x0fffffffu;
    }
    const std::string folder = Files::joined(deviceRoot, formatted(".kobo-images/%1/%2", hash & 0xffu, (hash & 0xff00u) >> 8));
    for (const char *kind : {"N3_LIBRARY_GRID", "N3_LIBRARY_FULL", "N3_FULL"}) {
        const std::string path = Files::joined(folder, formatted("%1 - %2.parsed", imageId, kind));
        if (Files::exists(path)) {
            return path;
        }
    }
    return {};
}

std::string KoboBooks::databasePath() const
{
    return Files::joined(m_deviceRoot, ".kobo/KoboReader.sqlite");
}

std::string KoboBooks::serialFolder() const
{
    return Files::joined(m_backupsRoot, m_serial);
}

std::string KoboBooks::historyPath() const
{
    return Files::joined(serialFolder(), "history.json");
}

std::string KoboBooks::hiddenIndexPath() const
{
    return Files::joined(m_deviceRoot, ".kobold/hidden.json");
}

KoboBooks::ListResult KoboBooks::list() const
{
    ListResult result;
    Files::TemporaryFolder work;
    std::string error;
    if (!KoboStorage::copyDatabase(m_deviceRoot, work.path(), &error)) {
        result.errorString = error;
        return result;
    }
    Database database;
    if (!database.open(work.filePath("KoboReader.sqlite"), Database::Mode::ReadOnly)) {
        result.errorString = i18n("cannot open the Kobo database: %1", database.lastError());
        return result;
    }

    std::set<std::string> koboldPaths;
    Manifest manifest(m_deviceRoot);
    if (manifest.load()) {
        for (const ManifestEntry &entry : manifest.entries()) {
            koboldPaths.insert(Text::caseFolded(entry.path));
        }
    }

    std::string userId;
    if (Query user(database, "SELECT UserID FROM user"); user.next()) {
        userId = user.text(0);
    }
    // Firmwares without the column have no thumbnails to show.
    const std::string imageColumn = hasColumn(database, "content", "ImageId") ? "ImageId" : "''";
    Query query(database,
                "SELECT ContentID, Title, Attribution, Series, SeriesNumber, IsDownloaded, ReadStatus, ___PercentRead, DateLastRead, "
                "___ExpirationStatus, ___UserID, "
                    + imageColumn + " FROM content WHERE ContentType = 6");
    std::map<std::string, KoboBook> movedAway;
    while (query.next()) {
        KoboBook book;
        book.contentId = query.text(0);
        book.id = shortId(book.contentId);
        book.title = query.text(1);
        book.authors = query.text(2);
        book.series = query.text(3);
        book.seriesNumber = Text::toDouble(query.text(4)).value_or(-1);
        book.readStatus = int(query.integer(6));
        book.percentRead = int(query.integer(7));
        book.lastRead = KoboDatabase::parseDate(query.text(8));
        book.thumbnail = thumbnailPath(m_deviceRoot, query.text(11));
        if (book.contentId.starts_with(KoboDatabase::SideloadedPrefix)) {
            book.path = book.contentId.substr(KoboDatabase::SideloadedPrefix.size());
            book.downloaded = true;
            book.origin = contains(koboldPaths, Text::caseFolded(book.path)) ? KoboBook::Origin::Kobold : KoboBook::Origin::Other;
            // A file moved away for hiding keeps its row until the Kobo rescans: skip it here,
            // it is listed from the hidden index below.
            if (!Files::exists(Files::joined(m_deviceRoot, book.path))) {
                movedAway.insert_or_assign(book.contentId, book);
                continue;
            }
        } else {
            // Entries of another account (or "removed") are not the reader's library.
            const std::string owner = query.text(10);
            if (!userId.empty() && owner != userId) {
                continue;
            }
            book.downloaded = query.text(5) == "true";
            book.origin = isStoreId(book.contentId) ? KoboBook::Origin::Store : KoboBook::Origin::Komga;
            book.hidden = int(query.integer(9)) == HiddenExpirationStatus;
        }
        result.books.push_back(book);
    }
    if (query.failed()) {
        result.books.clear();
        result.errorString = i18n("cannot read the Kobo database: %1", database.lastError());
        return result;
    }

    // Hidden files (SPEC-KOBO-BOOKS.md §3).
    const Json hidden = readArray(hiddenIndexPath());
    for (const Json &value : hidden) {
        const Json object = JsonValue::asObject(value);
        const std::string contentId = JsonValue::text(object, "contentId");
        // The row stays until the Kobo rescans; without it, the index has the title.
        KoboBook book = valueOf(movedAway, contentId);
        book.contentId = contentId;
        book.id = shortId(book.contentId);
        if (book.title.empty()) {
            book.title = JsonValue::text(object, "title");
        }
        book.path = JsonValue::text(object, "path");
        if (!Files::exists(Files::joined(m_deviceRoot, HiddenFolder + book.path))) {
            continue;
        }
        book.origin = contains(koboldPaths, Text::caseFolded(book.path)) ? KoboBook::Origin::Kobold : KoboBook::Origin::Other;
        book.downloaded = true;
        book.hidden = true;
        result.books.push_back(book);
    }
    result.ok = true;
    return result;
}

std::string KoboBooks::backup(std::string *errorString) const
{
    if (!Files::exists(databasePath())) {
        *errorString = i18n("%1 not found", databasePath());
        return {};
    }
    const std::string folder = Files::joined(serialFolder(), DateTime::now().toStamp());
    if (!KoboStorage::copyDatabase(m_deviceRoot, folder, errorString)) {
        return {};
    }
    if (!integrityOk(Files::joined(folder, "KoboReader.sqlite"))) {
        Files::removeAll(folder);
        *errorString = i18n("the backup of the Kobo database failed its integrity check; nothing was changed");
        return {};
    }
    return folder;
}

std::vector<KoboBackup> KoboBooks::backups() const
{
    std::vector<KoboBackup> list;
    StringList names = Files::entries(serialFolder(), {.files = false, .folders = true, .hidden = false});
    std::reverse(names.begin(), names.end());
    for (const std::string &name : names) {
        const DateTime date = DateTime::fromStamp(name);
        if (date.isValid()) {
            list.push_back(KoboBackup{Files::absolute(Files::joined(serialFolder(), name)), date});
        }
    }
    return list;
}

void KoboBooks::prune() const
{
    const std::vector<KoboBackup> list = backups();
    const DateTime limit = DateTime::now().plusDays(-KeepBackupsDays);
    for (std::size_t i = KeepBackupsAtLeast; i < list.size(); ++i) {
        if (list.at(i).date < limit) {
            Files::removeAll(list.at(i).path);
        }
    }
}

std::vector<KoboBookHistoryEntry> KoboBooks::history() const
{
    std::vector<KoboBookHistoryEntry> entries;
    for (const Json &value : readArray(historyPath())) {
        entries.push_back(entryFrom(JsonValue::asObject(value)));
    }
    return entries;
}

bool KoboBooks::appendHistory(const std::vector<KoboBookHistoryEntry> &entries, std::string *errorString) const
{
    Json array = readArray(historyPath());
    for (const KoboBookHistoryEntry &entry : entries) {
        array.push_back(entryTo(entry));
    }
    return writeArray(historyPath(), array, errorString);
}

KoboBooks::ApplyResult KoboBooks::apply(const std::vector<std::pair<std::string, Change>> &changes)
{
    ApplyResult result;
    const ListResult current = list();
    if (!current.ok) {
        result.errorString = current.errorString;
        return result;
    }
    std::map<std::string, KoboBook> byContent;
    for (const KoboBook &book : current.books) {
        byContent.insert_or_assign(book.contentId, book);
    }
    // The previous visibility of a store book, from the history, to show it again exactly.
    std::map<std::string, std::string> previousVisibility;
    for (const KoboBookHistoryEntry &entry : history()) {
        if (entry.field == "visibility" && entry.after == std::to_string(HiddenExpirationStatus)) {
            previousVisibility.insert_or_assign(entry.contentId, entry.before);
        }
    }

    const std::string batch = DateTime::now().toStamp();
    std::vector<KoboBookHistoryEntry> entries;
    for (const auto &[contentId, change] : changes) {
        const auto it = byContent.find(contentId);
        if (it == byContent.cend()) {
            continue;
        }
        const KoboBook &book = it->second;
        KoboBookHistoryEntry entry{batch, DateTime::now(), contentId, book.title, {}, {}, {}, {}};
        switch (change) {
        case Change::Hide:
        case Change::Show: {
            const bool hide = change == Change::Hide;
            if (book.hidden == hide) {
                continue;
            }
            if (book.isFile()) {
                entry.field = "file";
                entry.before = hide ? book.path : HiddenFolder + book.path;
                entry.after = hide ? HiddenFolder + book.path : book.path;
            } else {
                entry.field = "visibility";
                entry.before = hide ? "0" : std::to_string(HiddenExpirationStatus);
                entry.after = hide ? std::to_string(HiddenExpirationStatus) : valueOf(previousVisibility, contentId, "0");
            }
            break;
        }
        case Change::Delete: {
            if (book.origin == KoboBook::Origin::Store) {
                continue;
            }
            std::string file;
            if (book.isFile()) {
                file = book.hidden ? HiddenFolder + book.path : book.path;
            } else if (Files::exists(Files::joined(m_deviceRoot, KepubFolder + contentId))) {
                // Komga's downloads sit where the store's do.
                file = KepubFolder + contentId;
            }
            entry.field = "deleted";
            entry.before = "present:" + file;
            entry.after = "deleted:";
            break;
        }
        case Change::MarkRead:
        case Change::MarkUnread: {
            const bool read = change == Change::MarkRead;
            if (book.isFile() == false && book.hidden) {
                continue;
            }
            entry.field = "readStatus";
            entry.before = formatted("%1/%2", book.readStatus, book.percentRead);
            entry.after = read ? "2/100" : "0/0";
            if (entry.before == entry.after) {
                continue;
            }
            break;
        }
        }
        entries.push_back(entry);
    }
    return write(entries, batch, false);
}

namespace
{
// How many rows of a table concern a book; zero when the table or the column does not exist.
std::int64_t countRows(Database &database, const std::string &table, const std::string &column, const std::string &value)
{
    Query query(database, formatted("SELECT COUNT(*) FROM \"%1\" WHERE \"%2\" = ?", table, column));
    query.bind(value);
    return query.next() ? query.integer(0) : 0;
}
}

KoboBooks::ApplyResult KoboBooks::refreshChanged(const StringList &paths)
{
    ApplyResult result;
    std::vector<KoboBookHistoryEntry> entries;
    const std::string batch = DateTime::now().toStamp();
    {
        Files::TemporaryFolder work;
        if (!KoboStorage::copyDatabase(m_deviceRoot, work.path(), &result.errorString)) {
            return result;
        }
        Database database;
        if (!database.open(work.filePath("KoboReader.sqlite"), Database::Mode::ReadOnly)) {
            result.errorString = i18n("cannot open the Kobo database: %1", database.lastError());
            return result;
        }
        if (!hasColumn(database, "content", "___FileSize")) {
            result.ok = true;
            return result;
        }
        Query query(database, "SELECT Title, ___FileSize, ReadStatus, ___PercentRead FROM content WHERE ContentID = ? AND ContentType = 6");
        for (const std::string &path : paths) {
            const std::string file = Files::joined(m_deviceRoot, path);
            if (!Files::exists(file)) {
                continue;
            }
            const std::string contentId = std::string(KoboDatabase::SideloadedPrefix) + path;
            query.reset();
            query.bind(contentId);
            if (!query.next()) {
                continue; // Not imported by the Kobo yet: it will use the file as it is.
            }
            const std::int64_t recorded = query.integer(1);
            if (recorded == Files::size(file)) {
                continue;
            }
            const std::string title = query.text(0);
            const bool started = int(query.integer(2)) != 0 || int(query.integer(3)) > 0 || countRows(database, "Bookmark", "VolumeID", contentId) > 0
                || countRows(database, "ShelfContent", "ContentID", contentId) > 0;
            if (started) {
                entries.push_back(KoboBookHistoryEntry{batch, DateTime::now(), contentId, title, "fileSize", std::to_string(recorded), std::to_string(Files::size(file)), {}});
            } else {
                entries.push_back(KoboBookHistoryEntry{batch, DateTime::now(), contentId, title, "reimport", "present:", "deleted:", {}});
            }
        }
    }
    return write(entries, batch, false);
}

KoboBooks::ApplyResult KoboBooks::setSeries(const std::map<std::string, Series> &series)
{
    ApplyResult result;
    std::vector<KoboBookHistoryEntry> entries;
    int pending = 0;
    const std::string batch = DateTime::now().toStamp();
    {
        Files::TemporaryFolder work;
        if (!KoboStorage::copyDatabase(m_deviceRoot, work.path(), &result.errorString)) {
            return result;
        }
        Database database;
        if (!database.open(work.filePath("KoboReader.sqlite"), Database::Mode::ReadOnly)) {
            result.errorString = i18n("cannot open the Kobo database: %1", database.lastError());
            return result;
        }
        // An older firmware without these columns cannot group: nothing to do.
        if (!hasColumn(database, "content", "SeriesID")) {
            result.ok = true;
            return result;
        }
        Query query(database, "SELECT Title, Series, SeriesNumber, SeriesID FROM content WHERE ContentID = ? AND ContentType = 6");
        for (const auto &[path, wanted] : series) {
            if (Text::trimmed(wanted.name).empty()) {
                continue;
            }
            const std::string contentId = std::string(KoboDatabase::SideloadedPrefix) + path;
            query.reset();
            query.bind(contentId);
            if (!query.next()) {
                ++pending; // Not imported by the Kobo yet.
                continue;
            }
            const std::string before = Text::join(StringList{query.text(1), query.text(2), query.text(3)}, std::string(1, PartSeparator));
            const std::string after = Text::join(StringList{Text::trimmed(wanted.name), Text::fromDouble(wanted.number), Text::trimmed(wanted.name)}, std::string(1, PartSeparator));
            if (before != after) {
                entries.push_back(KoboBookHistoryEntry{batch, DateTime::now(), contentId, query.text(0), "series", before, after, {}});
            }
        }
    }
    ApplyResult written = write(entries, batch, false);
    written.pending = pending;
    return written;
}

std::map<std::string, KoboBooks::Series> KoboBooks::manifestSeries(const std::string &deviceRoot)
{
    std::map<std::string, Series> series;
    Manifest manifest(deviceRoot);
    if (!manifest.load()) {
        return series;
    }
    for (const ManifestEntry &entry : manifest.entries()) {
        if (!entry.series.empty()) {
            series.insert_or_assign(entry.path, Series{entry.series, entry.seriesNumber});
        }
    }
    return series;
}

bool KoboBooks::isUndone(const std::string &batch) const
{
    const std::vector<KoboBookHistoryEntry> all = history();
    return std::any_of(all.cbegin(), all.cend(), [&batch](const KoboBookHistoryEntry &entry) {
        return entry.undoes == batch;
    });
}

std::string KoboBooks::lastUndoableBatch() const
{
    const std::vector<KoboBookHistoryEntry> all = history();
    std::set<std::string> undone;
    for (const KoboBookHistoryEntry &entry : all) {
        if (!entry.undoes.empty()) {
            undone.insert(entry.undoes);
        }
    }
    for (auto it = all.crbegin(); it != all.crend(); ++it) {
        if (it->undoes.empty() && !contains(undone, it->batch)) {
            return it->batch;
        }
    }
    return {};
}

KoboBooks::ApplyResult KoboBooks::undo(const std::string &batch)
{
    const std::vector<KoboBookHistoryEntry> all = history();
    const std::string target = batch.empty() ? lastUndoableBatch() : batch;
    if (!batch.empty() && isUndone(batch)) {
        ApplyResult result;
        result.errorString = i18n("this change was already undone");
        return result;
    }
    std::vector<KoboBookHistoryEntry> entries;
    for (const KoboBookHistoryEntry &entry : all) {
        if (entry.batch == target) {
            entries.insert(entries.begin(), entry);
        }
    }
    if (entries.empty()) {
        ApplyResult result;
        result.errorString = i18n("nothing to undo");
        return result;
    }
    return write(entries, DateTime::now().toStamp(), true);
}

namespace
{
// Writes one recorded change to the row of its book.
bool writeField(Database &database, const KoboBookHistoryEntry &entry)
{
    const std::string where = " WHERE ContentID = ? AND ContentType = 6";
    if (entry.field == "visibility" || entry.field == "fileSize") {
        const std::string column = entry.field == "visibility" ? "___ExpirationStatus" : "___FileSize";
        Query query(database, "UPDATE content SET " + column + " = ?" + where);
        return query.bind(Text::toInteger(entry.after).value_or(0)).bind(entry.contentId).run();
    }
    if (entry.field == "series") {
        StringList parts = Text::split(entry.after, PartSeparator);
        parts.resize(3);
        const bool hasFloat = hasColumn(database, "content", "SeriesNumberFloat");
        Query query(database, "UPDATE content SET Series = ?, SeriesNumber = ?, SeriesID = ?" + std::string(hasFloat ? ", SeriesNumberFloat = ?" : "") + where);
        query.bind(parts[0]).bind(parts[1]).bind(parts[2]);
        if (hasFloat) {
            query.bind(Text::toDouble(parts[1]).value_or(0));
        }
        return query.bind(entry.contentId).run();
    }
    StringList parts = Text::split(entry.after, '/');
    parts.resize(2);
    Query query(database, "UPDATE content SET ReadStatus = ?, ___PercentRead = ?" + where);
    return query.bind(Text::toInteger(parts[0]).value_or(0)).bind(Text::toInteger(parts[1]).value_or(0)).bind(entry.contentId).run();
}
}

KoboBooks::ApplyResult KoboBooks::write(const std::vector<KoboBookHistoryEntry> &entries, const std::string &batch, bool reverse)
{
    ApplyResult result;
    result.batch = batch;
    if (entries.empty()) {
        result.ok = true;
        return result;
    }
    result.backup = backup(&result.errorString);
    if (result.backup.empty()) {
        return result;
    }

    std::vector<KoboBookHistoryEntry> recorded;
    std::string commitError;
    const auto restoreBackup = [this, &result](const std::string &why) {
        std::string ignored;
        copyDatabase(result.backup, Files::parentOf(databasePath()), &ignored);
        KoboStorage::remember(m_deviceRoot);
        result.errorString = why;
        result.ok = false;
    };
    {
        Database database;
        if (!database.open(databasePath(), Database::Mode::ReadWrite)) {
            result.errorString = i18n("cannot open the Kobo database: %1", database.lastError());
            return result;
        }
        database.begin();
        for (const KoboBookHistoryEntry &original : entries) {
            KoboBookHistoryEntry entry = original;
            entry.batch = batch;
            entry.date = DateTime::now();
            if (reverse) {
                std::swap(entry.before, entry.after);
                entry.undoes = original.batch;
            }
            if (entry.field == "file") {
                recorded.push_back(entry);
                continue;
            }
            if (entry.field == "deleted" || entry.field == "reimport") {
                std::string error;
                if (entry.after.starts_with("deleted:")) {
                    entry.after = "deleted:" + result.backup;
                    if (!deleteBook(database, entry.contentId, &error)) {
                        database.rollback();
                        result.errorString = error;
                        return result;
                    }
                } else {
                    // Undo: the rows come back from the backup made before the deletion.
                    const std::string backupFolder = entry.before.substr(std::string_view("deleted:").size());
                    const std::vector<SavedRow> rows = savedRows(Files::joined(backupFolder, "KoboReader.sqlite"), entry.contentId);
                    if (rows.empty()) {
                        database.rollback();
                        result.errorString = i18n("the backup of this deletion is gone; it cannot be undone");
                        return result;
                    }
                    for (const SavedRow &row : rows) {
                        StringList marks;
                        StringList columns;
                        for (const std::string &name : row.columns) {
                            columns.push_back(formatted("\"%1\"", name));
                            marks.push_back("?");
                        }
                        Query insert(database, formatted("INSERT OR REPLACE INTO \"%1\" (%2) VALUES (%3)", row.table, Text::join(columns, ","), Text::join(marks, ",")));
                        for (const SqlValue &value : row.values) {
                            insert.bind(value);
                        }
                        if (!insert.run()) {
                            result.errorString = database.lastError();
                            database.rollback();
                            return result;
                        }
                    }
                }
                recorded.push_back(entry);
                continue;
            }
            if (!writeField(database, entry)) {
                result.errorString = database.lastError();
                database.rollback();
                return result;
            }
            recorded.push_back(entry);
        }
        if (!database.commit()) {
            commitError = database.lastError();
            if (commitError.empty()) {
                commitError = i18n("the Kobo database could not be written");
            }
        }
    }
    // The connection is closed: the files can be replaced.
    if (!commitError.empty()) {
        restoreBackup(commitError);
        return result;
    }
    // Checked on a copy: opening the database of the Kobo leaves files beside it.
    KoboStorage::remember(m_deviceRoot);
    const Files::TemporaryFolder check;
    std::string checkError;
    if (!KoboStorage::copyDatabase(m_deviceRoot, check.path(), &checkError) || !integrityOk(check.filePath("KoboReader.sqlite"))) {
        restoreBackup(i18n("the Kobo database failed its integrity check after the change; the backup was put back"));
        return result;
    }

    // Files are moved after the database changed (SPEC-KOBO-BOOKS.md §3).
    Json hidden = readArray(hiddenIndexPath());
    const auto onDevice = [this](const std::string &path) {
        return Files::joined(m_deviceRoot, path);
    };
    for (const KoboBookHistoryEntry &entry : recorded) {
        if (entry.field == "deleted" || entry.field == "reimport") {
            const bool deleting = entry.after.starts_with("deleted:");
            const std::string present = (deleting ? entry.before : entry.after).substr(std::string_view("present:").size());
            const std::string backupFolder = (deleting ? entry.after : entry.before).substr(std::string_view("deleted:").size());
            if (present.empty()) {
                continue;
            }
            const std::string kept = Files::joined(backupFolder, "files/" + present);
            // A hidden file comes back where it was before being hidden.
            const std::string original = present.starts_with(HiddenFolder) ? present.substr(HiddenFolder.size()) : present;
            if (deleting ? !moveAcross(onDevice(present), kept) : !moveAcross(kept, onDevice(original))) {
                result.errorString = i18n("cannot move %1", present);
                continue;
            }
            if (present.starts_with(HiddenFolder)) {
                forgetHidden(hidden, original);
            }
            continue;
        }
        if (entry.field != "file") {
            continue;
        }
        Files::createFolders(Files::parentOf(onDevice(entry.after)));
        if (!Files::rename(onDevice(entry.before), onDevice(entry.after))) {
            result.errorString = i18n("cannot move %1", entry.before);
            continue;
        }
        const bool hiding = entry.after.starts_with(HiddenFolder);
        const std::string originalPath = hiding ? entry.before : entry.after;
        forgetHidden(hidden, originalPath);
        if (hiding) {
            hidden.push_back(Json::object({{"contentId", entry.contentId}, {"path", originalPath}, {"title", entry.title}}));
        }
    }
    std::string error;
    writeArray(hiddenIndexPath(), hidden, &error);
    if (!appendHistory(recorded, &error)) {
        result.errorString = error;
    }
    prune();
    result.changed = int(recorded.size());
    result.ok = result.errorString.empty();
    return result;
}

bool KoboBooks::deleteBook(Database &database, const std::string &contentId, std::string *errorString)
{
    for (const auto &[table, column] : BookRows) {
        if (!hasColumn(database, table, column)) {
            continue;
        }
        Query query(database, formatted("DELETE FROM \"%1\" WHERE \"%2\" = ?", table, column));
        query.bind(contentId);
        if (!query.run()) {
            *errorString = database.lastError();
            return false;
        }
    }
    return true;
}

KoboBooks::ApplyResult KoboBooks::restore(const std::string &backupPath)
{
    ApplyResult result;
    if (!integrityOk(Files::joined(backupPath, "KoboReader.sqlite"))) {
        result.errorString = i18n("this backup is damaged; nothing was changed");
        return result;
    }
    result.backup = backup(&result.errorString);
    if (result.backup.empty()) {
        return result;
    }
    if (!copyDatabase(backupPath, Files::parentOf(databasePath()), &result.errorString)) {
        return result;
    }
    // A backup without -wal/-shm files must not be mixed with the current ones.
    for (const std::string &name : DatabaseFiles) {
        if (!Files::exists(Files::joined(backupPath, name))) {
            Files::remove(Files::joined(Files::parentOf(databasePath()), name));
        }
    }
    KoboStorage::remember(m_deviceRoot);
    result.ok = true;
    return result;
}

} // namespace Kobold
