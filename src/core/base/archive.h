// SPDX-License-Identifier: MIT

#pragma once

#include "text.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

struct archive;

namespace Kobold
{

// Reads a zip archive (EPUB, CBZ), entry by entry. Files and folders are never written to disk.
class ZipReader
{
public:
    // The largest entry read; a bigger one is treated as missing.
    static constexpr std::int64_t MaxEntrySize = std::int64_t(512) << 20;

    explicit ZipReader(std::string path);

    bool isValid() const
    {
        return m_valid;
    }
    // Paths of the files, in the order of the archive.
    const StringList &files() const
    {
        return m_files;
    }
    std::optional<std::string> read(const std::string &file) const;
    // The files and their content, in the order of the archive; false when it is damaged.
    bool readAll(const std::function<bool(const std::string &file, std::string content)> &visit) const;

private:
    std::string m_path;
    StringList m_files;
    bool m_valid = false;
};

// Writes a zip archive. Nothing is complete until close() succeeds.
class ZipWriter
{
public:
    explicit ZipWriter(const std::string &path);
    ~ZipWriter();
    ZipWriter(const ZipWriter &) = delete;
    ZipWriter &operator=(const ZipWriter &) = delete;

    void add(const std::string &file, std::string_view content, bool compressed = true);
    bool close();

private:
    archive *m_archive = nullptr;
    bool m_ok = false;
};

} // namespace Kobold
