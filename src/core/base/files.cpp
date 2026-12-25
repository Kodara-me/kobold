// SPDX-License-Identifier: MIT

#include "files.h"

#include <glib.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>

namespace fs = std::filesystem;

namespace Kobold::Files
{

namespace
{
thread_local int t_error = 0;

bool succeeded(const std::error_code &error)
{
    t_error = error.value();
    return !error;
}

bool failedWith(int error)
{
    t_error = error;
    return false;
}

class Descriptor
{
public:
    explicit Descriptor(int descriptor)
        : m_descriptor(descriptor)
    {
    }
    ~Descriptor()
    {
        close();
    }
    Descriptor(const Descriptor &) = delete;
    Descriptor &operator=(const Descriptor &) = delete;

    int get() const
    {
        return m_descriptor;
    }
    bool close()
    {
        const int descriptor = m_descriptor;
        m_descriptor = -1;
        return descriptor < 0 || ::close(descriptor) == 0;
    }

private:
    int m_descriptor;
};

bool writeAll(int descriptor, std::string_view content)
{
    while (!content.empty()) {
        const ssize_t written = ::write(descriptor, content.data(), content.size());
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            return failedWith(errno);
        }
        content.remove_prefix(std::size_t(written));
    }
    return true;
}

std::string xdgFolder(const char *variable, const char *underHome)
{
    const std::string folder = environment(variable);
    // The specification has relative paths ignored.
    return folder.starts_with('/') ? folder : joined(homeFolder(), underHome);
}
}

std::string joined(std::string_view folder, std::string_view name)
{
    if (folder.empty() || name.starts_with('/')) {
        return std::string(name);
    }
    std::string path(folder);
    if (!path.ends_with('/')) {
        path += '/';
    }
    return path.append(name);
}

std::string parentOf(std::string_view path)
{
    const std::size_t slash = path.rfind('/');
    if (slash == std::string_view::npos) {
        return ".";
    }
    return std::string(slash == 0 ? "/" : path.substr(0, slash));
}

std::string nameOf(std::string_view path)
{
    const std::size_t slash = path.rfind('/');
    return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
}

std::string baseNameOf(std::string_view path)
{
    const std::string name = nameOf(path);
    return name.substr(0, name.rfind('.'));
}

std::string extensionOf(std::string_view path)
{
    const std::string name = nameOf(path);
    const std::size_t dot = name.rfind('.');
    return dot == std::string::npos ? std::string() : name.substr(dot + 1);
}

std::string cleaned(std::string_view path)
{
    if (path.empty()) {
        return {};
    }
    std::string result = fs::path(path).lexically_normal().string();
    while (result.size() > 1 && result.ends_with('/')) {
        result.pop_back();
    }
    return result;
}

std::string absolute(std::string_view path)
{
    std::error_code error;
    const fs::path result = fs::absolute(fs::path(path), error);
    return error ? std::string(path) : cleaned(result.string());
}

std::string canonical(std::string_view path)
{
    std::error_code error;
    const fs::path result = path.empty() ? fs::path() : fs::canonical(fs::path(path), error);
    return error ? std::string() : result.string();
}

bool exists(const std::string &path)
{
    std::error_code error;
    return !path.empty() && fs::exists(path, error);
}

bool isFile(const std::string &path)
{
    std::error_code error;
    return !path.empty() && fs::is_regular_file(path, error);
}

bool isFolder(const std::string &path)
{
    std::error_code error;
    return !path.empty() && fs::is_directory(path, error);
}

std::int64_t size(const std::string &path)
{
    std::error_code error;
    const auto bytes = fs::file_size(path, error);
    return error ? 0 : std::int64_t(bytes);
}

DateTime modified(const std::string &path)
{
    struct stat status{};
    if (::stat(path.c_str(), &status) != 0) {
        return {};
    }
    return DateTime::fromMilliseconds(std::int64_t(status.st_mtim.tv_sec) * 1000 + status.st_mtim.tv_nsec / 1'000'000);
}

std::int64_t availableSpace(const std::string &path)
{
    struct statvfs status{};
    if (::statvfs(path.c_str(), &status) != 0) {
        return -1;
    }
    return std::int64_t(status.f_bavail) * std::int64_t(status.f_frsize);
}

