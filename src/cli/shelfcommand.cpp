// SPDX-License-Identifier: MIT

#include "shelfcommand.h"
#include "base/containers.h"
#include "base/eventloop.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>
#include <vector>

#include "apikeystore.h"
#include "commandline.h"
#include "console.h"
#include "metadatalookup.h"
#include "shelfcovers.h"
#include "shelfedits.h"
#include "shelffolder.h"
#include "exitcode.h"
#include "settings.h"
#include "shelfdatabase.h"
#include "shelflibrary.h"
#include "shelfscanner.h"


namespace Kobold::Cli
{

namespace
{
const std::string Usage =
    "usage: kobold shelf add <name> <folder> | remove <shelf> | rename <shelf> <new name> | scan [<shelf>] | list | series [<shelf>] | books <series> | "
    "show <book or series> | edit <book or series>... --set <field>=<value> --unset <field> | lookup <book or series> [--pick <n>] [--fields <f,...>] | "
    "export <file> | import <file> | create-library [<parent folder>] | set-comicvine-key";

// Fields several books can share in one edit (SPEC-SHELF.md §4.4).
const StringList SharedFields{"series",
                               "authors",
                               "genres",
                               "tags",
                               "ageRating",
                               "publisher",
                               "language",
                               "readingDirection"};

// What an id names: a book, or a series with its key (a one-shot is its book).
struct Target {
    std::optional<ShelfSeries> series;
    std::optional<ShelfBook> book;

