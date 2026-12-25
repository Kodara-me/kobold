// SPDX-License-Identifier: MIT

#pragma once

#include "support/testfiles.h"
#include "base/text.h"

#include <string>

namespace Kobold::Testing
{

// Creates <root>/.kobo/KoboReader.sqlite with a subset of the real content table columns.
// Each row is the SQL tuple (ContentID, ContentType, ReadStatus, ___PercentRead, DateLastRead).
inline void createKoboDatabase(const std::string &root, const StringList &rows)
{
    Files::createFolders(root + "/.kobo");
    const std::string path = root + "/.kobo/KoboReader.sqlite";
    execute(path,
            "CREATE TABLE content (ContentID TEXT NOT NULL, ContentType TEXT NOT NULL, ReadStatus INTEGER, "
            "___PercentRead INTEGER, DateLastRead TEXT, PRIMARY KEY (ContentID))");
    for (const std::string &row : rows) {
        execute(path, "INSERT INTO content VALUES " + row);
    }
}

} // namespace Kobold::Testing
