// SPDX-License-Identifier: MIT

#include "archive.h"

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <array>
#include <memory>

namespace Kobold
{

namespace
{
using Reader = std::unique_ptr<archive, decltype(&archive_read_free)>;

Reader openReader(const std::string &path)
{
    Reader reader(archive_read_new(), &archive_read_free);
    archive_read_support_format_zip(reader.get());
    // Names without the UTF-8 flag come from old tools; most of them are UTF-8 all the same.
    archive_read_set_options(reader.get(), "hdrcharset=UTF-8");
    if (archive_read_open_filename(reader.get(), path.c_str(), 65536) != ARCHIVE_OK) {
        reader.reset();
    }
    return reader;
}

std::string pathOf(archive_entry *entry)
{
    const char *name = archive_entry_pathname_utf8(entry);
    if (!name) {
        name = archive_entry_pathname(entry);
    }
    return name ? Text::validUtf8(name) : std::string();
}

bool nextFile(archive *reader, archive_entry **entry, bool *damaged)
{
    for (;;) {
        const int code = archive_read_next_header(reader, entry);
        if (code == ARCHIVE_EOF) {
            return false;
        }
        if (code != ARCHIVE_OK && code != ARCHIVE_WARN) {
            *damaged = true;
            return false;
        }
        if (archive_entry_filetype(*entry) == AE_IFREG || archive_entry_filetype(*entry) == 0) {
            return true;
        }
    }
}

std::optional<std::string> contentOf(archive *reader)
{
    std::string content;
    std::array<char, 65536> buffer;
    for (;;) {
        const la_ssize_t size = archive_read_data(reader, buffer.data(), buffer.size());
        if (size == 0) {
            return content;
        }
        // The size an entry announces can be wrong: what comes out is what counts.
        if (size < 0 || std::int64_t(content.size()) + size > ZipReader::MaxEntrySize) {
            return std::nullopt;
        }
        content.append(buffer.data(), std::size_t(size));
    }
}
}

ZipReader::ZipReader(std::string path)
    : m_path(std::move(path))
{
    const Reader reader = openReader(m_path);
    if (!reader) {
        return;
    }
    bool damaged = false;
    archive_entry *entry = nullptr;
    while (nextFile(reader.get(), &entry, &damaged)) {
        m_files.push_back(pathOf(entry));
    }
    m_valid = !damaged || !m_files.empty();
}

std::optional<std::string> ZipReader::read(const std::string &file) const
{
    const Reader reader = std::find(m_files.begin(), m_files.end(), file) == m_files.end() ? Reader(nullptr, &archive_read_free) : openReader(m_path);
    if (!reader) {
        return std::nullopt;
    }
    bool damaged = false;
    archive_entry *entry = nullptr;
    while (nextFile(reader.get(), &entry, &damaged)) {
        if (pathOf(entry) == file) {
            return contentOf(reader.get());
        }
    }
    return std::nullopt;
}

bool ZipReader::readAll(const std::function<bool(const std::string &file, std::string content)> &visit) const
{
    const Reader reader = openReader(m_path);
    if (!reader) {
        return false;
    }
    bool damaged = false;
    archive_entry *entry = nullptr;
    while (nextFile(reader.get(), &entry, &damaged)) {
        const std::string file = pathOf(entry);
        auto content = contentOf(reader.get());
        if (!content || !visit(file, std::move(*content))) {
            return false;
        }
    }
    return !damaged;
}

ZipWriter::ZipWriter(const std::string &path)
    : m_archive(archive_write_new())
{
    archive_write_set_format_zip(m_archive);
    // KEPUB readers do not all know the extended sizes libarchive uses for streams.
    archive_write_set_options(m_archive, "zip:!zip64,zip:hdrcharset=UTF-8");
    m_ok = archive_write_open_filename(m_archive, path.c_str()) == ARCHIVE_OK;
}

ZipWriter::~ZipWriter()
{
    archive_write_free(m_archive);
}

void ZipWriter::add(const std::string &file, std::string_view content, bool compressed)
{
    if (!m_ok) {
        return;
    }
    const std::unique_ptr<archive_entry, decltype(&archive_entry_free)> entry(archive_entry_new(), &archive_entry_free);
    archive_entry_set_pathname_utf8(entry.get(), file.c_str());
    archive_entry_set_size(entry.get(), la_int64_t(content.size()));
    archive_entry_set_filetype(entry.get(), AE_IFREG);
    archive_entry_set_perm(entry.get(), 0644);
    const int method = compressed ? archive_write_zip_set_compression_deflate(m_archive) : archive_write_zip_set_compression_store(m_archive);
    m_ok = method == ARCHIVE_OK && archive_write_header(m_archive, entry.get()) == ARCHIVE_OK
        && archive_write_data(m_archive, content.data(), content.size()) == la_ssize_t(content.size()) && archive_write_finish_entry(m_archive) == ARCHIVE_OK;
}

bool ZipWriter::close()
{
    m_ok = archive_write_close(m_archive) == ARCHIVE_OK && m_ok;
    return m_ok;
}

} // namespace Kobold
