// SPDX-License-Identifier: MIT

#pragma once

#include "base/containers.h"
#include "base/text.h"

#include <string>
#include <vector>

namespace Kobold
{

// A series followed by the selection, optionally limited to a volume range
// (SPEC-SELECTION.md §2, §4).
struct FollowedSeries {
    std::string id;
    // Normalized VolumeRange text; empty for the whole series.
    std::string volumes;

    bool operator==(const FollowedSeries &other) const = default;
};

// Local selection: direct book ids and followed series, collections and read lists
// (SPEC.md §4, SPEC-SELECTION.md §5).
class SelectionStore
{
public:
    explicit SelectionStore(const std::string &filePath);

    // ~/.local/share/kobold/selection.json: the former shared selection, now the starting
    // selection of a Kobo seen for the first time (SPEC-DEVICES.md §4).
    static std::string defaultFilePath();
    // ~/.local/share/kobold/selections/<serial>.json. When it does not exist yet and the
    // shared file does, the shared file is copied there first.
    static std::string koboFilePath(const std::string &serial);

    std::string filePath() const;

    // A missing file is an empty selection; version 1 files are accepted. Returns false on an
    // unreadable or invalid file; in that case save() refuses to overwrite it.
    bool load();
    // Always writes version 2.
    bool save();

    // Direct books, sorted, without duplicates.
    StringList bookIds() const;
    bool contains(const std::string &bookId) const;
    // Return true when the selection changed.
    bool add(const std::string &bookId);
    bool remove(const std::string &bookId);

    std::vector<FollowedSeries> followedSeries() const;
    // Follows the series, replacing the range of an existing entry. Returns true on change.
    bool followSeries(const std::string &seriesId, const std::string &volumes);
    bool unfollowSeries(const std::string &seriesId);

    StringList followedCollections() const;
    bool followCollection(const std::string &collectionId);
    bool unfollowCollection(const std::string &collectionId);

    StringList followedReadLists() const;
    bool followReadList(const std::string &readListId);
    bool unfollowReadList(const std::string &readListId);

    // Files on the computer to put on the Kobo (SPEC-LOCAL.md §2): absolute paths, sorted,
    // without duplicates. Return true when the selection changed.
    StringList localFiles() const;
    bool addLocalFile(const std::string &absolutePath);
    bool removeLocalFile(const std::string &absolutePath);

    // True when the selection follows at least one group.
    bool hasFollowedGroups() const;

    std::string errorString() const;

private:
    enum class State {
        NotLoaded,
        Loaded,
        Invalid,
    };

    std::string m_filePath;
    StringList m_bookIds;
    std::vector<FollowedSeries> m_series;
    StringList m_collections;
    StringList m_readLists;
    StringList m_localFiles;
    State m_state = State::NotLoaded;
    std::string m_errorString;
};

} // namespace Kobold
