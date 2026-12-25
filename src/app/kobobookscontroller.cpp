// SPDX-License-Identifier: MIT

#include "kobobookscontroller.h"
#include "base/containers.h"
#include "base/eventloop.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/text.h"
#include "base/url.h"

#include <set>
#include <string>
#include <vector>

#include "parental.h"

#include <algorithm>

namespace Kobold
{

namespace
{
std::string originKey(KoboBook::Origin origin)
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

std::string partAt(const StringList &parts, std::size_t index)
{
    return index < parts.size() ? parts[index] : std::string();
}

std::string valueLabel(const KoboBookHistoryEntry &entry, const std::string &value)
{
    if (entry.field == "series") {
        const StringList parts = Text::split(value, '\x1f');
        if (partAt(parts, 0).empty()) {
            return i18nc("@info book state", "no series");
        }
        return partAt(parts, 1).empty() ? partAt(parts, 0) : i18nc("@info series and number", "%1 #%2", partAt(parts, 0), partAt(parts, 1));
    }
    if (entry.field == "fileSize") {
        return Text::dataSize(Text::toInteger(value).value_or(0), 1);
    }
    if (entry.field == "reimport") {
        return value.starts_with("deleted:") ? i18nc("@info book state", "to be imported again") : i18nc("@info book state", "on the Kobo");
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
    const StringList parts = Text::split(value, '/');
    return readLabel(int(Text::toInteger(partAt(parts, 0)).value_or(0)), int(Text::toInteger(partAt(parts, 1)).value_or(0)));
}

struct Loaded {
    KoboBooks::ListResult list;
    std::vector<KoboBookHistoryEntry> history;
    std::vector<KoboBackup> backups;
};
}

KoboBooksController::KoboBooksController(const Context &context)
    : m_context(context)
{
}

std::string KoboBooksController::koboName() const
{
    return m_serial.empty() || !m_context.koboName ? std::string() : m_context.koboName(m_serial);
}

int KoboBooksController::hiddenCount() const
{
    return int(std::count_if(m_all.cbegin(), m_all.cend(), [](const KoboBook &book) {
        return book.hidden;
    }));
}

void KoboBooksController::setFilterText(const std::string &text)
{
    if (m_filterText != text) {
        m_filterText = text;
        filtersChanged();
        rebuildBooks();
    }
}

void KoboBooksController::setFilterOrigin(const std::string &origin)
{
    if (m_filterOrigin != origin) {
        m_filterOrigin = origin;
        filtersChanged();
        rebuildBooks();
    }
}

void KoboBooksController::setFilterVisibility(const std::string &visibility)
{
    if (m_filterVisibility != visibility) {
        m_filterVisibility = visibility;
        filtersChanged();
        rebuildBooks();
    }
}

void KoboBooksController::setBusy(bool busy)
{
    if (m_busy != busy) {
        m_busy = busy;
        busyChanged();
    }
}

void KoboBooksController::open(const std::string &serial)
{
    m_serial = serial;
    m_checked.clear();
    m_all.clear();
    m_historyEntries.clear();
    m_backupList.clear();
    m_message.clear();
    m_errorString.clear();
    rebuildBooks();
    rebuildHistory();
    rebuildBackups();
    koboChanged();
    resultChanged();
    reload();
}

void KoboBooksController::reload()
{
    m_mountPoint = m_context.mountPoint ? m_context.mountPoint(m_serial) : std::string();
    if (m_mountPoint.empty()) {
        m_errorString = i18n("Connect the Kobo first.");
        resultChanged();
        return;
    }
    setBusy(true);
    const std::string root = m_mountPoint;
    const std::string serial = m_serial;
    const std::string backupsRoot = m_context.backupsRoot.empty() ? KoboBooks::defaultBackupsRoot() : m_context.backupsRoot;
    runInBackground(
        m_lifetime,
        [root, serial, backupsRoot]() {
            const KoboBooks kobo(root, serial, backupsRoot);
            return Loaded{kobo.list(), kobo.history(), kobo.backups()};
        },
        [this, serial](const Loaded &loaded) {
            setBusy(false);
            if (serial != m_serial) {
                return;
            }
            if (!loaded.list.ok) {
                m_errorString = loaded.list.errorString;
                resultChanged();
            }
            const KoboBooksAdultFilter filter = m_context.adultFilter ? m_context.adultFilter() : KoboBooksAdultFilter();
            m_all.clear();
            m_adultCount = 0;
            for (const KoboBook &book : loaded.list.books) {
                if (filter.hides(book)) {
                    ++m_adultCount;
                } else {
                    m_all.push_back(book);
                }
            }
            std::sort(m_all.begin(), m_all.end(), [](const KoboBook &a, const KoboBook &b) {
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
            std::set<std::string> present;
            for (const KoboBook &book : m_all) {
                present.insert(book.contentId);
            }
            std::erase_if(m_checked, [&present](const std::string &contentId) {
                return !contains(present, contentId);
            });
            m_historyEntries = loaded.history;
            m_backupList = loaded.backups;
            rebuildBooks();
            rebuildHistory();
            rebuildBackups();
        });
}

void KoboBooksController::rebuildBooks()
{
    const std::string search = foldForComparison(m_filterText);
    Rows rows;
    for (const KoboBook &book : m_all) {
        if ((m_filterVisibility == "hidden" && !book.hidden) || (m_filterVisibility == "shown" && book.hidden)) {
            continue;
        }
        if (!m_filterOrigin.empty() && originKey(book.origin) != m_filterOrigin) {
            continue;
        }
        if (!search.empty() && !contains(foldForComparison(book.title + ' ' + book.authors + ' ' + book.series), search)) {
            continue;
        }
        StringList details;
        if (!book.authors.empty()) {
            details.push_back(book.authors);
        }
        if (!book.series.empty()) {
            details.push_back(book.seriesNumber >= 0 ? i18nc("@info series and number", "%1 #%2", book.series, Text::localNumber(book.seriesNumber)) : book.series);
        }
        details.push_back(readLabel(book.readStatus, book.percentRead));
        if ((book.origin == KoboBook::Origin::Store || book.origin == KoboBook::Origin::Komga) && !book.downloaded) {
            details.push_back(i18n("in the cloud only"));
        }
        rows.push_back({{"contentId", book.contentId},
                     {"id", book.id},
                     {"title", book.title.empty() ? book.path : book.title},
                     {"details", Text::join(details, " · ")},
                     {"origin", originKey(book.origin)},
                     {"originLabel", originLabel(book.origin)},
                     {"hidden", book.hidden},
                     {"marked", contains(m_checked, book.contentId)},
                     {"thumbnail", book.thumbnail.empty() ? std::string() : "file:" + book.thumbnail}});
    }
    m_booksModel.setItems(rows);
    booksChanged();
}

void KoboBooksController::rebuildHistory()
{
    std::set<std::string> undone;
    std::set<std::string> shown;
    for (const KoboBook &book : m_all) {
        shown.insert(book.contentId);
    }
    for (const KoboBookHistoryEntry &entry : m_historyEntries) {
        if (!entry.undoes.empty()) {
            undone.insert(entry.undoes);
        }
    }
    // Most recent first, one row per batch.
    Rows rows;
    for (auto it = m_historyEntries.crbegin(); it != m_historyEntries.crend(); ++it) {
        const std::string title = it->title.empty() || (!contains(shown, it->contentId) && m_adultCount > 0) ? i18n("a hidden book") : it->title;
        const std::string line = i18nc("@info book: before → after", "%1: %2 → %3", title, valueLabel(*it, it->before), valueLabel(*it, it->after));
        if (!rows.empty() && JsonValue::text(rows.back(), "batch") == it->batch) {
            rows.back()["lines"] = std::string(JsonValue::text(rows.back(), "lines") + '\n' + line);
            continue;
        }
        rows.push_back({{"batch", it->batch},
                     {"date", it->date.toLocalText()},
                     {"lines", line},
                     {"undone", contains(undone, it->batch)},
                     {"isUndo", !it->undoes.empty()},
                     {"undoes", it->undoes}});
    }
    m_historyModel.setItems(rows);
}

void KoboBooksController::rebuildBackups()
{
    Rows rows;
    for (const KoboBackup &backup : m_backupList) {
        rows.push_back({{"path", backup.path},
                     {"name", Files::nameOf(backup.path)},
                     {"date", backup.date.toLocalText()}});
    }
    m_backupsModel.setItems(rows);
}

void KoboBooksController::setChecked(const std::string &contentId, bool checked)
{
    if (checked) {
        m_checked.insert(contentId);
    } else {
        m_checked.erase(contentId);
    }
    rebuildBooks();
}

void KoboBooksController::checkShown(bool checked)
{
    for (const Json &row : m_booksModel.items()) {
        const std::string contentId = JsonValue::text(row, "contentId");
        if (checked) {
            m_checked.insert(contentId);
        } else {
            m_checked.erase(contentId);
        }
    }
    rebuildBooks();
}

std::vector<std::pair<std::string, KoboBooks::Change>> KoboBooksController::changesFor(const std::string &action) const
{
    std::vector<std::pair<std::string, KoboBooks::Change>> changes;
    for (const KoboBook &book : m_all) {
        if (!contains(m_checked, book.contentId)) {
            continue;
        }
        if (action == "hide" && !book.hidden) {
            changes.push_back({book.contentId, KoboBooks::Change::Hide});
        } else if (action == "show" && book.hidden) {
            changes.push_back({book.contentId, KoboBooks::Change::Show});
        } else if (action == "markRead" && !(book.readStatus == 2 && book.percentRead == 100)) {
            changes.push_back({book.contentId, KoboBooks::Change::MarkRead});
        } else if (action == "markUnread" && !(book.readStatus == 0 && book.percentRead == 0)) {
            changes.push_back({book.contentId, KoboBooks::Change::MarkUnread});
        } else if (action == "delete" && book.origin != KoboBook::Origin::Store) {
            changes.push_back({book.contentId, KoboBooks::Change::Delete});
        }
    }
    return changes;
}

std::string KoboBooksController::preview(const std::string &action) const
{
    const int count = int(changesFor(action).size());
    if (count == 0) {
        return {};
    }
    if (action == "hide") {
        return i18np("1 book will be hidden.", "%1 books will be hidden.", count);
    }
    if (action == "show") {
        return i18np("1 book will be shown.", "%1 books will be shown.", count);
    }
    if (action == "markRead") {
        return i18np("1 book will be marked as read.", "%1 books will be marked as read.", count);
    }
    if (action == "delete") {
        return i18np("1 book will be deleted from the Kobo.", "%1 books will be deleted from the Kobo.", count);
    }
    return i18np("1 book will be marked as unread.", "%1 books will be marked as unread.", count);
}

bool KoboBooksController::canWrite()
{
    if (m_busy) {
        return false;
    }
    if (m_context.operationRunning && m_context.operationRunning()) {
        m_errorString = i18n("Wait for the running sync to end.");
        resultChanged();
        return false;
    }
    m_mountPoint = m_context.mountPoint ? m_context.mountPoint(m_serial) : std::string();
    if (m_mountPoint.empty()) {
        m_errorString = i18n("Connect the Kobo first.");
        resultChanged();
        return false;
    }
    return true;
}

void KoboBooksController::runChange(std::function<KoboBooks::ApplyResult(KoboBooks &)> change, const std::string &doneMessage)
{
    setBusy(true);
    m_errorString.clear();
    m_message.clear();
    resultChanged();
    const std::string root = m_mountPoint;
    const std::string serial = m_serial;
    const std::string backupsRoot = m_context.backupsRoot.empty() ? KoboBooks::defaultBackupsRoot() : m_context.backupsRoot;
    runInBackground(
        m_lifetime,
        [root, serial, backupsRoot, change = std::move(change)]() {
            KoboBooks kobo(root, serial, backupsRoot);
            return change(kobo);
        },
        [this, doneMessage](const KoboBooks::ApplyResult &result) {
            setBusy(false);
            if (result.ok) {
                m_message = !doneMessage.empty() ? doneMessage
                    : result.changed > 0 ? i18np("1 book changed. Eject the Kobo so that it reloads its library.",
                                                       "%1 books changed. Eject the Kobo so that it reloads its library.",
                                                       result.changed)
                                               : i18n("Nothing to change.");
                m_checked.clear();
            } else {
                m_errorString = result.errorString;
            }
            resultChanged();
            reload();
        });
}

void KoboBooksController::apply(const std::string &action)
{
    const std::vector<std::pair<std::string, KoboBooks::Change>> changes = changesFor(action);
    if (changes.empty() || !canWrite()) {
        return;
    }
    runChange([changes](KoboBooks &kobo) {
        return kobo.apply(changes);
    });
}

void KoboBooksController::undo(const std::string &batch)
{
    if (!canWrite()) {
        return;
    }
    runChange([batch](KoboBooks &kobo) {
        return kobo.undo(batch);
    });
}

void KoboBooksController::restore(const std::string &backupPath)
{
    if (!canWrite()) {
        return;
    }
    runChange(
        [backupPath](KoboBooks &kobo) {
            return kobo.restore(backupPath);
        },
        i18n("Backup restored. Eject the Kobo so that it reloads its library."));
}

} // namespace Kobold
