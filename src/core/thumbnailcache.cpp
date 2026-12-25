// SPDX-License-Identifier: MIT

#include "thumbnailcache.h"
#include "base/datetime.h"
#include "base/files.h"
#include "base/url.h"

#include <string>
#include "komgaclient.h"

namespace Kobold
{

ThumbnailCache::ThumbnailCache(KomgaClient *client, const std::string &directory)
    : m_client(client)
    , m_directory(directory.empty() ? Files::cacheFolder() + "/kobold/thumbnails"
                                      : directory)
{
}

std::string ThumbnailCache::directory() const
{
    return m_directory;
}

std::string ThumbnailCache::filePath(Kind kind, const std::string &id) const
{
    const std::string safeId = Text::percentEncoded(id);
    return m_directory + '/' + (kind == Kind::Series ? "series-" : "book-") + safeId;
}

void ThumbnailCache::forget(Kind kind, const std::string &id)
{
    Files::remove(filePath(kind, id));
}

void ThumbnailCache::thumbnail(Kind kind, const std::string &id, std::function<void(const std::string &)> done)
{
    const std::string path = filePath(kind, id);
    if (Files::modified(path).secondsTo(DateTime::now()) < std::chrono::duration_cast<std::chrono::seconds>(MaxAge).count()) {
        if (const auto content = Files::read(path)) {
            done(*content);
            return;
        }
    }

    if (m_client->baseUrl().toString().empty()) {
        // The program just started: the server is not known yet.
        done({});
        return;
    }

    const auto store = [directory = m_directory, path, done](const KomgaResult<std::string> &result) {
        if (!result.ok() || result.value.empty()) {
            done({});
            return;
        }
        Files::createFolders(directory);
        Files::writeAtomically(path, result.value);
        done(result.value);
    };
    if (kind == Kind::Series) {
        m_client->fetchSeriesThumbnail(id, store);
    } else {
        m_client->fetchBookThumbnail(id, store);
    }
}

std::int64_t ThumbnailCache::sizeBytes() const
{
    std::int64_t total = 0;
    for (const std::string &name : Files::entries(m_directory)) {
        total += Files::size(Files::joined(m_directory, name));
    }
    return total;
}

void ThumbnailCache::clear()
{
    Files::removeAll(m_directory);
}

} // namespace Kobold
