// SPDX-License-Identifier: MIT

#pragma once

#include "base/eventloop.h"
#include "base/text.h"

#include <string>
#include <chrono>
#include <functional>

namespace Kobold
{

class KomgaClient;

// Covers of series and books, from Komga, kept on disk (SPEC-APP.md §9).
class ThumbnailCache
{
public:
    enum class Kind {
        Series,
        Book,
    };

    static constexpr std::chrono::hours MaxAge{24 * 7};

    // directory: defaults to ~/.cache/kobold/thumbnails.
    explicit ThumbnailCache(KomgaClient *client, const std::string &directory = std::string());

    std::string directory() const;

    // Calls done with the image bytes, from the disk when the entry is younger than MaxAge,
    // otherwise from Komga (and stores them). Empty bytes when there is no cover.
    void thumbnail(Kind kind, const std::string &id, std::function<void(const std::string &)> done);

    std::int64_t sizeBytes() const;
    void clear();
    // Forgets one cover, read again at the next request (an edited shelf cover).
    void forget(Kind kind, const std::string &id);

private:
    std::string filePath(Kind kind, const std::string &id) const;

    KomgaClient *m_client;
    std::string m_directory;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
