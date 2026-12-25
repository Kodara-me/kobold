// SPDX-License-Identifier: MIT

#include "syncplanner.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/text.h"

#include <map>
#include <set>
#include <string>
#include <vector>
#include "deviceidentity.h"
#include "filenaming.h"
#include "localfiles.h"
#include "shelflibrary.h"

namespace Kobold
{

namespace
{
std::string foldCase(const std::string &path)
{
    return Text::caseFolded(path);
}

class PathRegistry
{
public:
    void add(const std::string &path)
    {
        m_paths.insert(foldCase(path));
    }

    void remove(const std::string &path)
    {
        m_paths.erase(foldCase(path));
    }

    bool contains(const std::string &path) const
    {
        return Kobold::contains(m_paths, foldCase(path));
    }

private:
    std::set<std::string> m_paths;
};

std::string joinPath(const std::string &folder, const std::string &fileName)
{
    return folder.empty() ? fileName : folder + '/' + fileName;
}

// Returns the first candidate path that is free or already owned, or an empty string.
std::string choosePath(const KomgaBook &book, const std::string &folder, const PathRegistry &occupied, const std::string &ownPath)
{
    const StringList candidates = FileNaming::candidateFileNames(book);
    for (const std::string &fileName : candidates) {
        const std::string path = joinPath(folder, fileName);
        if (!ownPath.empty() && foldCase(path) == foldCase(ownPath)) {
            return ownPath;
        }
        if (!contains(occupied, path)) {
            return path;
        }
    }
    return {};
}

std::optional<std::string> skipReason(const KomgaBook &book, const SyncPlanInput &input)
{
    if (input.epubSyncedByKomga && book.mediaType == MediaTypeEpub && !LocalFiles::isLocalId(book.id)) {
        return i18n("synced by Komga");
    }
    if (!isSupportedMediaType(book.mediaType)) {
        return i18n("unsupported format (%1)", book.mediaType.empty() ? i18nc("@item unknown media type", "unknown") : book.mediaType);
    }
    if (book.mediaStatus != MediaStatusReady) {
        return i18n("not ready in Komga (status %1)", book.mediaStatus.empty() ? i18nc("@item unknown media status", "unknown") : book.mediaStatus);
    }
    if (isComicMediaType(book.mediaType) && input.comicProfile.empty()) {
        return input.comicUnavailableReason.empty() ? i18n("comics cannot be converted for this device") : input.comicUnavailableReason;
    }
    return std::nullopt;
}

SyncAction makeSkip(const std::string &bookId, const std::string &reason, const std::optional<KomgaBook> &book = std::nullopt)
{
    SyncAction action;
    action.type = SyncAction::Type::Skip;
    action.bookId = bookId;
    action.reason = reason;
    action.book = book;
    return action;
}
}

bool isKomgaFileChanged(const ManifestEntry &entry, const KomgaBook &book)
{
    if (entry.sourceMediaType != book.mediaType) {
        return true;
    }
    if (!entry.komgaFileHash.empty() && !book.fileHash.empty()) {
        return entry.komgaFileHash != book.fileHash;
    }
    return entry.komgaFileLastModified != book.fileLastModified || entry.komgaSizeBytes != book.sizeBytes;
}

std::vector<SyncAction> planSync(const SyncPlanInput &input)
{
    std::string folder = input.booksFolder;
    while (folder.starts_with('/')) {
        folder.erase(0, 1);
    }
    while (folder.ends_with('/')) {
        folder.pop_back();
    }

    std::string localFolder = input.localFolder;
    while (localFolder.ends_with('/')) {
        localFolder.pop_back();
    }
    const auto folderFor = [&folder, &localFolder](const KomgaBook &book) {
        return LocalFiles::isLocalId(book.id) ? localFolder : folder;
    };

    const std::set<std::string> selected(input.selection.cbegin(), input.selection.cend());

    std::map<std::string, ManifestEntry> managed;
    for (const ManifestEntry &entry : input.manifestEntries) {
        managed.insert_or_assign(entry.komgaBookId, entry);
    }

    PathRegistry existing;
    for (const std::string &path : input.existingPaths) {
        existing.add(path);
    }

    PathRegistry occupied = existing;
    for (const ManifestEntry &entry : input.manifestEntries) {
        occupied.add(entry.path);
    }

    std::vector<SyncAction> removals;
    std::set<std::string> takenByKomga;
    std::set<std::string> adopted;
    for (const ManifestEntry &entry : input.manifestEntries) {
        const bool toKomga = input.epubSyncedByKomga && entry.sourceMediaType == MediaTypeEpub && !LocalFiles::isLocalId(entry.komgaBookId);
        const bool isSelected = contains(selected, entry.komgaBookId);
        const bool missing = contains(input.missingFromKomga, entry.komgaBookId);
        const bool forced = contains(input.removeNow, entry.komgaBookId);
        // Kept books stay until selected again or removed on request (SPEC-UNSYNC.md §4).
        if (entry.kept && !forced) {
            continue;
        }
        if (isSelected && !toKomga && !missing && !forced) {
            continue;
        }
        SyncAction action;
        action.type = SyncAction::Type::Remove;
        action.bookId = entry.komgaBookId;
        action.currentPath = entry.path;
        action.missingFromKomga = missing;
        action.stillSelected = isSelected;
        if (missing) {
            action.reason = ShelfLibrary::isShelfId(entry.komgaBookId) ? i18n("not on its shelf") : i18n("not in Komga");
            takenByKomga.insert(entry.komgaBookId);
        } else if (toKomga) {
            action.reason = i18n("now synced by Komga");
            takenByKomga.insert(entry.komgaBookId);
        }
        removals.push_back(action);
        // Removals run first, so their paths are free for this run.
        occupied.remove(entry.path);
    }

    std::map<std::string, SyncAction> actions;

    // Managed books first, so they keep their names when new books collide with them.
    for (const std::string &bookId : input.selection) {
        const auto entryIt = managed.find(bookId);
        const auto bookIt = input.books.find(bookId);
        if (entryIt == managed.cend() || bookIt == input.books.cend() || skipReason(bookIt->second, input)) {
            continue;
        }
        const ManifestEntry &entry = entryIt->second;
        const KomgaBook &book = bookIt->second;
        if (contains(input.removeNow, bookId)) {
            continue;
        }

        const std::string targetPath = choosePath(book, folderFor(book), occupied, entry.path);
        if (targetPath.empty()) {
            actions.insert_or_assign(bookId, makeSkip(bookId, i18n("no free file name on the device"), book));
            continue;
        }
        occupied.add(targetPath);

        SyncAction action;
        action.type = SyncAction::Type::Update;
        action.bookId = bookId;
        action.targetPath = targetPath;
        action.currentPath = entry.path;
        action.book = book;
        const std::string expectedProfile = isComicMediaType(book.mediaType) ? comicConversionKey(input.comicProfile) : std::string();
        if (isKomgaFileChanged(entry, book)) {
            action.needsTransfer = true;
            action.reason = i18n("file changed in Komga");
        } else if (entry.conversionProfile != expectedProfile) {
            action.needsTransfer = true;
            action.reason = i18n("profile changed");
        } else if (isComicMediaType(book.mediaType)
                   && (entry.readingDirection.empty() ? std::string(DirectionLeftToRight) : entry.readingDirection)
                       != valueOf(input.comicDirections, bookId, std::string(DirectionLeftToRight))) {
            action.needsTransfer = true;
            action.reason = i18n("reading direction changed");
        } else if (!contains(existing, entry.path)) {
            action.needsTransfer = true;
            action.reason = i18n("file missing on the device");
        } else if (targetPath != entry.path) {
            action.reason = i18n("file name changed");
        } else if (entry.kept) {
            action.reason = i18n("selected again");
        } else {
            continue;
        }
        action.clearsKept = entry.kept;
        actions.insert_or_assign(bookId, action);
    }

    for (const std::string &bookId : input.selection) {
        if (contains(actions, bookId) || contains(takenByKomga, bookId)) {
            continue; // Already planned, or reported by its removal.
        }
        const auto unavailableIt = input.unavailable.find(bookId);
        if (unavailableIt != input.unavailable.cend()) {
            actions.insert_or_assign(bookId, makeSkip(bookId, unavailableIt->second));
            continue;
        }
        const auto bookIt = input.books.find(bookId);
        if (bookIt == input.books.cend()) {
            actions.insert_or_assign(bookId, makeSkip(bookId, i18n("metadata not available")));
            continue;
        }
        if (const auto reason = skipReason(bookIt->second, input)) {
            actions.insert_or_assign(bookId, makeSkip(bookId, *reason, bookIt->second));
            continue;
        }
        if (contains(managed, bookId)) {
            continue; // Up to date.
        }

        if (input.adoptExisting) {
            const std::string first = joinPath(folderFor(bookIt->second), FileNaming::candidateFileNames(bookIt->second).front());
            if (contains(existing, first) && !contains(adopted, foldCase(first))) {
                adopted.insert(foldCase(first));
                SyncAction action;
                action.type = SyncAction::Type::Update;
                action.bookId = bookId;
                action.currentPath = first;
                action.targetPath = first;
                action.needsTransfer = true;
                action.book = bookIt->second;
                actions.insert_or_assign(bookId, action);
                continue;
            }
        }

        const std::string targetPath = choosePath(bookIt->second, folderFor(bookIt->second), occupied, std::string());
        if (targetPath.empty()) {
            actions.insert_or_assign(bookId, makeSkip(bookId, i18n("no free file name on the device"), bookIt->second));
            continue;
        }
        occupied.add(targetPath);

        SyncAction action;
        action.type = SyncAction::Type::Add;
        action.bookId = bookId;
        action.targetPath = targetPath;
        action.needsTransfer = true;
        action.book = bookIt->second;
        actions.insert_or_assign(bookId, action);
    }

    std::vector<SyncAction> plan = removals;
    for (const std::string &bookId : input.selection) {
        const auto it = actions.find(bookId);
        if (it != actions.cend()) {
            plan.push_back(it->second);
        }
    }
    return plan;
}

} // namespace Kobold
