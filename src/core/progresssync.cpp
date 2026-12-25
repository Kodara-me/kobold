// SPDX-License-Identifier: MIT

#include "progresssync.h"
#include "kobostorage.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/text.h"

#include "localfiles.h"
#include "base/logging.h"
#include "manifest.h"
#include "shelflibrary.h"
#include "syncexecutor.h"

namespace Kobold
{

namespace
{
constexpr int MaxConcurrentRequests = 4;
constexpr int ReadStatusUnread = 0;
}

ProgressSync::ProgressSync(KomgaClient *client)
    : m_client(client)
{
}

ProgressSync::~ProgressSync() = default;

void ProgressSync::run(const Options &options)
{
    m_options = options;
    m_report = ProgressReport();
    m_pending.clear();
    m_next = 0;
    m_inFlight = 0;
    if (!KoboStorage::needsReread(options.deviceRoot)) {
        readBooks();
        return;
    }
    // It takes a while; readBooks() tells what is wrong.
    runInBackground(m_lifetime, [root = options.deviceRoot]() {
        std::string error;
        return KoboStorage::prepare(root, &error);
    }, [this](bool) {
        readBooks();
    });
}

void ProgressSync::readBooks()
{
    const Options &options = m_options;
    Manifest manifest(options.deviceRoot);
    if (!manifest.load()) {
        m_report.outcome = ProgressReport::Outcome::ManifestError;
        m_report.errorString = manifest.errorString();
        finish();
        return;
    }

    m_workDir = std::make_unique<Files::TemporaryFolder>();
    const KoboDatabase::Result database = m_workDir->isValid() ? KoboDatabase::readSideloadedBooks(options.deviceRoot, m_workDir->path())
                                                               : KoboDatabase::Result{false, Files::lastError(), {}};
    m_workDir.reset();
    if (!database.ok) {
        m_report.outcome = ProgressReport::Outcome::DatabaseError;
        m_report.errorString = database.errorString;
        finish();
        return;
    }

    for (const KoboReadingState &state : database.books) {
        const auto entry = std::find_if(manifest.entries().cbegin(), manifest.entries().cend(), [&state](const ManifestEntry &e) {
            return Text::compareIgnoringCase(e.path, state.path) == 0;
        });
        if (entry == manifest.entries().cend()) {
            ++m_report.unmatched;
        } else if (options.onlyBooks && !contains(*options.onlyBooks, entry->komgaBookId)) {
            continue;
        } else if (LocalFiles::isLocalId(entry->komgaBookId) || ShelfLibrary::isShelfId(entry->komgaBookId)) {
            ++m_report.withoutServer;
        } else if (state.readStatus == ReadStatusUnread) {
            ++m_report.unchanged;
        } else {
            m_pending.push_back(Pending{entry->komgaBookId, state});
        }
    }

    if (m_pending.empty()) {
        finish();
        return;
    }
    processNext();
}

void ProgressSync::processNext()
{
    while (m_inFlight < MaxConcurrentRequests && m_next < m_pending.size()) {
        const Pending pending = m_pending.at(m_next++);
        ++m_inFlight;
        m_client->fetchBook(pending.bookId, [this, pending](const KomgaResult<KomgaBook> &result) {
            if (!result.ok()) {
                ++m_report.failed;
                m_report.failures.push_back(formatted("%1: %2", pending.state.path, result.error.message));
                bookDone();
                return;
            }

            const KomgaBook &book = result.value;
            const auto update = computeProgressUpdate(pending.state, book);
            if (!update) {
                ++m_report.unchanged;
                bookDone();
                return;
            }

            const ProgressReport::Change change{book.id, m_options.hidden.book(book.id, book.seriesId, bookLabel(book)), *update};
            if (m_options.dryRun) {
                m_report.changes.push_back(change);
                bookDone();
                return;
            }

            m_client->updateReadProgress(book.id, update->page, update->completed, [this, change](const KomgaError &error) {
                if (error.isError()) {
                    ++m_report.failed;
                    m_report.failures.push_back(formatted("%1: %2", change.label, error.message));
                } else {
                    ++m_report.updated;
                    m_report.changes.push_back(change);
                    Log::debug(Log::Category::Progress, "updated %1", change.bookId);
                }
                bookDone();
            });
        });
    }
}

void ProgressSync::bookDone()
{
    --m_inFlight;
    if (m_inFlight == 0 && m_next >= m_pending.size()) {
        finish();
    } else {
        processNext();
    }
}

void ProgressSync::finish()
{
    finished(m_report);
}

} // namespace Kobold
