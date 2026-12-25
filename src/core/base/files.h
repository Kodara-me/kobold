// SPDX-License-Identifier: MIT

#pragma once

#include "datetime.h"
#include "text.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Paths are UTF-8 text, '/' separated. Nothing here throws: a failure is a false or empty
// result, and lastError() says why.
namespace Kobold::Files
{

// folder/name; name itself when it is absolute or when there is no folder.
std::string joined(std::string_view folder, std::string_view name);
// "a/b" for "a/b/c.epub"; "." without a folder.
std::string parentOf(std::string_view path);
std::string nameOf(std::string_view path);
// Without the last extension: "Book.kepub" for "Book.kepub.epub".
std::string baseNameOf(std::string_view path);
// Without the dot: "epub".
std::string extensionOf(std::string_view path);
// Without "." and "..", as text only.
std::string cleaned(std::string_view path);
std::string absolute(std::string_view path);
// Links resolved; empty when the path does not exist.
std::string canonical(std::string_view path);

bool exists(const std::string &path);
bool isFile(const std::string &path);
bool isFolder(const std::string &path);
// 0 when the file does not exist.
std::int64_t size(const std::string &path);
DateTime modified(const std::string &path);
// Bytes a user can still write on the volume of the path; -1 when unknown.
std::int64_t availableSpace(const std::string &path);

struct Entries {
    bool files = true;
    bool folders = false;
    bool hidden = false;
};
// Sorted names, without "." and "..".
StringList entries(const std::string &folder, Entries which = {});

bool createFolders(const std::string &path);
// True as well when there is nothing to remove.
bool remove(const std::string &path);
bool removeAll(const std::string &path);
// Refuses to replace an existing file, on every file system.
bool rename(const std::string &from, const std::string &to);
// Refuses to replace an existing file. A copy that fails leaves nothing behind.
bool copy(const std::string &from, const std::string &to);

std::optional<std::string> read(const std::string &path);
// The first count bytes.
std::optional<std::string> readStart(const std::string &path, std::size_t count);
// Replaces the file in one step, once its content is on the device: a Kobo can be unplugged at
// any time, and must not be left with an empty file. A new private file is only readable by the user.
enum class Access {
    Usual,
    Private,
};
bool writeAtomically(const std::string &path, std::string_view content, Access access = Access::Usual);
// Flushes a file, or the names in a folder, to the device.
bool flush(const std::string &path);
void flushFolder(const std::string &path);

// Why the last operation of this thread failed, in the user's language.
std::string lastError();

// The program's path in PATH, or empty.
std::string findProgram(const std::string &name);
bool inputIsTerminal();
std::string environment(const char *name);
bool environmentIsSet(const char *name);

// The user's folders, from the XDG variables.
std::string homeFolder();
std::string configFolder();
std::string dataFolder();
std::string cacheFolder();
std::string temporaryFolder();
std::string documentsFolder();

// A folder removed with everything in it at the end of its life.
class TemporaryFolder
{
public:
    // Its name starts with prefix.
    explicit TemporaryFolder(std::string_view prefix = "kobold-");
    ~TemporaryFolder();
    TemporaryFolder(const TemporaryFolder &) = delete;
    TemporaryFolder &operator=(const TemporaryFolder &) = delete;

    bool isValid() const
    {
        return !m_path.empty();
    }
    const std::string &path() const
    {
        return m_path;
    }
    std::string filePath(std::string_view name) const
    {
        return joined(m_path, name);
    }

private:
    std::string m_path;
};

} // namespace Kobold::Files
