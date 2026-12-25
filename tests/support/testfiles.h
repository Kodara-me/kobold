// SPDX-License-Identifier: MIT

#pragma once

#include "base/archive.h"
#include "base/database.h"
#include "base/files.h"
#include "check.h"

#include <filesystem>
#include <string>
#include <vector>

// Files, archives and databases for the tests, all in temporary folders. Each function ends the
// test when it cannot do its work.
namespace Kobold::Testing
{

// Also creates the folder.
inline void writeFile(const std::string &path, const std::string &content = std::string())
{
    Files::createFolders(Files::parentOf(path));
    CHECK_WITH(Files::writeAtomically(path, content), path);
}

inline std::string readFile(const std::string &path)
{
    return Files::read(path).value_or(std::string());
}

// A script standing for an external tool.
inline void writeProgram(const std::string &path, const std::string &content)
{
    writeFile(path, content);
    std::filesystem::permissions(path, std::filesystem::perms::owner_all);
}

struct Entry {
    std::string name;
    std::string content;
};

inline void writeArchive(const std::string &path, const std::vector<Entry> &entries)
{
    Files::createFolders(Files::parentOf(path));
    ZipWriter zip(path);
    for (const Entry &entry : entries) {
        zip.add(entry.name, entry.content);
    }
    CHECK_WITH(zip.close(), path);
}

inline std::string archiveContent(const std::vector<Entry> &entries)
{
    const Files::TemporaryFolder folder;
    writeArchive(folder.filePath("archive.zip"), entries);
    return readFile(folder.filePath("archive.zip"));
}

inline std::string readFromArchive(const std::string &path, const std::string &name)
{
    ZipReader zip(path);
    CHECK_WITH(zip.isValid(), path);
    return zip.read(name).value_or(std::string());
}

// Runs one statement, creating the database when it does not exist.
inline void execute(const std::string &path, const std::string &statement)
{
    Database database;
    CHECK_WITH(database.open(path, Database::Mode::Create), database.lastError());
    CHECK_WITH(database.execute(statement), statement + ": " + database.lastError());
}

// The first column of the first row, or an empty text.
inline std::string selected(const std::string &path, const std::string &statement, const std::string &parameter = std::string())
{
    Database database;
    CHECK_WITH(database.open(path, Database::Mode::ReadOnly), database.lastError());
    Query query(database, statement);
    if (!parameter.empty()) {
        query.bind(parameter);
    }
    return query.next() ? query.text(0) : std::string();
}

inline void setEnvironment(const char *name, const std::string &value)
{
    setenv(name, value.c_str(), 1);
}

} // namespace Kobold::Testing
