// SPDX-License-Identifier: MIT

#include "kobostorage.h"
#include "base/checksum.h"
#include "base/database.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/logging.h"
#include "base/text.h"
#include "jsonfile.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <optional>
#include <vector>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace Kobold::KoboStorage
{

namespace
{
const std::string DatabaseName = "KoboReader.sqlite";
// More than the memory of a Kobo, so that nothing it kept is left.
constexpr std::int64_t RereadBytes = std::int64_t(1536) << 20;
constexpr std::chrono::seconds RereadTime{90};

std::string databasePath(const std::string &deviceRoot)
{
    return Files::joined(deviceRoot, ".kobo/" + DatabaseName);
}

struct View {
    std::int64_t size = 0;
    std::int64_t modified = 0;
    std::string digest;
};

std::int64_t modifiedSeconds(const std::string &path)
{
    std::error_code error;
    const auto time = std::filesystem::last_write_time(path, error);
    return error ? 0 : std::int64_t(std::chrono::duration_cast<std::chrono::seconds>(time.time_since_epoch()).count());
}

View viewOf(const std::string &path)
{
    return View{Files::size(path), modifiedSeconds(path), {}};
}

// The storage of a Kobo has local times: another time zone moves them by whole hours.
bool sameFile(const View &left, const View &right)
{
    const std::int64_t apart = std::abs(left.modified - right.modified);
    return left.size == right.size && apart % 3600 == 0 && apart <= 26 * 3600;
}

// Where the last view of this Kobo's database is kept, on the computer; empty when it has no serial.
std::string viewPath(const std::string &deviceRoot)
{
    const std::string version = Files::readStart(Files::joined(deviceRoot, ".kobo/version"), 256).value_or(std::string());
    const std::string serial = Text::trimmed(version.substr(0, version.find(',')));
    const bool plain = !serial.empty() && std::all_of(serial.cbegin(), serial.cend(), [](char character) {
        return (character >= '0' && character <= '9') || (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z');
    });
    return plain ? Files::joined(Files::dataFolder(), "kobold/kobo-views/" + serial + ".json") : std::string();
}

std::optional<View> lastView(const std::string &deviceRoot)
{
    const std::string path = viewPath(deviceRoot);
    if (path.empty()) {
        return std::nullopt;
    }
    const JsonFileReadResult result = readJsonObjectFile(path);
    if (result.status != JsonFileReadResult::Status::Ok) {
        return std::nullopt;
    }
    return View{JsonValue::integer(result.object, "size"), JsonValue::integer(result.object, "modified"), JsonValue::text(result.object, "sha1")};
}

void keepView(const std::string &deviceRoot, const View &view)
{
    const std::string path = viewPath(deviceRoot);
    std::string error;
    if (!path.empty() && !writeJsonObjectFile(path, Json{{"version", 1}, {"size", view.size}, {"modified", view.modified}, {"sha1", view.digest}}, &error)) {
        Log::warning(Log::Category::Sync, "the state of the Kobo database was not kept: %1", error);
    }
}

std::uint32_t numberAt(const std::string &bytes, std::size_t position)
{
    std::uint32_t number = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        number = (number << 8) | std::uint8_t(bytes[position + i]);
    }
    return number;
}

// The first page tells how many there are: with an old first page, the number is not the file's.
bool hasItsPages(const std::string &path)
{
    const std::string header = Files::readStart(path, 100).value_or(std::string());
    if (header.size() < 100 || !header.starts_with("SQLite format 3")) {
        return true; // Not a database: opening it says so.
    }
    if (Files::size(path + "-wal") > 0) {
        return true; // The current first page may be in the log.
    }
    std::int64_t pageSize = (std::int64_t(std::uint8_t(header[16])) << 8) | std::uint8_t(header[17]);
    pageSize = pageSize == 1 ? 65536 : pageSize;
    const std::uint32_t pages = numberAt(header, 28);
    // SQLite itself ignores the number when an old version wrote the file last.
    const bool known = pages > 0 && numberAt(header, 24) == numberAt(header, 92);
    return !known || pageSize * pages == Files::size(path);
}

bool isWhole(const std::string &path)
{
    if (!hasItsPages(path)) {
        return false;
    }
    if (!Files::readStart(path, 16).value_or(std::string()).starts_with("SQLite format 3")) {
        return true;
    }
    Database database;
    if (!database.open(path, Database::Mode::ReadOnly)) {
        return false;
    }
    Query query(database, "PRAGMA integrity_check");
    return query.next() && query.text(0) == "ok";
}

bool copyFiles(const std::string &deviceRoot, const std::string &folder, std::string *errorString)
{
    Files::createFolders(folder);
    for (const std::string suffix : {"", "-wal", "-shm"}) {
        const std::string source = databasePath(deviceRoot) + suffix;
        const std::string target = Files::joined(folder, DatabaseName + suffix);
        Files::remove(target);
        if ((suffix.empty() || Files::exists(source)) && !Files::copy(source, target)) {
            *errorString = i18n("cannot copy %1", source);
            return false;
        }
    }
    return true;
}

// The computer keeps what it read too.
void forgetPages(const std::string &path)
{
#ifdef POSIX_FADV_DONTNEED
    const int file = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file >= 0) {
        ::posix_fadvise(file, 0, 0, POSIX_FADV_DONTNEED);
        ::close(file);
    }
#else
    static_cast<void>(path);
#endif
}

std::int64_t readWithoutKeeping(const std::string &path, std::int64_t limit, std::chrono::steady_clock::time_point end)
{
    std::int64_t total = 0;
#ifndef _WIN32
    forgetPages(path);
    const int file = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0) {
        return 0;
    }
    std::string buffer(std::size_t(1) << 20, '\0');
    while (total < limit && std::chrono::steady_clock::now() < end) {
        const ssize_t count = ::read(file, buffer.data(), buffer.size());
        if (count <= 0) {
            break;
        }
        total += count;
    }
    ::close(file);
    forgetPages(path);
#else
    static_cast<void>(path);
    static_cast<void>(limit);
    static_cast<void>(end);
#endif
    return total;
}