    bool isSeries() const
    {
        return series && !book;
    }
};

Target resolve(const ShelfLibrary &library, const std::string &id)
{
    Target target;
    if (const auto found = library.findBook(id)) {
        target.series = found->first;
        target.book = found->second;
    } else if (const auto series = library.findSeries(id)) {
        target.series = series;
        if (series->key.empty() && !series->books.empty()) {
            target.book = series->books.front();
        }
    }
    return target;
}

std::string sourceLabel(const std::string &source)
{
    if (source == "manual") {
        return i18nc("@info value source", "manual");
    }
    if (source == "online") {
        return i18nc("@info value source", "online");
    }
    if (source == "embedded") {
        return i18nc("@info value source", "file");
    }
    if (source == "names") {
        return i18nc("@info value source", "file name");
    }
    if (source == "books") {
        return i18nc("@info value source", "its books");
    }
    return {};
}

std::string seriesValue(const ShelfLibrary &library, const ShelfSeries &series, const std::string &field)
{
    const std::string edited = ShelfMetadata::fieldText(series.edits, field);
    if (!edited.empty()) {
        return edited;
    }
    const KomgaSeries komga = library.toKomgaSeries(series);
    if (field == "name") {
        return series.name;
    }
    if (field == "genres") {
        return Text::join(komga.genres, ", ");
    }
    if (field == "ageRating") {
        return komga.ageRating >= 0 ? std::to_string(komga.ageRating) : std::string();
    }
    if (field == "readingDirection") {
        return komga.readingDirection == "RIGHT_TO_LEFT" ? "rtl" : std::string();
    }
    return {};
}

std::string seriesSource(const ShelfDatabase &database, const ShelfSeries &series, const std::string &field)
{
    const SeriesEdit edit = database.seriesEdit(series.shelfId, series.key);
    if (ShelfMetadata::hasField(edit.manual, field)) {
        return "manual";
    }
    if (ShelfMetadata::hasField(edit.online, field)) {
        return "online";
    }
    return "books";
}

void printField(const std::string &field, const std::string &value, const std::string &source)
{
    const std::string text = Text::length(value) > 100 ? Text::left(value, 97) + "…" : value;
    printLine(formatted("  %1 %2%3", Text::padded(std::string(field + ':'), 18), text.empty() ? "-" : text, source.empty() || value.empty() ? std::string() : formatted("  [%1]", sourceLabel(source))));
}

int show(const ShelfDatabase &database, const ShelfLibrary &library, const Target &target)
{
    if (target.book) {
        const ShelfBook &book = *target.book;
        const auto shelf = database.shelf(book.shelfId);
        printLine(i18n("File: %1", Files::joined(shelf ? shelf->path : std::string(), book.path)));
        const BookMetadata metadata = book.effective();
        for (const std::string &field : ShelfMetadata::bookFields()) {
            printField(field, ShelfMetadata::fieldText(metadata, field), book.sourceOf(field));
        }
        return Success;
    }
    const ShelfSeries &series = *target.series;
    printLine(i18np("Series %2: 1 book", "Series %2: %1 books", series.books.size(), series.id));
    for (const std::string &field : ShelfMetadata::seriesFields()) {
        printField(field, seriesValue(library, series, field), seriesSource(database, series, field));
    }
    return Success;
}

int editTargets(ShelfDatabase *database, const ShelfLibrary &library, const StringList &ids, const ShelfCommandOptions &options)
{
    if (ids.empty() || (options.sets.empty() && options.unsets.empty())) {
        printError(i18n("usage: kobold shelf edit <book or series>... --set <field>=<value> --unset <field>"));
        return UsageError;
    }
    std::vector<Target> targets;
    for (const std::string &id : ids) {
        const Target target = resolve(library, id);
        if (!target.series) {
            printError(i18n("no book or series %1 (see kobold shelf series and books)", id));
            return UsageError;
        }
        targets.push_back(target);
    }
    const bool series = targets.front().isSeries();
    if (series && targets.size() > 1) {
        printError(i18n("edit one series at a time"));
        return UsageError;
    }
    if (std::any_of(targets.cbegin(), targets.cend(), [](const Target &target) {
            return target.isSeries();
        }) && !series) {
        printError(i18n("edit either books or one series"));
        return UsageError;
    }
    const StringList allowed = series ? ShelfMetadata::seriesFields() : targets.size() > 1 ? SharedFields : ShelfMetadata::bookFields();

    BookMetadata bookValues;
    SeriesMetadata seriesValues;
    StringList fields;
    for (const std::string &set : options.sets) {
        const std::string field = Text::trimmed(set.substr(0, set.find('=')));
        const std::string value = contains(set, '=') ? set.substr(set.find('=') + 1) : std::string();
        if (!contains(set, '=') || !contains(allowed, field)) {
            printError(i18n("cannot set \"%1\"; the fields are: %2", field, Text::join(allowed, ", ")));
            return UsageError;
        }
        const bool valid = series ? ShelfMetadata::setFieldText(&seriesValues, field, value) : ShelfMetadata::setFieldText(&bookValues, field, value);
        if (!valid) {
            printError(i18n("\"%1\" is not a valid value for %2", value, field));
            return UsageError;
        }
        fields.push_back(field);
    }
    for (const std::string &field : options.unsets) {
        if (!contains(allowed, field)) {
            printError(i18n("cannot set \"%1\"; the fields are: %2", field, Text::join(allowed, ", ")));
            return UsageError;
        }
    }

    std::string error;
    bool ok = false;
    if (series) {
        const ShelfSeries &item = *targets.front().series;
        ok = ShelfEdits::setSeriesFields(database, item.shelfId, item.key, ShelfEdits::Layer::Manual, seriesValues, fields, options.unsets, &error);
    } else {
        std::vector<std::int64_t> bookIds;
        for (const Target &target : targets) {
            bookIds.push_back(target.book->id);
        }
        ok = ShelfEdits::setBookFields(database, bookIds, ShelfEdits::Layer::Manual, bookValues, fields, options.unsets, &error);
    }
    if (!ok) {
        printError(error);
        return UsageError;
    }
    printLine(i18np("Saved for 1 book.", "Saved for %1 books.", series ? targets.front().series->books.size() : targets.size()));
    printLine(i18n("Books already on a Kobo are copied again at the next sync when what the Kobo shows changed."));
    return Success;
}

// Runs an asynchronous call to its end.
template<typename Call>
void waitFor(Call call)
{
    runToEnd([&call](const std::function<void(int)> &finished) {
        call([finished]() {
            finished(Success);
        });
    });
}

int lookup(Settings *, ShelfDatabase *database, const ShelfLibrary &library, const std::string &id, const ShelfCommandOptions &options)
{
    const Target target = resolve(library, id);
    if (!target.series) {
        printError(i18n("no book or series %1 (see kobold shelf series and books)", id));
        return UsageError;
    }
    const bool series = target.isSeries();
    const ShelfBook sample = target.book ? *target.book : target.series->books.front();
    const BookMetadata current = sample.effective();
    LookupQuery query;
    query.series = series;
    query.comic = sample.mediaType != "application/epub+zip" && sample.mediaType != "application/pdf";
    if (series) {
        query.title = target.series->name;
    } else {
        query.isbn = current.isbn;
        query.title = query.comic && !current.series.empty() && current.number
            ? formatted("%1 %2", current.series, Text::fromDouble(*current.number))
            : current.title;
        query.author = wordAt(current.authors, 0);
    }

    MetadataLookup lookup(options.httpClient);
    const std::string testUrl = Files::environment("KOBOLD_LOOKUP_URL");
    if (!testUrl.empty()) {
        for (const char *source : {"openlibrary", "openlibrary-covers", "google", "comicvine"}) {
            lookup.setBaseUrl(source, Url::parse(testUrl));
        }
    }
    // KOBOLD_COMICVINE_KEY, even empty, replaces the keychain (scripts and tests).
    if (query.comic && Files::environmentIsSet("KOBOLD_COMICVINE_KEY")) {
        lookup.setComicVineKey(Files::environment("KOBOLD_COMICVINE_KEY"));
    } else if (query.comic) {
        ApiKeyStore store(ApiKeyStore::DefaultService, ApiKeyStore::ComicVineKey);
        waitFor([&](auto done) {
            store.read([&, done](const ApiKeyStore::Result &result) {
                if (result.status == ApiKeyStore::Result::Status::Ok) {
                    lookup.setComicVineKey(result.apiKey);
                } else {
                    printLine(i18n("No ComicVine key (kobold shelf set-comicvine-key): searching book sources."));
                }
                done();
            });
        });
    }

    printLine(i18n("Searching for \"%1\"…", query.isbn.empty() ? query.title : query.isbn));
    std::vector<LookupResult> results;
    std::string error;
    waitFor([&](auto done) {
        lookup.search(query, [&, done](const std::vector<LookupResult> &found, const std::string &message) {
            results = found;
            error = message;
            done();
        });
    });
    if (results.empty()) {
        printError(error.empty() ? i18n("nothing found") : error);
        return KomgaFailure;
    }
    for (std::size_t i = 0; i < results.size(); ++i) {
        printLine(formatted("  %1. %2", i + 1, results.at(i).label));
    }
    int pick = options.pick;
    if (pick == 0) {
        if (!isInteractive()) {
            printError(i18n("pass --pick <n> to choose a result"));
            return UsageError;
        }
        pick = int(Text::toInteger(readLine(i18n("Result to use (1-%1, empty to cancel): ", results.size()))).value_or(0));
        if (pick == 0) {
            printLine(i18n("Nothing was changed."));
            return Success;
        }
    }
    if (pick < 1 || std::size_t(pick) > results.size()) {
        printError(i18n("there is no result %1", pick));
        return UsageError;
    }
    const LookupResult &result = results.at(std::size_t(pick) - 1);

    // Field by field: current value, found value (SPEC-SHELF.md §4.3).
    StringList offered;
    const StringList candidates = series ? ShelfMetadata::seriesFields() : ShelfMetadata::bookFields();
    for (const std::string &field : candidates) {
        const std::string found = field == "cover" ? (result.coverUrl.isValid() ? result.coverUrl.toString() : std::string())
            : series                                          ? ShelfMetadata::fieldText(result.series, field)
                                                              : ShelfMetadata::fieldText(result.metadata, field);
        if (found.empty()) {
            continue;
        }
        const std::string now = series ? seriesValue(library, *target.series, field) : ShelfMetadata::fieldText(current, field);
        offered.push_back(field);
        printLine(formatted("  %1 %2", Text::padded(std::string(field + ':'), 18), now.empty() ? "-" : Text::left(now, 60)));
        printLine(formatted("  %1 → %2", Text::padded(std::string(), 18), Text::left(found, 60)));
    }
    if (offered.empty()) {
        printLine(i18n("This result brings nothing new."));
        return Success;
    }
    StringList chosen = options.fields;
    if (chosen.empty()) {
        if (!isInteractive()) {
            printError(i18n("pass --fields <field,...> or --fields all to choose the fields"));
            return UsageError;
        }
        chosen = Text::splitNonEmpty(readLine(i18n("Fields to apply (names separated by commas, all, empty to cancel): ")), ',');
    }
    for (std::string &field : chosen) {
        field = Text::trimmed(field);
    }
    if (chosen == StringList{"all"}) {
        chosen = offered;
    }
    for (const std::string &field : chosen) {
        if (!contains(offered, field)) {
            printError(i18n("this result has no %1; it offers: %2", field, Text::join(offered, ", ")));
            return UsageError;
        }
    }
    if (chosen.empty()) {
        printLine(i18n("Nothing was changed."));
        return Success;
    }

    BookMetadata bookValues = result.metadata;
    SeriesMetadata seriesValues = result.series;
    if (contains(chosen, "cover")) {
        std::string image;
        waitFor([&](auto done) {
            lookup.fetchCover(result.coverUrl, [&, done](const std::string &data) {
                image = data;
                done();
            });
        });
        const std::string stored = ShelfCovers::storeImage(image, &error);
        if (stored.empty()) {
            printWarning(i18n("the cover could not be downloaded: %1", error));
            std::erase(chosen, "cover");
        }
        bookValues.coverImage = stored;
        bookValues.coverPage = -1;
        seriesValues.coverImage = stored;
    }

    bool ok = false;
    if (series) {
        const ShelfSeries &item = *target.series;
        ok = ShelfEdits::setSeriesFields(database, item.shelfId, item.key, ShelfEdits::Layer::Online, seriesValues, chosen, {}, &error);
        // The series' genres and age can go to every volume (SPEC-SHELF.md §4.3).
        StringList shared;
        for (const std::string field : {"genres", "ageRating"}) {
            if (contains(chosen, field)) {
                shared.push_back(field);
            }
        }
        if (ok && !shared.empty() && (options.yes || (isInteractive() && isYes(readLine(i18n("Copy %1 to every volume? [y/N] ", Text::join(shared, ", "))))))) {
            BookMetadata copied;
            copied.genres = seriesValues.genres;
            copied.ageRating = seriesValues.ageRating;
            std::vector<std::int64_t> bookIds;
            for (const ShelfBook &book : item.books) {
                bookIds.push_back(book.id);
            }
            ok = ShelfEdits::setBookFields(database, bookIds, ShelfEdits::Layer::Online, copied, shared, {}, &error);
        }
    } else {
        ok = ShelfEdits::setBookFields(database, {target.book->id}, ShelfEdits::Layer::Online, bookValues, chosen, {}, &error);
    }
    if (!ok) {
        printError(error);
        return UsageError;
    }
    printLine(i18n("Applied: %1.", Text::join(chosen, ", ")));
    return Success;
}

int setComicVineKey()
{
    const std::string key = Text::trimmed((isInteractive() ? readSecret(i18n("ComicVine API key (empty to remove): ")) : readLine(std::string())));
    ApiKeyStore store(ApiKeyStore::DefaultService, ApiKeyStore::ComicVineKey);
    int code = Success;
    waitFor([&](auto done) {
        const auto finished = [&, done](const ApiKeyStore::Result &result) {
            if (result.status == ApiKeyStore::Result::Status::Error) {
                printError(result.errorString);
                code = UsageError;
            } else {
                printLine(key.empty() ? i18n("ComicVine key removed.") : i18n("ComicVine key stored in the keychain."));
            }
            done();
        };
        if (key.empty()) {
            store.remove(finished);
        } else {
            store.write(key, finished);
        }
    });
    return code;
}

std::optional<Shelf> findShelf(const ShelfDatabase &database, const std::string &nameOrId)
{
    for (const Shelf &shelf : database.shelves()) {
        if (Text::compareIgnoringCase(shelf.name, nameOrId) == 0 || std::to_string(shelf.id) == nameOrId) {
            return shelf;
        }
    }
    return std::nullopt;
}

std::string volume(const std::optional<double> &number)
{
    return number ? Text::localNumber(*number) : "-";
}

// Scans one shelf, printing progress on one line; returns the exit code.
int scan(ShelfDatabase *database, const Shelf &shelf)
{
    printLine(i18n("Scanning %1 (%2)…", shelf.name, shelf.path));
    ShelfScanner scanner(database);
    ShelfScanReport result;
    runToEnd([&](const std::function<void(int)> &finished) {
        scanner.finished.connect([&result, finished](const ShelfScanReport &report) {
            result = report;
            finished(Success);
        });
        scanner.scan(shelf.id);
    });
    if (!result.ok) {
        printError(result.errorString);
        return result.unavailable ? DeviceError : UsageError;
    }
    printLine(i18n("%1: %2 new, %3 changed, %4 moved, %5 missing, %6 forgotten, %7 unchanged.",
                   shelf.name,
                   result.added,
                   result.updated,
                   result.moved,
                   result.missing,
                   result.forgotten,
                   result.unchanged));
    return Success;
}
}

int runShelfCommand(Settings *settings, const StringList &arguments, const ShelfCommandOptions &options)
{
    const bool unlocked = options.unlocked;
    ShelfDatabase database;
    std::string error;
    if (!database.open(&error)) {
        printError(error);
        return UsageError;
    }
    ShelfLibrary library(&database);
    const ParentalRules rules = settings->parentalRules();
    const auto hidden = [&](const ShelfSeries &series) {
        return !unlocked && rules.isAdult(library.toKomgaSeries(series));
    };

    const std::string action = wordAt(arguments, 0);
    const StringList rest = wordsFrom(arguments, 1);

    if (action == "add" && rest.size() == 2) {
        const auto shelf = database.addShelf(rest.at(0), rest.at(1), &error);
        if (!shelf) {
            printError(error);
            return UsageError;
        }
        printLine(i18n("Shelf %1 added.", shelf->name));
        return scan(&database, *shelf);
    }
    if ((action == "remove" && rest.size() == 1) || (action == "rename" && rest.size() == 2)) {
        const auto shelf = findShelf(database, rest.at(0));
        if (!shelf) {
            printError(i18n("no shelf named \"%1\"", rest.at(0)));
            return UsageError;
        }
        if (action == "remove") {
            database.removeShelf(shelf->id);
            printLine(i18n("Shelf %1 removed; its files were not touched.", shelf->name));
            return Success;
        }
        if (!database.renameShelf(shelf->id, rest.at(1), &error)) {
            printError(error);
            return UsageError;
        }
        printLine(i18n("Shelf %1 renamed to %2.", shelf->name, rest.at(1)));
        return Success;
    }
    if (action == "scan" && rest.size() <= 1) {
        std::vector<Shelf> shelves = database.shelves();
        if (!rest.empty()) {
            const auto shelf = findShelf(database, rest.at(0));
            if (!shelf) {
                printError(i18n("no shelf named \"%1\"", rest.at(0)));
                return UsageError;
            }
            shelves = {*shelf};
        }
        int code = Success;
        for (const Shelf &shelf : shelves) {
            code = std::max(code, scan(&database, shelf));
        }
        return code;
    }
    if (action == "list" && rest.empty()) {
        const std::vector<Shelf> shelves = database.shelves();
        if (shelves.empty()) {
            printLine(i18n("No shelves. Add one with: kobold shelf add <name> <folder>"));
        }
        for (const Shelf &shelf : shelves) {
            const std::string state = Files::isFolder(shelf.path) ? i18np("1 book", "%1 books", database.books(shelf.id).size())
                                                                : i18n("unavailable (is the share mounted?)");
            printLine(formatted("  %1  %2  %3  %4", Text::padded(std::to_string(shelf.id), 4), Text::padded(shelf.name, 20), shelf.path, state));
        }
        return Success;
    }
    if (action == "series" && rest.size() <= 1) {
        std::vector<Shelf> shelves = database.shelves();
        if (!rest.empty()) {
            const auto shelf = findShelf(database, rest.at(0));
            if (!shelf) {
                printError(i18n("no shelf named \"%1\"", rest.at(0)));
                return UsageError;
            }
            shelves = {*shelf};
        }
        for (const Shelf &shelf : shelves) {
            printLine(formatted("## %1", shelf.name));
            for (const ShelfSeries &series : library.series(shelf.id)) {
                if (hidden(series)) {
                    continue;
                }
                printLine(formatted("  %1  %2  %3", Text::padded(series.id, 28), Text::padded(series.name, 40), i18np("1 book", "%1 books", series.books.size())));
            }
        }
        return Success;
    }
    if (action == "books" && !rest.empty()) {
        const std::string wanted = Text::join(rest, " ");
        for (const Shelf &shelf : database.shelves()) {
            for (const ShelfSeries &series : library.series(shelf.id)) {
                if (series.id != wanted && Text::compareIgnoringCase(series.name, wanted) != 0) {
                    continue;
                }
                if (hidden(series)) {
                    break;
                }
                printLine(formatted("## %1", series.name));
                for (const ShelfBook &book : series.books) {
                    const BookMetadata metadata = book.effective();
                    printLine(formatted("  %1  %2  %3", Text::padded(ShelfLibrary::bookId(book.shelfId, book.id), 14), Text::padded(volume(metadata.number), 5), metadata.title));
                }
                return Success;
            }
        }
        printError(i18n("no series named \"%1\"", wanted));
        return UsageError;
    }
    if (action == "show" && rest.size() == 1) {
        const Target target = resolve(library, rest.at(0));
        if (!target.series || hidden(*target.series)) {
            printError(i18n("no book or series %1 (see kobold shelf series and books)", rest.at(0)));
            return UsageError;
        }
        return show(database, library, target);
    }
    if (action == "edit" || action == "lookup") {
        for (const std::string &id : rest) {
            const Target target = resolve(library, id);
            if (target.series && hidden(*target.series)) {
                printError(i18n("no book or series %1 (see kobold shelf series and books)", id));
                return UsageError;
            }
        }
        if (action == "edit") {
            return editTargets(&database, library, rest, options);
        }
        if (rest.size() != 1) {
            printError(Usage);
            return UsageError;
        }
        return lookup(settings, &database, library, rest.at(0), options);
    }
    if (action == "export" && rest.size() == 1) {
        if (!ShelfEdits::exportEdits(database, rest.at(0), &error)) {
            printError(error);
            return UsageError;
        }
        printLine(i18n("Edits exported to %1.", rest.at(0)));
        return Success;
    }
    if (action == "import" && rest.size() == 1) {
        const ShelfEdits::ImportReport report = ShelfEdits::importEdits(&database, rest.at(0));
        if (!report.ok) {
            printError(report.errorString);
            return UsageError;
        }
        printLine(i18n("Imported: %1 book(s), %2 series; %3 book(s) not found on these shelves.", report.books, report.series, report.unmatched));
        return Success;
    }
    if (action == "create-library" && rest.size() <= 1) {
        const auto shelf = ShelfFolder::createLibrary(&database, rest.empty() ? ShelfFolder::defaultParent() : rest.at(0), &error);
        if (!shelf) {
            printError(error);
            return UsageError;
        }
        printLine(i18n("Shelf %1 created in %2. Put books there, then: kobold shelf scan", shelf->name, shelf->path));
        return Success;
    }
    if (action == "set-comicvine-key" && rest.empty()) {
        return setComicVineKey();
    }
    printError(Usage);
    return UsageError;
}

} // namespace Kobold::Cli
