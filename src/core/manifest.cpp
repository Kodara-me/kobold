// SPDX-License-Identifier: MIT

#include "manifest.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/text.h"
#include "base/url.h"

#include <string>
#include <vector>

#include "jsonfile.h"

#include <algorithm>

namespace Kobold
{

namespace
{
constexpr int FormatVersion = 1;

std::string toIsoString(const DateTime &dateTime)
{
    return dateTime.toIsoWithMilliseconds();
}

DateTime fromIsoString(const std::string &string)
{
    return DateTime::fromIso(string);
}

bool isValidRelativePath(const std::string &path)
{
    if (path.empty() || path.starts_with('/') || contains(path, '\\')) {
        return false;
    }
    const StringList parts = Text::split(path, '/');
    return std::none_of(parts.cbegin(), parts.cend(), [](const std::string &part) {
        return part.empty() || part == "." || part == "..";
    });
}
}

Manifest::Manifest(const std::string &deviceRoot)
    : m_deviceRoot(deviceRoot)
{
}

std::string Manifest::relativeFilePath()
{
    return ".kobold/manifest.json";
}

std::string Manifest::filePath() const
{
    return Files::joined(m_deviceRoot, relativeFilePath());
}

bool Manifest::load()
{
    m_komgaUrl.clear();
    m_entries.clear();
    m_errorString.clear();
    m_state = State::Invalid;
    m_wasEmpty = false;

    const std::string path = filePath();
    if (const auto content = Files::read(path); content && Text::trimmed(*content).empty()) {
        m_wasEmpty = true;
        m_state = State::Loaded;
        return true;
    }
    const JsonFileReadResult result = readJsonObjectFile(path);
    switch (result.status) {
    case JsonFileReadResult::Status::Missing:
        m_state = State::Loaded;
        return true;
    case JsonFileReadResult::Status::Error:
        m_errorString = result.errorString;
        return false;
    case JsonFileReadResult::Status::Ok:
        break;
    }

    const Json version = JsonValue::member(result.object, "version");
    if (!version.is_number() || JsonValue::integer(result.object, "version") != FormatVersion) {
        m_errorString = i18n("unsupported manifest format version in %1", path);
        return false;
    }

    const Json books = JsonValue::member(result.object, "books");
    if (!books.is_array()) {
        m_errorString = i18n("invalid manifest %1: \"books\" must be an array", path);
        return false;
    }

    std::vector<ManifestEntry> entries;
    const Json array = JsonValue::asArray(books);
    for (const Json &value : array) {
        const Json object = JsonValue::asObject(value);
        ManifestEntry entry;
        entry.komgaBookId = JsonValue::text(object, "komgaBookId");
        entry.path = JsonValue::text(object, "path");
        entry.sourceMediaType = JsonValue::text(object, "sourceMediaType");
        entry.komgaFileHash = JsonValue::text(object, "komgaFileHash");
        entry.komgaFileLastModified = fromIsoString(JsonValue::text(object, "komgaFileLastModified"));
        entry.komgaSizeBytes = JsonValue::integer(object, "komgaSizeBytes");
        entry.outputSizeBytes = JsonValue::integer(object, "outputSizeBytes");
        entry.syncedAt = fromIsoString(JsonValue::text(object, "syncedAt"));
        entry.conversionProfile = JsonValue::text(object, "conversionProfile");
        entry.readingDirection = JsonValue::text(object, "readingDirection");
        entry.kept = JsonValue::boolean(object, "kept");
        entry.keptReason = JsonValue::text(object, "keptReason");
        entry.localPath = JsonValue::text(object, "localPath");
        entry.series = JsonValue::text(object, "series");
        entry.seriesNumber = JsonValue::number(object, "seriesNumber");

        if (entry.komgaBookId.empty() || !isValidRelativePath(entry.path)) {
            m_errorString = i18n("invalid manifest %1: entry without book id or with an invalid path", path);
            return false;
        }
        const bool duplicate = std::any_of(entries.cbegin(), entries.cend(), [&entry](const ManifestEntry &other) {
            return other.komgaBookId == entry.komgaBookId || Text::compareIgnoringCase(other.path, entry.path) == 0;
        });
        if (duplicate) {
            m_errorString = i18n("invalid manifest %1: duplicate book id or path %2", path, entry.path);
            return false;
        }
        entries.push_back(entry);
    }

    m_komgaUrl = JsonValue::text(result.object, "komgaUrl");
    m_entries = entries;
    m_state = State::Loaded;
    return true;
}

bool Manifest::save()
{
    if (m_state != State::Loaded) {
        m_errorString = i18n("refusing to write %1: it was not loaded successfully", filePath());
        return false;
    }

    Json books = Json::array();
    for (const ManifestEntry &entry : m_entries) {
        Json book = Json::object({
            {"komgaBookId", entry.komgaBookId},
            {"path", entry.path},
            {"sourceMediaType", entry.sourceMediaType},
            {"komgaFileHash", entry.komgaFileHash},
            {"komgaFileLastModified", toIsoString(entry.komgaFileLastModified)},
            {"komgaSizeBytes", entry.komgaSizeBytes},
            {"outputSizeBytes", entry.outputSizeBytes},
            {"syncedAt", toIsoString(entry.syncedAt)},
        });
        if (!entry.conversionProfile.empty()) {
            book["conversionProfile"] = entry.conversionProfile;
        }
        if (!entry.readingDirection.empty()) {
            book["readingDirection"] = entry.readingDirection;
        }
        if (!entry.localPath.empty()) {
            book["localPath"] = entry.localPath;
        }
        if (!entry.series.empty()) {
            book["series"] = entry.series;
            book["seriesNumber"] = JsonValue::fromNumber(entry.seriesNumber);
        }
        if (entry.kept) {
            book["kept"] = true;
            book["keptReason"] = entry.keptReason;
        }
        books.push_back(book);
    }

    const Json object = Json::object({
        {"version", FormatVersion},
        {"komgaUrl", m_komgaUrl},
        {"books", books},
    });
    return writeJsonObjectFile(filePath(), object, &m_errorString);
}

std::string Manifest::komgaUrl() const
{
    return m_komgaUrl;
}

void Manifest::setKomgaUrl(const std::string &url)
{
    m_komgaUrl = url;
}

const std::vector<ManifestEntry> &Manifest::entries() const
{
    return m_entries;
}

const ManifestEntry *Manifest::findByBookId(const std::string &bookId) const
{
    const auto it = std::find_if(m_entries.cbegin(), m_entries.cend(), [&bookId](const ManifestEntry &entry) {
        return entry.komgaBookId == bookId;
    });
    return it == m_entries.cend() ? nullptr : &*it;
}

void Manifest::upsert(const ManifestEntry &entry)
{
    const auto it = std::find_if(m_entries.begin(), m_entries.end(), [&entry](const ManifestEntry &existing) {
        return existing.komgaBookId == entry.komgaBookId;
    });
    if (it == m_entries.end()) {
        m_entries.push_back(entry);
    } else {
        *it = entry;
    }
}

bool Manifest::remove(const std::string &bookId)
{
    return std::erase_if(m_entries, [&bookId](const ManifestEntry &entry) {
        return entry.komgaBookId == bookId;
    }) > 0;
}

std::string Manifest::errorString() const
{
    return m_errorString;
}

bool isSameKomgaUrl(const std::string &a, const std::string &b)
{
    const auto normalized = [](const std::string &text) {
        const Url url = Url::parse(text);
        return url.isValid() ? url.withPath("").toString() : text;
    };
    return normalized(a) == normalized(b);
}

} // namespace Kobold
