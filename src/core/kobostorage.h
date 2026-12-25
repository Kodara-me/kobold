// SPDX-License-Identifier: MIT

#pragma once

#include <functional>
#include <string>

// The database of a connected Kobo, seen as the Kobo wrote it (SPEC-KOBO-BOOKS.md §5.1).
//
// Some Kobos keep in memory the parts of their storage that a computer read, and show them again
// at the next connection even though the reading application changed the file since: the computer
// then sees old and new pages mixed. Writing from such a view would damage the database.
namespace Kobold::KoboStorage
{

// Makes the Kobo forget what it kept, by reading other files of its storage.
using Reread = std::function<void(const std::string &deviceRoot)>;
void rereadStorage(const std::string &deviceRoot);

// The Kobo wrote its database since Kobold last saw it: prepare() will take a while.
bool needsReread(const std::string &deviceRoot);

// Reads the storage again when it has to, then checks that the database is whole. Without a
// database, there is nothing to check. False when it cannot be trusted: nothing may be written.
bool prepare(const std::string &deviceRoot, std::string *errorString, const Reread &reread = rereadStorage);

// Copies the database, with its -wal and -shm files, into folder once it is prepared.
bool copyDatabase(const std::string &deviceRoot, const std::string &folder, std::string *errorString);

// To call after writing the database: what it holds now is known.
void remember(const std::string &deviceRoot);

} // namespace Kobold::KoboStorage
