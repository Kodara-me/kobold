// SPDX-License-Identifier: MIT

#pragma once

#include "support/testfiles.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>

namespace Kobold::Testing
{

inline const std::string User = "11111111-1111-4111-8111-111111111111";
inline const std::string StoreBook = "22222222-2222-4222-8222-222222222222";
inline const std::string KomgaBook = "0KOMGABOOK001";
inline const std::string KoboldFile = "file:///mnt/onboard/kobold/A - Kobold.kepub.epub";
inline const std::string OtherFile = "file:///mnt/onboard/Books/Other.epub";

// A database with the columns KoboBooks reads, as on an Elipsa 2E.
inline void createKoboBooksDatabase(const std::string &root)
{
    Files::createFolders(root + "/.kobo");
    const std::string path = root + "/.kobo/KoboReader.sqlite";
    const StringList statements{
        "CREATE TABLE user (UserID TEXT NOT NULL, UserDisplayName TEXT)",
        formatted("INSERT INTO user VALUES ('%1', 'reader')", User),
        "CREATE TABLE content (ContentID TEXT NOT NULL, ContentType TEXT NOT NULL, Title TEXT, Attribution TEXT, Series TEXT, "
                       "SeriesNumber TEXT, IsDownloaded BOOL DEFAULT 'true', ReadStatus INTEGER, ___PercentRead INTEGER, DateLastRead TEXT, "
                       "___ExpirationStatus INT, ___UserID TEXT NOT NULL, PRIMARY KEY (ContentID))",
        formatted("INSERT INTO content VALUES ('%1', '6', 'A Soul of Ash and Blood', 'Jennifer L. Armentrout', 'Blood and Ash', '5', "
                  "'false', 0, 0, NULL, 0, '%2')", StoreBook, User),
        formatted("INSERT INTO content VALUES ('%1', '6', 'Lanterns 1', 'Jane Doe', 'Lanterns', '1', 'true', 1, 40, "
                  "'2026-10-16T17:53:01Z', 0, '%2')", KomgaBook, User),
        formatted("INSERT INTO content VALUES ('%1', '6', 'Kobold', 'A', NULL, NULL, 'true', 0, 0, NULL, 0, '')", KoboldFile),
        formatted("INSERT INTO content VALUES ('%1', '6', 'Other', 'B', NULL, NULL, 'true', 2, 100, NULL, 0, '')", OtherFile),
        // Not in My Books: the store catalogue, removed books, chapters.
        "INSERT INTO content VALUES ('33333333-3333-4333-8333-333333333333', '6', 'Catalogue', '', NULL, NULL, 'false', 0, 0, NULL, 0, '')",
        "INSERT INTO content VALUES ('44444444-4444-4444-8444-444444444444', '6', 'Removed', '', NULL, NULL, 'false', 0, 0, NULL, 0, 'removed')",
        formatted("INSERT INTO content VALUES ('%1!!chapter1.xhtml', '9', 'Chapter', '', NULL, NULL, 'true', 0, 0, NULL, 0, '')", KoboldFile),
    };
    for (const std::string &statement : statements) {
        execute(path, statement);
    }
}

} // namespace Kobold::Testing
