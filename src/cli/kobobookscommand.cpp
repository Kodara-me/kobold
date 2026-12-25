// SPDX-License-Identifier: MIT

#include "kobobookscommand.h"
#include "base/containers.h"
#include "base/eventloop.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>
#include <vector>
#include "commandline.h"
#include "console.h"
#include "exitcode.h"
#include "kobotarget.h"
#include "komgaclient.h"
#include "komgasession.h"
#include "parentalfilter.h"

#include "kobobooks.h"
#include "parental.h"
#include "settings.h"


#include <algorithm>

namespace Kobold::Cli
{

namespace
{
const StringList Actions{"books",
                          "hide",
                          "show",
                          "mark-read",
                          "mark-unread",
                          "delete",
                          "history",
                          "undo",
                          "backups",
                          "restore"};

std::string originName(KoboBook::Origin origin)
{
    switch (origin) {
    case KoboBook::Origin::Store:
        return "store";
    case KoboBook::Origin::Komga:
        return "komga";
    case KoboBook::Origin::Kobold:
        return "kobold";
    case KoboBook::Origin::Other:
        break;
    }
    return "other";
}

std::string originLabel(KoboBook::Origin origin)
{
    switch (origin) {
    case KoboBook::Origin::Store:
        return i18nc("@info book origin", "Kobo Store");
    case KoboBook::Origin::Komga:
        return i18nc("@info book origin", "Komga");
    case KoboBook::Origin::Kobold:
        return i18nc("@info book origin", "Kobold");
    case KoboBook::Origin::Other:
        break;
    }
    return i18nc("@info book origin", "Other file");
}

std::string readLabel(int status, int percent)
{
    if (status == 2) {
        return i18nc("@info read status", "finished");
    }
    if (status == 1 || percent > 0) {
        return i18nc("@info read status", "reading (%1%)", percent);
    }
    return i18nc("@info read status", "unread");
}

std::string bookLine(const KoboBook &book)
{
    std::string text = book.title.empty() ? book.path : book.title;
    if (!book.authors.empty()) {
        text += " — " + book.authors;
    }
    if (!book.series.empty()) {
        text += book.seriesNumber >= 0 ? formatted(" (%1 #%2)", book.series, Text::localNumber(book.seriesNumber))
                                       : formatted(" (%1)", book.series);
    }
    return text;
}

// The adult series titles while parental control is locked (SPEC-PARENTAL.md §4).
KoboBooksAdultFilter adultFilter(Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient, bool unlocked)
{
    KoboBooksAdultFilter filter;
    if (unlocked || !settings->parentalRules().enabled) {
        return filter;
    }
    filter.active = true;
    filter.unknown = true;
    // Kept until the answers have returned.
    std::shared_ptr<KomgaClient> session;
    const Lifetime lifetime;
    runToEnd([&](const std::function<void(int)> &finished) {
        openKomgaSession(
            lifetime,
            settings,
            apiKeyStore,
            httpClient,
            [&, finished](const std::shared_ptr<KomgaClient> &client) {
                session = client;
                loadHiddenSeries(lifetime, settings, client.get(), false, [&, finished](const std::vector<KomgaSeries> &adult) {
                    filter.unknown = false;
                    for (const KomgaSeries &series : adult) {
                        filter.titles.insert(foldForComparison(series.title));
                    }
                    finished(Success);
                });
            },
            [finished](int exitCode, const std::string &) {
                finished(exitCode);
            });
    });
    if (filter.unknown) {
        printWarning(i18n("parental control is on and Komga could not be reached: Komga and Kobold books are hidden (--unlock shows them)"));
    }
    return filter;
}

bool confirm(const std::string &question, bool yes)
{
    if (yes) {
        return true;
    }
    if (!isInteractive()) {
        printError(i18n("this changes the Kobo and asks for confirmation; pass --yes to skip it"));
        return false;
    }
    const std::string answer = readLine(question + " [y/N] ");
    if (!isYes(answer)) {
        printLine(i18n("Nothing was changed."));
        return false;
    }
    return true;
}

int reportApply(const KoboBooks::ApplyResult &result)
{
    if (!result.backup.empty()) {
        printLine(i18n("Backup: %1", result.backup));
    }
    if (!result.ok) {
        printError(result.errorString);
        return DeviceError;
    }
    printLine(i18np("1 book changed.", "%1 books changed.", result.changed));
    if (result.changed > 0) {
        printLine(i18n("Eject the Kobo so that it reloads its library (kobold device eject). Undo with: kobold device undo"));
    }
    return Success;
}

// The status and the percentage of "2/100".
int numberAt(const std::string &value, std::size_t index)
{
    return int(Text::toInteger(wordAt(Text::split(value, '/'), index)).value_or(0));
}

std::string valueLabel(const KoboBookHistoryEntry &entry, const std::string &value)
{
    if (entry.field == "series") {
        const StringList parts = Text::split(value, '\x1f');
        if (wordAt(parts, 0).empty()) {
            return i18nc("@info book state", "no series");
        }
        return wordAt(parts, 1).empty() ? wordAt(parts, 0) : i18nc("@info series and number", "%1 #%2", wordAt(parts, 0), wordAt(parts, 1));
    }
    if (entry.field == "deleted") {
        return value.starts_with("deleted:") ? i18nc("@info book state", "deleted") : i18nc("@info book state", "on the Kobo");
    }
    if (entry.field == "visibility") {
        return value == "3" ? i18nc("@info visibility", "hidden") : i18nc("@info visibility", "shown");
    }
    if (entry.field == "file") {
        return value.starts_with(".kobold/hidden/") ? i18nc("@info visibility", "hidden") : i18nc("@info visibility", "shown");
    }
    return readLabel(numberAt(value, 0), numberAt(value, 1));
}

int listBooks(const std::vector<KoboBook> &books, int adultHidden, const KoboBooksCommandOptions &options)
{
    if (!options.origin.empty()
        && !contains(StringList{"store", "komga", "kobold", "other"}, options.origin)) {
        printError(i18n("--origin is one of store, komga, kobold, other"));
        return UsageError;
    }
    const std::string search = foldForComparison(options.search);
    std::vector<KoboBook> shown;
    for (const KoboBook &book : books) {
        if ((options.hiddenOnly && !book.hidden) || (options.visibleOnly && book.hidden)) {
            continue;
        }
        if (!options.origin.empty() && originName(book.origin) != options.origin) {
            continue;
        }
        if (!search.empty() && !contains(foldForComparison(book.title + ' ' + book.authors + ' ' + book.series), search)) {
            continue;
        }
        shown.push_back(book);
    }
    std::sort(shown.begin(), shown.end(), [](const KoboBook &a, const KoboBook &b) {
        const std::string left = a.series.empty() ? a.title : a.series;
        const std::string right = b.series.empty() ? b.title : b.series;
        const int order = Text::compareInLocale(left, right);
        if (order != 0) {
            return order < 0;
        }
        if (a.seriesNumber != b.seriesNumber) {
            return a.seriesNumber < b.seriesNumber;
        }
        return Text::compareInLocale(a.title, b.title) < 0;
    });
    int hidden = 0;
    for (const KoboBook &book : shown) {
        hidden += book.hidden ? 1 : 0;
        printLine(formatted("%1  %2 %3  %4", book.id, Text::padded((book.hidden ? i18nc("@info visibility", "hidden") : i18nc("@info visibility", "shown")), 7), Text::padded(originLabel(book.origin), 10), bookLine(book)));
        std::string details = readLabel(book.readStatus, book.percentRead);
        if (book.origin != KoboBook::Origin::Kobold && book.origin != KoboBook::Origin::Other && !book.downloaded) {
            details += ", " + i18n("in the cloud only");
        }
        printLine("          " + details);
    }
    printLine(i18np("1 book, %2 hidden", "%1 books, %2 hidden", shown.size(), hidden));
    if (adultHidden > 0) {
        printLine(i18np("1 book left out by parental control", "%1 books left out by parental control", adultHidden));
    }
    return Success;
}

int change(KoboBooks &kobo, const std::vector<KoboBook> &books, const std::string &action, const StringList &ids, bool yes)
{
    if (ids.empty()) {
        printError(i18n("usage: kobold device %1 <id>... (ids from kobold device books)", action));
        return UsageError;
    }
    const KoboBooks::Change kind = action == "hide" ? KoboBooks::Change::Hide
        : action == "show"                        ? KoboBooks::Change::Show
        : action == "mark-read"                   ? KoboBooks::Change::MarkRead
        : action == "delete"                      ? KoboBooks::Change::Delete
                                                                 : KoboBooks::Change::MarkUnread;
    std::vector<std::pair<std::string, KoboBooks::Change>> changes;
    StringList lines;
    for (const std::string &id : ids) {
        const auto it = std::find_if(books.cbegin(), books.cend(), [&id](const KoboBook &book) {
            return book.id == id || book.contentId == id;
        });
        if (it == books.cend()) {
            printError(i18n("no book with the id %1 on this Kobo (see kobold device books)", id));
            return UsageError;
        }
        const bool noChange = (kind == KoboBooks::Change::Hide && it->hidden) || (kind == KoboBooks::Change::Show && !it->hidden)
            || (kind == KoboBooks::Change::MarkRead && it->readStatus == 2 && it->percentRead == 100)
            || (kind == KoboBooks::Change::MarkUnread && it->readStatus == 0 && it->percentRead == 0);
        if (noChange) {
            continue;
        }
        if (kind == KoboBooks::Change::Delete && it->origin == KoboBook::Origin::Store) {
            printWarning(i18n("%1 is a Kobo Store book: the store would bring it back; hide it instead", bookLine(*it)));
            continue;
        }
        changes.push_back({it->contentId, kind});
        lines.push_back("  " + bookLine(*it));
    }
    if (changes.empty()) {
        printLine(i18n("Nothing to change."));
        return Success;
    }
    const std::string title = kind == KoboBooks::Change::Hide ? i18np("1 book will be hidden:", "%1 books will be hidden:", changes.size())
        : kind == KoboBooks::Change::Show                 ? i18np("1 book will be shown:", "%1 books will be shown:", changes.size())
        : kind == KoboBooks::Change::MarkRead             ? i18np("1 book will be marked as read:", "%1 books will be marked as read:", changes.size())
        : kind == KoboBooks::Change::Delete               ? i18np("1 book will be deleted from the Kobo:", "%1 books will be deleted from the Kobo:", changes.size())
                                                          : i18np("1 book will be marked as unread:", "%1 books will be marked as unread:", changes.size());
    printLine(title);
    for (const std::string &line : lines) {
        printLine(line);
    }
    printLine(i18n("The Kobo's database is backed up first."));
    if (kind == KoboBooks::Change::Delete) {
        printLine(i18n("Their files are kept with the backup, so that undo can bring them back. A book still selected in Kobold, or synced by "
                       "Komga, comes back at the next sync."));
    }
    if (!confirm(i18n("Continue?"), yes)) {
        return yes || isInteractive() ? Success : UsageError;
    }
    return reportApply(kobo.apply(changes));
}

int history(const KoboBooks &kobo, const KoboBooksAdultFilter &filter, const std::vector<KoboBook> &allBooks)
{
    const std::vector<KoboBookHistoryEntry> entries = kobo.history();
    if (entries.empty()) {
        printLine(i18n("No change yet."));
        return Success;
    }
    std::string batch;
    for (const KoboBookHistoryEntry &entry : entries) {
        if (entry.batch != batch) {
            batch = entry.batch;
            std::string note;
            if (!entry.undoes.empty()) {
                note = "  " + i18n("(undo of %1)", entry.undoes);
            } else if (kobo.isUndone(batch)) {
                note = "  " + i18n("(undone)");
            }
            printLine(formatted("%1  %2%3", batch, entry.date.toLocalText(), note));
        }
        std::string title = entry.title;
        const auto book = std::find_if(allBooks.cbegin(), allBooks.cend(), [&entry](const KoboBook &item) {
            return item.contentId == entry.contentId;
        });
        if (book != allBooks.cend() && filter.hides(*book)) {
            title = i18n("a hidden book");
        }
        printLine(formatted("  %1: %2 → %3", title, valueLabel(entry, entry.before), valueLabel(entry, entry.after)));
    }
    return Success;
}
}

bool isKoboBooksCommand(const std::string &action)
{
    return contains(Actions, action);
}

int runKoboBooksCommand(Settings *settings,
                        ApiKeyStore *apiKeyStore,
                        HttpClient *httpClient,
                        const StringList &arguments,
                        const KoboBooksCommandOptions &options)
{
    const std::string action = wordAt(arguments, 0);
    const KoboTarget target = resolveConnectedTarget(settings, options.kobo, options.devicePath);
    if (!target.ok) {
        printError(target.errorString);
        return target.exitCode;
    }
    KoboBooks kobo(target.mountPoint, target.kobo.serial);

    if (action == "backups") {
        const std::vector<KoboBackup> backups = kobo.backups();
        if (backups.empty()) {
            printLine(i18n("No backup yet."));
        }
        for (const KoboBackup &backup : backups) {
            printLine(formatted("%1  %2", Files::nameOf(backup.path), backup.date.toLocalText()));
        }
        return Success;
    }
    if (action == "restore") {
        const std::string name = wordAt(arguments, 1);
        const std::vector<KoboBackup> backups = kobo.backups();
        const auto it = std::find_if(backups.cbegin(), backups.cend(), [&name](const KoboBackup &backup) {
            return Files::nameOf(backup.path) == name;
        });
        if (arguments.size() != 2 || it == backups.cend()) {
            printError(i18n("usage: kobold device restore <backup> (names from kobold device backups)"));
            return UsageError;
        }
        printLine(i18n("The Kobo's database will be replaced by the backup of %1; the current one is backed up first.",
                       it->date.toLocalText()));
        if (!confirm(i18n("Continue?"), options.yes)) {
            return options.yes || isInteractive() ? Success : UsageError;
        }
        const KoboBooks::ApplyResult result = kobo.restore(it->path);
        if (!result.ok) {
            printError(result.errorString);
            return DeviceError;
        }
        printLine(i18n("Backup restored. Eject the Kobo so that it reloads its library."));
        return Success;
    }

    const KoboBooksAdultFilter filter = adultFilter(settings, apiKeyStore, httpClient, options.unlocked);
    const KoboBooks::ListResult listed = kobo.list();
    if (!listed.ok) {
        printError(listed.errorString);
        return DeviceError;
    }
    std::vector<KoboBook> books;
    int adultHidden = 0;
    for (const KoboBook &book : listed.books) {
        if (filter.hides(book)) {
            ++adultHidden;
        } else {
            books.push_back(book);
        }
    }

    if (action == "books" && arguments.size() == 1) {
        return listBooks(books, adultHidden, options);
    }
    if (action == "history" && arguments.size() == 1) {
        return history(kobo, filter, listed.books);
    }
    if (action == "undo" && arguments.size() <= 2) {
        const std::vector<KoboBookHistoryEntry> entries = kobo.history();
        const std::string batch = arguments.size() == 2 ? arguments.at(1) : kobo.lastUndoableBatch();
        if (kobo.isUndone(batch)) {
            printError(i18n("this change was already undone"));
            return UsageError;
        }
        int count = 0;
        for (const KoboBookHistoryEntry &entry : entries) {
            count += entry.batch == batch ? 1 : 0;
        }
        if (count == 0) {
            printError(i18n("nothing to undo"));
            return UsageError;
        }
        printLine(i18np("1 change of %2 will be undone.", "%1 changes of %2 will be undone.", count, batch));
        if (!confirm(i18n("Continue?"), options.yes)) {
            return options.yes || isInteractive() ? Success : UsageError;
        }
        return reportApply(kobo.undo(batch));
    }
    if (action == "hide" || action == "show" || action == "mark-read" || action == "mark-unread"
        || action == "delete") {
        return change(kobo, books, action, wordsFrom(arguments, 1), options.yes);
    }
    printError(i18n("usage: kobold device books | hide <id>... | show <id>... | mark-read <id>... | mark-unread <id>... | delete <id>... | history | undo [<batch>] | "
                    "backups | restore <backup>"));
    return UsageError;
}

} // namespace Kobold::Cli
