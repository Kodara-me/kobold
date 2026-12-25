// SPDX-License-Identifier: MIT

#pragma once

#include "kobobooks.h"
#include "base/eventloop.h"

#include <set>
#include <string>
#include <vector>
#include "rowlist.h"

#include <functional>

namespace Kobold
{

// The Manage Books window of one Kobo (SPEC-KOBO-BOOKS.md §6): its books with filters and
// check boxes, the changes, their history and the backups. Reads and writes run on the
// thread pool: the database sits on a slow USB device.
class KoboBooksController
{
public:
    struct Context {
        // Mount point of a connected Kobo, empty otherwise.
        std::function<std::string(const std::string &serial)> mountPoint;
        std::function<std::string(const std::string &serial)> koboName;
        std::function<KoboBooksAdultFilter()> adultFilter;
        // True while a sync or another operation uses the Kobos.
        std::function<bool()> operationRunning;
        // Backups folder; the default one when empty (tests set it).
        std::string backupsRoot;
    };

    explicit KoboBooksController(const Context &context);

    std::string serial() const
    {
        return m_serial;
    }
    std::string koboName() const;
    bool busy() const
    {
        return m_busy;
    }
    std::string errorString() const
    {
        return m_errorString;
    }
    std::string message() const
    {
        return m_message;
    }
    const RowList &books() const
    {
        return m_booksModel;
    }
    const RowList &history() const
    {
        return m_historyModel;
    }
    const RowList &backups() const
    {
        return m_backupsModel;
    }
    int totalCount() const
    {
        return int(m_all.size());
    }
    int hiddenCount() const;
    int adultCount() const
    {
        return m_adultCount;
    }
    int checkedCount() const
    {
        return int(m_checked.size());
    }
    std::string filterText() const
    {
        return m_filterText;
    }
    void setFilterText(const std::string &text);
    std::string filterOrigin() const
    {
        return m_filterOrigin;
    }
    void setFilterOrigin(const std::string &origin);
    std::string filterVisibility() const
    {
        return m_filterVisibility;
    }
    void setFilterVisibility(const std::string &visibility);

    // Loads the books, history and backups of a connected Kobo.
    void open(const std::string &serial);
    void reload();
    void setChecked(const std::string &contentId, bool checked);
    // Checks or unchecks every book the filters show.
    void checkShown(bool checked);
    // What apply(action) would change, e.g. "3 books will be hidden."; empty when nothing.
    // action: "hide", "show", "markRead" or "markUnread".
    std::string preview(const std::string &action) const;
    void apply(const std::string &action);
    // Reverts a batch of the history.
    void undo(const std::string &batch);
    void restore(const std::string &backupPath);

    // Signals.
    Signal<> koboChanged;
    Signal<> busyChanged;
    Signal<> resultChanged;
    Signal<> booksChanged;
    Signal<> filtersChanged;

private:
    std::vector<std::pair<std::string, KoboBooks::Change>> changesFor(const std::string &action) const;
    bool canWrite();
    void setBusy(bool busy);
    void rebuildBooks();
    void rebuildHistory();
    void rebuildBackups();
    // Runs a change on the thread pool, then reloads.
    void runChange(std::function<KoboBooks::ApplyResult(KoboBooks &)> change, const std::string &doneMessage = std::string());

    Context m_context;
    std::string m_serial;
    std::string m_mountPoint;
    bool m_busy = false;
    std::string m_errorString;
    std::string m_message;
    std::vector<KoboBook> m_all;
    std::vector<KoboBookHistoryEntry> m_historyEntries;
    std::vector<KoboBackup> m_backupList;
    int m_adultCount = 0;
    std::set<std::string> m_checked;
    std::string m_filterText;
    std::string m_filterOrigin;
    std::string m_filterVisibility;
    RowList m_booksModel;
    RowList m_historyModel;
    RowList m_backupsModel;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
