// SPDX-License-Identifier: MIT

#include "selectionstore.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/json.h"

#include <string>
#include <vector>
#include "jsonfile.h"
#include "volumerange.h"

#include <algorithm>

namespace Kobold
{

namespace
{
constexpr int FormatVersion = 2;

// Adds value to a sorted list; returns true when it was not there.
bool insertSorted(StringList &list, const std::string &value)
{
    const auto it = std::lower_bound(list.begin(), list.end(), value);
    if (value.empty() || (it != list.end() && *it == value)) {
        return false;
    }
    list.insert(it, value);
    return true;
}

bool removeSorted(StringList &list, const std::string &value)
{
    const auto it = std::lower_bound(list.begin(), list.end(), value);
    if (it == list.end() || *it != value) {
        return false;
    }
    list.erase(it);
    return true;
}

// Reads an optional array of {"id": ...} objects into ids. Returns false when invalid.
bool readGroupIds(const Json &object, const char *key, StringList *ids)
{
    const Json value = JsonValue::member(object, key);
    if (value.is_null()) {
        return true;
    }
    if (!value.is_array()) {
        return false;
    }
    const Json array = JsonValue::asArray(value);
    for (const Json &item : array) {
        const std::string id = JsonValue::text(JsonValue::asObject(item), "id");
        if (id.empty()) {
            return false;
        }
        insertSorted(*ids, id);
    }
    return true;
}

Json groupArray(const StringList &ids)
{
    Json array = Json::array();
    for (const std::string &id : ids) {
        array.push_back(Json::object({{"id", id}}));
    }
    return array;
}
}

SelectionStore::SelectionStore(const std::string &filePath)
    : m_filePath(filePath)
{
}

std::string SelectionStore::defaultFilePath()
{
    return (Files::dataFolder() + "/kobold") + "/selection.json";
}

std::string SelectionStore::koboFilePath(const std::string &serial)
{
    const std::string directory = (Files::dataFolder() + "/kobold") + "/selections";
    const std::string path = directory + '/' + serial + ".json";
    if (!Files::exists(path) && Files::exists(defaultFilePath())) {
        Files::createFolders(directory);
        Files::copy(defaultFilePath(), path);
    }
    return path;
}

std::string SelectionStore::filePath() const
{
    return m_filePath;
}

bool SelectionStore::load()
{
    m_bookIds.clear();
    m_series.clear();
    m_collections.clear();
    m_readLists.clear();
    m_errorString.clear();
    m_state = State::Invalid;

    const JsonFileReadResult result = readJsonObjectFile(m_filePath);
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
    if (!version.is_number() || (version != 1 && version != FormatVersion)) {
        m_errorString = i18n("unsupported selection format version in %1", m_filePath);
        return false;
    }

    const Json books = JsonValue::member(result.object, "books");
    if (!books.is_array()) {
        m_errorString = i18n("invalid selection in %1: \"books\" must be an array", m_filePath);
        return false;
    }
    StringList bookIds;
    const Json array = JsonValue::asArray(books);
    for (const Json &value : array) {
        if (!value.is_string() || JsonValue::asText(value).empty()) {
            m_errorString = i18n("invalid selection in %1: book ids must be non-empty strings", m_filePath);
            return false;
        }
        insertSorted(bookIds, JsonValue::asText(value));
    }

    std::vector<FollowedSeries> series;
    const Json seriesValue = JsonValue::member(result.object, "series");
    if (!seriesValue.is_null()) {
        if (!seriesValue.is_array()) {
            m_errorString = i18n("invalid selection in %1: \"series\" must be an array", m_filePath);
            return false;
        }
        const Json seriesArray = JsonValue::asArray(seriesValue);
        for (const Json &item : seriesArray) {
            const Json object = JsonValue::asObject(item);
            FollowedSeries followed{JsonValue::text(object, "id"), JsonValue::text(object, "volumes")};
            if (followed.id.empty() || (!followed.volumes.empty() && !VolumeRange::parse(followed.volumes))) {
                m_errorString = i18n("invalid selection in %1: followed series need an id and a valid volume range", m_filePath);
                return false;
            }
            std::erase_if(series, [&followed](const FollowedSeries &existing) {
                return existing.id == followed.id;
            });
            series.push_back(followed);
        }
    }

    StringList collections;
    StringList readLists;
    if (!readGroupIds(result.object, "collections", &collections) || !readGroupIds(result.object, "readlists", &readLists)) {
        m_errorString = i18n("invalid selection in %1: followed collections and read lists need an id", m_filePath);
        return false;
    }

    StringList localFiles;
    const Json localValue = JsonValue::member(result.object, "localFiles");
    if (!localValue.is_null()) {
        const Json localArray = JsonValue::asArray(localValue);
        for (const Json &value : localArray) {
            if (!value.is_string() || JsonValue::asText(value).empty()) {
                m_errorString = i18n("invalid selection in %1: local files must be non-empty paths", m_filePath);
                return false;
            }
            insertSorted(localFiles, JsonValue::asText(value));
        }
    }

    std::sort(series.begin(), series.end(), [](const FollowedSeries &a, const FollowedSeries &b) {
        return a.id < b.id;
    });
    m_bookIds = bookIds;
    m_series = series;
    m_collections = collections;
    m_readLists = readLists;
    m_localFiles = localFiles;
    m_state = State::Loaded;
    return true;
}

bool SelectionStore::save()
{
    if (m_state != State::Loaded) {
        m_errorString = i18n("refusing to write %1: it was not loaded successfully", m_filePath);
        return false;
    }

    Json series = Json::array();
    for (const FollowedSeries &followed : m_series) {
        Json object = Json::object({{"id", followed.id}});
        if (!followed.volumes.empty()) {
            object["volumes"] = followed.volumes;
        }
        series.push_back(object);
    }

    Json object = Json::object({
        {"version", FormatVersion},
        {"books", m_bookIds},
        {"series", series},
        {"collections", groupArray(m_collections)},
        {"readlists", groupArray(m_readLists)},
    });
    if (!m_localFiles.empty()) {
        object["localFiles"] = m_localFiles;
    }
    return writeJsonObjectFile(m_filePath, object, &m_errorString);
}

StringList SelectionStore::localFiles() const
{
    return m_localFiles;
}

bool SelectionStore::addLocalFile(const std::string &absolutePath)
{
    if (Kobold::contains(m_localFiles, absolutePath)) {
        return false;
    }
    insertSorted(m_localFiles, absolutePath);
    return true;
}

bool SelectionStore::removeLocalFile(const std::string &absolutePath)
{
    return std::erase(m_localFiles, absolutePath) > 0;
}

StringList SelectionStore::bookIds() const
{
    return m_bookIds;
}

bool SelectionStore::contains(const std::string &bookId) const
{
    return std::binary_search(m_bookIds.cbegin(), m_bookIds.cend(), bookId);
}

bool SelectionStore::add(const std::string &bookId)
{
    return insertSorted(m_bookIds, bookId);
}

bool SelectionStore::remove(const std::string &bookId)
{
    return removeSorted(m_bookIds, bookId);
}

std::vector<FollowedSeries> SelectionStore::followedSeries() const
{
    return m_series;
}

bool SelectionStore::followSeries(const std::string &seriesId, const std::string &volumes)
{
    if (seriesId.empty()) {
        return false;
    }
    const auto it = std::find_if(m_series.begin(), m_series.end(), [&seriesId](const FollowedSeries &followed) {
        return followed.id == seriesId;
    });
    if (it != m_series.end()) {
        if (it->volumes == volumes) {
            return false;
        }
        it->volumes = volumes;
        return true;
    }
    const auto position = std::lower_bound(m_series.begin(), m_series.end(), seriesId, [](const FollowedSeries &followed, const std::string &id) {
        return followed.id < id;
    });
    m_series.insert(position, FollowedSeries{seriesId, volumes});
    return true;
}

bool SelectionStore::unfollowSeries(const std::string &seriesId)
{
    return std::erase_if(m_series, [&seriesId](const FollowedSeries &followed) {
        return followed.id == seriesId;
    }) > 0;
}

StringList SelectionStore::followedCollections() const
{
    return m_collections;
}

bool SelectionStore::followCollection(const std::string &collectionId)
{
    return insertSorted(m_collections, collectionId);
}

bool SelectionStore::unfollowCollection(const std::string &collectionId)
{
    return removeSorted(m_collections, collectionId);
}

StringList SelectionStore::followedReadLists() const
{
    return m_readLists;
}

bool SelectionStore::followReadList(const std::string &readListId)
{
    return insertSorted(m_readLists, readListId);
}

bool SelectionStore::unfollowReadList(const std::string &readListId)
{
    return removeSorted(m_readLists, readListId);
}

bool SelectionStore::hasFollowedGroups() const
{
    return !m_series.empty() || !m_collections.empty() || !m_readLists.empty();
}

std::string SelectionStore::errorString() const
{
    return m_errorString;
}

} // namespace Kobold