StringList entries(const std::string &folder, Entries which)
{
    StringList names;
    std::error_code error;
    for (fs::directory_iterator iterator(folder, error), end; !error && iterator != end; iterator.increment(error)) {
        std::string name = iterator->path().filename().string();
        std::error_code ignored;
        const bool isFolder = iterator->is_directory(ignored);
        if ((isFolder ? which.folders : which.files) && (which.hidden || !name.starts_with('.'))) {
            names.push_back(std::move(name));
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

bool createFolders(const std::string &path)
{
    std::error_code error;
    fs::create_directories(path, error);
    return succeeded(error) && isFolder(path);
}

bool remove(const std::string &path)
{
    std::error_code error;
    fs::remove(path, error);
    return succeeded(error);
}

bool removeAll(const std::string &path)
{
    std::error_code error;
    if (!path.empty()) {
        fs::remove_all(path, error);
    }
    return succeeded(error);
}

bool rename(const std::string &from, const std::string &to)
{
    // On a file system that ignores case, a change of case names the same file.
    std::error_code error;
    if (exists(to) && !fs::equivalent(from, to, error)) {
        return failedWith(EEXIST);
    }
    return ::rename(from.c_str(), to.c_str()) == 0 || failedWith(errno);
}

bool copy(const std::string &from, const std::string &to)
{
    Descriptor source(::open(from.c_str(), O_RDONLY | O_CLOEXEC));
    if (source.get() < 0) {
        return failedWith(errno);
    }
    Descriptor target(::open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666));
    if (target.get() < 0) {
        return failedWith(errno);
    }
    const auto abandon = [&to](int error) {
        ::unlink(to.c_str());
        return failedWith(error);
    };
    std::string buffer(std::size_t(1) << 18, '\0');
    for (;;) {
        const ssize_t count = ::read(source.get(), buffer.data(), buffer.size());
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count < 0) {
            return abandon(errno);
        }
        if (count == 0) {
            break;
        }
        if (!writeAll(target.get(), std::string_view(buffer).substr(0, std::size_t(count)))) {
            return abandon(t_error);
        }
    }
    return target.close() || abandon(errno);
}

std::optional<std::string> read(const std::string &path)
{
    return readStart(path, std::string::npos);
}

std::optional<std::string> readStart(const std::string &path, std::size_t count)
{
    const Descriptor file(::open(path.c_str(), O_RDONLY | O_CLOEXEC));
    if (file.get() < 0) {
        failedWith(errno);
        return std::nullopt;
    }
    std::string content;
    std::string buffer(std::size_t(1) << 16, '\0');
    while (content.size() < count) {
        const ssize_t received = ::read(file.get(), buffer.data(), std::min(buffer.size(), count - content.size()));
        if (received < 0 && errno == EINTR) {
            continue;
        }
        if (received < 0) {
            failedWith(errno);
            return std::nullopt;
        }
        if (received == 0) {
            break;
        }
        content.append(buffer, 0, std::size_t(received));
    }
    return content;
}

bool writeAtomically(const std::string &path, std::string_view content, Access access)
{
    // A link keeps pointing to the file it names.
    const std::string resolved = canonical(path);
    const std::string target = resolved.empty() ? path : resolved;
    std::string temporary = target + ".XXXXXX";
    Descriptor file(::mkostemp(temporary.data(), O_CLOEXEC));
    if (file.get() < 0) {
        return failedWith(errno);
    }
    struct stat status{};
    mode_t mode = 0;
    if (::stat(target.c_str(), &status) == 0) {
        mode = status.st_mode & 07777;
    } else if (access == Access::Private) {
        mode = 0600;
    } else {
        const mode_t mask = ::umask(0);
        ::umask(mask);
        mode = 0666 & ~mask;
    }
    // A Kobo's file system has no permissions to set.
    [[maybe_unused]] const int ignored = ::fchmod(file.get(), mode);

    if (!writeAll(file.get(), content) || (::fsync(file.get()) != 0 && !failedWith(errno)) || (!file.close() && !failedWith(errno))
        || (::rename(temporary.c_str(), target.c_str()) != 0 && !failedWith(errno))) {
        const int error = t_error;
        ::unlink(temporary.c_str());
        return failedWith(error);
    }
    flushFolder(parentOf(target));
    return true;
}

bool flush(const std::string &path)
{
    const Descriptor file(::open(path.c_str(), O_RDONLY | O_CLOEXEC));
    return (file.get() >= 0 && ::fsync(file.get()) == 0) || failedWith(errno);
}

void flushFolder(const std::string &path)
{
    const Descriptor folder(::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (folder.get() >= 0) {
        ::fsync(folder.get());
    }
}

std::string lastError()
{
    return Text::validUtf8(g_strerror(t_error));
}

std::string findProgram(const std::string &name)
{
    const std::unique_ptr<char, decltype(&g_free)> path(g_find_program_in_path(name.c_str()), &g_free);
    return path ? std::string(path.get()) : std::string();
}

bool inputIsTerminal()
{
    return ::isatty(STDIN_FILENO) == 1;
}

std::string environment(const char *name)
{
    const char *const value = std::getenv(name);
    return value ? value : "";
}

bool environmentIsSet(const char *name)
{
    return std::getenv(name) != nullptr;
}

std::string homeFolder()
{
    return g_get_home_dir();
}

std::string configFolder()
{
    return xdgFolder("XDG_CONFIG_HOME", ".config");
}

std::string dataFolder()
{
    return xdgFolder("XDG_DATA_HOME", ".local/share");
}

std::string cacheFolder()
{
    return xdgFolder("XDG_CACHE_HOME", ".cache");
}

std::string documentsFolder()
{
    const char *const folder = g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS);
    return folder ? folder : joined(homeFolder(), "Documents");
}

std::string temporaryFolder()
{
    const std::string folder = environment("TMPDIR");
    return folder.empty() ? "/tmp" : cleaned(folder);
}

TemporaryFolder::TemporaryFolder(std::string_view prefix)
{
    std::string path = joined(temporaryFolder(), std::string(prefix) + "XXXXXX");
    if (::mkdtemp(path.data())) {
        m_path = path;
    } else {
        t_error = errno;
    }
}

TemporaryFolder::~TemporaryFolder()
{
    removeAll(m_path);
}

} // namespace Kobold::Files
