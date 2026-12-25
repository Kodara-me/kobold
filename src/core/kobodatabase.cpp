// SPDX-License-Identifier: MIT

#include "kobodatabase.h"
#include "base/database.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>
#include "base/logging.h"


namespace Kobold::KoboDatabase
{

namespace
{
const std::string DatabaseRelativePath = ".kobo/KoboReader.sqlite";

bool copyDatabase(const std::string &source, const std::string &destination, std::string *errorString)
{
    Files::remove(destination);
    if (!Files::copy(source, destination)) {
        *errorString = i18n("cannot copy %1", source);
        return false;
    }
    // Pending writes may sit in the write-ahead log; copy it alongside.
    for (const std::string suffix : {"-wal", "-shm"}) {
        Files::remove(destination + suffix);
        if (Files::exists(source + suffix) && !Files::copy(source + suffix, destination + suffix)) {
            *errorString = i18n("cannot copy %1", source + suffix);
            return false;
        }
    }
    return true;
}
}

DateTime parseDate(const std::string &value)
{
    return DateTime::fromIso(Text::trimmed(value));
}

Result readSideloadedBooks(const std::string &deviceRoot, const std::string &workDirectory)
{
    Result result;
    const std::string source = Files::joined(deviceRoot, DatabaseRelativePath);
    const std::string copy = Files::joined(workDirectory, "KoboReader.sqlite");
    if (!Files::exists(source)) {
        result.errorString = i18n("%1 not found", source);
        return result;
    }
    if (!copyDatabase(source, copy, &result.errorString)) {
        return result;
    }

    Database database;
    if (!database.open(copy, Database::Mode::ReadOnly)) {
        result.errorString = i18n("cannot open the Kobo database: %1", database.lastError());
        return result;
    }
    Query query(database,
                "SELECT ContentID, ReadStatus, ___PercentRead, DateLastRead FROM content WHERE ContentType = '6' AND ContentID LIKE ? || '%'");
    query.bind(SideloadedPrefix);
    while (query.next()) {
        KoboReadingState state;
        state.contentId = query.text(0);
        // LIKE ignores case; the prefix is always written the same way.
        state.path = state.contentId.substr(SideloadedPrefix.size());
        state.readStatus = int(query.integer(1));
        state.percentRead = int(query.integer(2));
        state.lastRead = parseDate(query.text(3));
        result.books.push_back(state);
    }
    if (query.failed()) {
        result.books.clear();
        result.errorString = i18n("cannot read the Kobo database: %1", database.lastError());
        return result;
    }
    result.ok = true;
    Log::debug(Log::Category::Progress, "sideloaded books in the Kobo database: %1", result.books.size());
    return result;
}

} // namespace Kobold::KoboDatabase