// One at a time: a sync waits for the reading that the connection started.
std::mutex &mutex()
{
    static std::mutex shared;
    return shared;
}
}

void rereadStorage(const std::string &deviceRoot)
{
    std::vector<std::pair<std::int64_t, std::string>> files;
    std::error_code error;
    for (auto it = std::filesystem::recursive_directory_iterator(deviceRoot, std::filesystem::directory_options::skip_permission_denied, error);
         !error && it != std::filesystem::recursive_directory_iterator();
         it.increment(error)) {
        std::error_code ignored;
        if (it->is_regular_file(ignored) && !it->is_symlink(ignored) && !it->path().filename().string().starts_with(DatabaseName)) {
            files.emplace_back(std::int64_t(it->file_size(ignored)), it->path().string());
        }
    }
    std::sort(files.rbegin(), files.rend());
    const auto end = std::chrono::steady_clock::now() + RereadTime;
    std::int64_t total = 0;
    for (const auto &[size, path] : files) {
        if (total >= RereadBytes || std::chrono::steady_clock::now() >= end) {
            break;
        }
        total += readWithoutKeeping(path, RereadBytes - total, end);
    }
    for (const std::string suffix : {"", "-wal", "-shm"}) {
        forgetPages(databasePath(deviceRoot) + suffix);
    }
    Log::debug(Log::Category::Sync, "read %1 MiB of the Kobo again before using its database", total >> 20);
}

bool needsReread(const std::string &deviceRoot)
{
    const std::string path = databasePath(deviceRoot);
    if (!Files::exists(path)) {
        return false;
    }
    const std::optional<View> last = lastView(deviceRoot);
    return !last || !sameFile(*last, viewOf(path)) || !hasItsPages(path);
}

bool prepare(const std::string &deviceRoot, std::string *errorString, const Reread &reread)
{
    const std::lock_guard lock(mutex());
    if (!needsReread(deviceRoot)) {
        return true;
    }
    reread(deviceRoot);

    // Checked on a copy: opening the database of the Kobo leaves files beside it.
    const std::string path = databasePath(deviceRoot);
    const Files::TemporaryFolder work;
    if (!copyFiles(deviceRoot, work.path(), errorString)) {
        return false;
    }
    View view = viewOf(path);
    view.digest = Checksum::sha1(Files::read(work.filePath(DatabaseName)).value_or(std::string()));
    const std::optional<View> last = lastView(deviceRoot);
    // The Kobo wrote the file, and yet it holds what it held before.
    const bool old = last && !sameFile(*last, view) && last->digest == view.digest;
    if (old || !isWhole(work.filePath(DatabaseName))) {
        *errorString = i18n("the Kobo does not show its library as it is now; turn it off completely, turn it on, then connect it again. Nothing was changed");
        return false;
    }
    keepView(deviceRoot, view);
    return true;
}

bool copyDatabase(const std::string &deviceRoot, const std::string &folder, std::string *errorString)
{
    return prepare(deviceRoot, errorString) && copyFiles(deviceRoot, folder, errorString);
}

void remember(const std::string &deviceRoot)
{
    const std::string path = databasePath(deviceRoot);
    const std::optional<std::string> content = Files::read(path);
    if (!content) {
        return;
    }
    View view = viewOf(path);
    view.digest = Checksum::sha1(*content);
    keepView(deviceRoot, view);
}

} // namespace Kobold::KoboStorage
