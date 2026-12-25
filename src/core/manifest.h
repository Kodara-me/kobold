// SPDX-License-Identifier: MIT

#pragma once

#include "base/datetime.h"
#include "base/text.h"

#include <string>
#include <vector>

namespace Kobold
{

struct ManifestEntry {
    std::string komgaBookId;
    // Relative to the device mount point, '/' separated.
    std::string path;
    std::string sourceMediaType;
    std::string komgaFileHash;
    DateTime komgaFileLastModified;
    std::int64_t komgaSizeBytes = 0;
    std::int64_t outputSizeBytes = 0;
    DateTime syncedAt;
    // KCC profile used for a comic; empty for EPUB and PDF (SPEC-COMICS.md §6).
    std::string conversionProfile;
    // "rtl" or "ltr" for a comic; empty for EPUB and PDF, and for comics synced before the
    // field existed, which count as "ltr" (SPEC-COMICS.md §6).
    std::string readingDirection;
    // The user chose to keep this book on the Kobo although sync would remove it
    // (SPEC-UNSYNC.md §4); keptReason says why ("deselected" or "not in Komga").
    bool kept = false;
    std::string keptReason;
    // Absolute path on the computer of a local file (SPEC-LOCAL.md §3); empty for Komga books.
    std::string localPath;
    // The book's series and number, so that the Kobo's library can get them without Komga
    // once the Kobo has imported the book (SPEC-KOBO-BOOKS.md §3.2); empty when none.
    std::string series;
    double seriesNumber = 0;

    bool operator==(const ManifestEntry &other) const = default;
};

// Record of the books Kobold placed on a device (SPEC.md §5).
class Manifest
{
public:
    explicit Manifest(const std::string &deviceRoot);

    static std::string relativeFilePath();
    std::string filePath() const;

    // A missing file is an empty manifest. Returns false on an unreadable or invalid file;
    // in that case save() refuses to overwrite it.
    bool load();
    bool save();

    std::string komgaUrl() const;
    void setKomgaUrl(const std::string &url);

    const std::vector<ManifestEntry> &entries() const;
    const ManifestEntry *findByBookId(const std::string &bookId) const;

    // Inserts or replaces the entry with the same book id.
    void upsert(const ManifestEntry &entry);
    bool remove(const std::string &bookId);

    std::string errorString() const;
    // load() found an empty file: a write was interrupted (Kobo unplugged). The manifest is then
    // empty, and the sync takes back the files of its books (SyncPlanInput::adoptExisting).
    bool wasEmpty() const
    {
        return m_wasEmpty;
    }

private:
    enum class State {
        NotLoaded,
        Loaded,
        Invalid,
    };

    std::string m_deviceRoot;
    std::string m_komgaUrl;
    std::vector<ManifestEntry> m_entries;
    State m_state = State::NotLoaded;
    std::string m_errorString;
    bool m_wasEmpty = false;
};

// Compares two Komga base URLs, ignoring a trailing slash and the case of scheme and host.
bool isSameKomgaUrl(const std::string &a, const std::string &b);

} // namespace Kobold
