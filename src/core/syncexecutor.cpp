// SPDX-License-Identifier: MIT

#include "syncexecutor.h"
#include "base/containers.h"
#include "base/datetime.h"
#include "base/eventloop.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/text.h"

#include <map>
#include <set>
#include <string>
#include "comicconverter.h"
#include "deviceidentity.h"
#include "converter.h"
#include "epubmetadatawriter.h"
#include "filenaming.h"
#include "kobobooks.h"
#include "localfiles.h"
#include "base/logging.h"
#include "shelflibrary.h"



namespace Kobold
{

namespace
{
// Copies source to destination and flushes it to the device before returning. An unfinished copy
// left by an earlier run is replaced.
bool copyFileDurably(const std::string &source, const std::string &destination, std::string *errorString)
{
    if (!Files::isFile(source)) {
        *errorString = i18n("cannot read %1: %2", source, Files::lastError());
        return false;
    }
    if (!Files::remove(destination) || !Files::copy(source, destination)) {
        *errorString = i18n("cannot write %1: %2", destination, Files::lastError());
        return false;
    }
    if (!Files::flush(destination)) {
        *errorString = i18n("cannot flush %1 to the device", destination);
        Files::remove(destination);
        return false;
    }
    return true;
}

// Renames a file without replacing an existing one.
bool moveFile(const std::string &from, const std::string &to, std::string *errorString)
{
    Files::createFolders(Files::parentOf(to));
    if (!Files::exists(to) && Files::rename(from, to)) {
        return true;
    }
    *errorString = i18n("cannot rename %1 to %2", from, to);
    return false;
}

std::string sourceSuffix(const KomgaBook &book)
{
    if (book.mediaType == MediaTypePdf) {
        return "pdf";
    }
    if (book.mediaType == "application/zip") {
        return "cbz";
    }
    if (isComicMediaType(book.mediaType)) {
        return "cbr";
    }
    return "epub";
}
}

bool removeManagedBook(const std::string &deviceRoot, const std::string &bookId, std::string *errorString)
{
    Manifest manifest(deviceRoot);
    if (!manifest.load()) {
        *errorString = manifest.errorString();
        return false;
    }
    const ManifestEntry *entry = manifest.findByBookId(bookId);
    if (!entry) {
        return true;
    }
    const std::string path = Files::joined(deviceRoot, entry->path);
    if (Files::exists(path) && !Files::remove(path)) {
        *errorString = i18n("cannot delete %1", entry->path);
        return false;
    }
    const std::string hiddenPath = valueOf(KoboBooks::hiddenFiles(deviceRoot), entry->path);
    if (!hiddenPath.empty()) {
        Files::remove(Files::joined(deviceRoot, hiddenPath));
    }
    manifest.remove(bookId);
    if (!manifest.save()) {
        *errorString = manifest.errorString();
        return false;
    }
    return true;
}

std::string bookLabel(const KomgaBook &book)
{
    const std::string title = book.title.empty() ? book.name : book.title;
    if (book.seriesTitle.empty() || book.seriesTitle == title) {
        return title;
    }
    return book.seriesTitle + " — " + title;
}

SyncExecutor::SyncExecutor(KomgaClient *client, Converter *converter)
    : m_client(client)
    , m_converter(converter)
{
}

SyncExecutor::~SyncExecutor() = default;

std::string SyncExecutor::onDevice(const std::string &path) const
{
    return Files::joined(m_options.deviceRoot, path);
}

void SyncExecutor::setComicConverter(ComicConverter *comicConverter)
{
    m_comicConverter = comicConverter;
}

void SyncExecutor::run(const Options &options)
{
    m_options = options;
    m_report = SyncReport();
    m_books.clear();
    m_unavailable.clear();
    m_missing.clear();
    m_otherBooks.clear();
    m_localPaths.clear();
    m_waitingForAnswers = false;
    m_fetchFailures.clear();
    m_comicDirections.clear();
    m_nextFetch = 0;
    m_inFlight = 0;
    m_nextAction = 0;

    m_manifest = std::make_unique<Manifest>(options.deviceRoot);
    if (!m_manifest->load()) {
        m_report.outcome = SyncReport::Outcome::ManifestError;
        m_report.errorString = m_manifest->errorString();
        finish();
        return;
    }
    if (!m_manifest->komgaUrl().empty() && !isSameKomgaUrl(m_manifest->komgaUrl(), options.komgaUrl)) {
        if (!options.forceUrlChange) {
            m_report.outcome = SyncReport::Outcome::KomgaUrlMismatch;
            m_report.errorString =
                i18n("the Kobo was synced from %1, not %2; use --force-url-change to switch servers", m_manifest->komgaUrl(), options.komgaUrl);
            finish();
            return;
        }
    }
    const bool urlChanged = m_manifest->komgaUrl() != options.komgaUrl;
    m_manifest->setKomgaUrl(options.komgaUrl);
    if (urlChanged && !m_manifest->entries().empty() && !options.dryRun && !m_manifest->save()) {
        m_report.outcome = SyncReport::Outcome::ManifestError;
        m_report.errorString = m_manifest->errorString();
        finish();
        return;
    }

    // Local files are described from the disk; a missing one is case 4 (SPEC-LOCAL.md §5).
    m_planSelection = options.selection;
    for (const std::string &path : options.localFiles) {
        const std::string id = LocalFiles::idFor(path);
        m_localPaths.insert_or_assign(id, path);
        m_planSelection.push_back(id);
        if (const auto book = LocalFiles::describe(path)) {
            m_books.insert_or_assign(id, *book);
        } else {
            m_missing.insert(id);
            m_unavailable.insert_or_assign(id, i18n("missing on the computer"));
        }
    }
    for (const ManifestEntry &entry : m_manifest->entries()) {
        if (LocalFiles::isLocalId(entry.komgaBookId) && !contains(m_localPaths, entry.komgaBookId)) {
            m_localPaths.insert_or_assign(entry.komgaBookId, entry.localPath);
        }
    }

    // The selection, and the books that would leave the Kobo: whether Komga still has them
    // decides the question asked (SPEC-UNSYNC.md §2).
    m_fetchQueue = options.selection;
    const std::set<std::string> selected(options.selection.cbegin(), options.selection.cend());
    for (const ManifestEntry &entry : m_manifest->entries()) {
        if (!entry.kept && !contains(selected, entry.komgaBookId) && !LocalFiles::isLocalId(entry.komgaBookId)) {
            m_fetchQueue.push_back(entry.komgaBookId);
        }
    }
    if (m_fetchQueue.empty()) {
        startPlan();
        return;
    }
    activity(i18nc("@info:progress", "Fetching metadata from Komga"), std::string());
    progress(i18np("Fetching metadata of 1 book from Komga…", "Fetching metadata of %1 books from Komga…", m_fetchQueue.size()));
    fetchNextBooks();
}

void SyncExecutor::fetchNextBooks()
{
    while (m_inFlight < MaxConcurrentRequests && m_nextFetch < m_fetchQueue.size()) {
        const bool isSelected = m_nextFetch < m_options.selection.size();
        const std::string bookId = m_fetchQueue.at(m_nextFetch++);
        ++m_inFlight;
        m_client->fetchBook(bookId, [this, bookId, isSelected](const KomgaResult<KomgaBook> &result) {
            --m_inFlight;
            if (result.error.kind == KomgaError::Kind::NotFound) {
                m_missing.insert(bookId);
            }
            if (!isSelected) {
                if (result.ok()) {
                    m_otherBooks.insert_or_assign(bookId, result.value);
                }
            } else if (result.ok()) {
                m_books.insert_or_assign(bookId, result.value);
            } else {
                m_unavailable.insert_or_assign(bookId, result.error.message);
                if (result.error.kind != KomgaError::Kind::NotFound) {
                    m_fetchFailures.insert(bookId);
                }
            }
            if (m_inFlight == 0 && m_nextFetch >= m_fetchQueue.size()) {
                fetchSeriesDirections();
            } else {
                fetchNextBooks();
            }
        });
    }
}

void SyncExecutor::fetchSeriesDirections()
{
    // The direction only matters for comics that can be converted.
    std::map<std::string, StringList> comicsBySeries;
    if (m_comicConverter && !m_options.comicProfile.empty()) {
        for (const auto &[id, book] : m_books) {
            // Local comics have no series: they are read left to right.
            if (isComicMediaType(book.mediaType) && !LocalFiles::isLocalId(book.id)) {
                comicsBySeries[book.seriesId].push_back(book.id);
            }
        }
    }
    if (comicsBySeries.empty()) {
        startPlan();
        return;
    }

    auto pending = std::make_shared<std::size_t>(comicsBySeries.size());
    for (auto it = comicsBySeries.cbegin(); it != comicsBySeries.cend(); ++it) {
        m_client->fetchOneSeries(it->first, [this, pending, bookIds = it->second](const KomgaResult<KomgaSeries> &series) {
            for (const std::string &bookId : bookIds) {
                if (series.ok()) {
                    m_comicDirections.insert_or_assign(bookId, series.value.isRightToLeft() ? std::string(DirectionRightToLeft) : std::string(DirectionLeftToRight));
                } else {
                    // Never convert with a guessed direction.
                    m_books.erase(bookId);
                    m_unavailable.insert_or_assign(bookId, i18n("cannot read the series reading direction: %1", series.error.message));
                    m_fetchFailures.insert(bookId);
                }
            }
            if (--*pending == 0) {
                startPlan();
            }
        });
    }
}

void SyncExecutor::startPlan()
{
    SyncPlanInput input;
    input.selection = m_planSelection;
    input.books = m_books;
    input.unavailable = m_unavailable;
    input.manifestEntries = m_manifest->entries();
    input.booksFolder = m_options.booksFolder;
    input.comicProfile = m_comicConverter ? m_options.comicProfile : std::string();
    input.epubSyncedByKomga = m_options.epubSyncedByKomga;
    input.comicUnavailableReason = m_options.comicUnavailableReason;
    input.comicDirections = m_comicDirections;
    input.missingFromKomga = m_missing;
    input.removeNow = m_options.removeNow;
    input.adoptExisting = m_manifest->wasEmpty();
    if (m_manifest->wasEmpty()) {
        progress(i18n("Kobold's record on this Kobo was empty (the Kobo was probably unplugged while it was written); "
                             "its books found in their folder are taken back and copied again."));
    }

    const auto addFiles = [this, &input](const std::string &folder) {
        for (const std::string &file : Files::entries(onDevice(folder), {.files = true, .folders = false, .hidden = true})) {
            input.existingPaths.insert(Files::cleaned(folder + '/' + file));
        }
    };
    addFiles(m_options.booksFolder);
    addFiles(input.localFolder);
    for (const ManifestEntry &entry : m_manifest->entries()) {
        if (Files::isFile(onDevice(entry.path))) {
            input.existingPaths.insert(entry.path);
        }
    }
    // A book hidden on the Kobo is still there (SPEC-KOBO-BOOKS.md §3).
    const std::map<std::string, std::string> hidden = KoboBooks::hiddenFiles(m_options.deviceRoot);
    for (auto it = hidden.cbegin(); it != hidden.cend(); ++it) {
        if (Files::isFile(onDevice(it->second))) {
            input.existingPaths.insert(it->first);
        }
    }

    m_report.plan = planSync(input);

    for (const SyncAction &action : std::as_const(m_report.plan)) {
        if (action.type == SyncAction::Type::Skip) {
            if (contains(m_fetchFailures, action.bookId)) {
                ++m_report.failed;
                m_report.failures.push_back(formatted("%1: %2", action.bookId, action.reason));
            } else {
                ++m_report.skipped;
            }
        }
    }

    // Removals the user decides (SPEC-UNSYNC.md §2).
    for (SyncAction &action : m_report.plan) {
        if (action.type != SyncAction::Type::Remove || contains(m_options.removeNow, action.bookId)) {
            continue;
        }
        if (!action.book) {
            if (contains(m_otherBooks, action.bookId)) {
                action.book = valueOf(m_otherBooks, action.bookId);
            } else if (contains(m_books, action.bookId)) {
                action.book = valueOf(m_books, action.bookId);
            }
        }
        RemovalQuestion question;
        if (LocalFiles::isLocalId(action.bookId)) {
            question.kind = action.stillSelected ? RemovalQuestion::Case::LocalMissing : RemovalQuestion::Case::LocalDeselected;
        } else {
            question.kind = action.missingFromKomga ? RemovalQuestion::Case::GoneFromKomga : RemovalQuestion::Case::Deselected;
        }
        question.bookId = action.bookId;
        question.path = action.currentPath;
        if (LocalFiles::isLocalId(action.bookId)) {
            question.label = valueOf(m_localPaths, action.bookId, action.currentPath);
        } else {
            question.label = action.book ? bookLabel(*action.book) : Files::baseNameOf(action.currentPath);
        }
        question.seriesId = action.book ? action.book->seriesId : std::string();
        question.sizeBytes = Files::size(onDevice(action.currentPath));
        m_report.questions.push_back(question);
    }
    // Ask in the order of the cases: 1 first, then 3.
    std::stable_sort(m_report.questions.begin(), m_report.questions.end(), [](const RemovalQuestion &a, const RemovalQuestion &b) {
        return int(a.kind) < int(b.kind);
    });

    if (m_options.dryRun) {
        finish();
        return;
    }
    if (m_report.questions.empty()) {
        startExecution();
        return;
    }
    if (m_options.removals == Options::Removals::Ask) {
        m_waitingForAnswers = true;
        removalsToConfirm(m_report.questions);
        return;
    }
    std::map<std::string, bool> answers;
    for (const RemovalQuestion &question : std::as_const(m_report.questions)) {
        answers.insert_or_assign(question.bookId, question.removeByDefault() ? m_options.removeDeselected : m_options.removeMissing);
    }
    applyRemovalAnswers(answers, false);
}

void SyncExecutor::answerRemovals(const std::map<std::string, bool> &remove)
{
    if (!m_waitingForAnswers) {
        return;
    }
    m_waitingForAnswers = false;
    std::map<std::string, bool> answers = remove;
    for (const RemovalQuestion &question : std::as_const(m_report.questions)) {
        if (!contains(answers, question.bookId)) {
            answers.insert_or_assign(question.bookId, question.removeByDefault());
        }
    }
    applyRemovalAnswers(answers, true);
}

void SyncExecutor::cancelRemovals()
{
    if (!m_waitingForAnswers) {
        return;
    }
    m_waitingForAnswers = false;
    m_report.outcome = SyncReport::Outcome::Cancelled;
    finish();
}

void SyncExecutor::applyRemovalAnswers(const std::map<std::string, bool> &remove, bool markKept)
{
    for (SyncAction &action : m_report.plan) {
        if (action.type != SyncAction::Type::Remove || !contains(remove, action.bookId)) {
            continue;
        }
        if (valueOf(remove, action.bookId)) {
            // A local file gone from the computer leaves the selection with its Kobo copy.
            if (LocalFiles::isLocalId(action.bookId) && action.stillSelected) {
                m_report.localFilesToUnselect.push_back(valueOf(m_localPaths, action.bookId));
            }
            continue;
        }
        if (markKept) {
            action.type = SyncAction::Type::Keep;
            action.reason = LocalFiles::isLocalId(action.bookId) ? (action.stillSelected ? "missing on the computer" : "deselected")
                : action.missingFromKomga                    ? (ShelfLibrary::isShelfId(action.bookId) ? "not on its shelf" : "not in Komga")
                                                             : "deselected";
        } else {
            action.type = SyncAction::Type::Skip;
            action.reason = i18n("left on the Kobo for now");
            m_report.leftForNow.push_back(
                m_options.hidden.book(action.bookId, action.book ? action.book->seriesId : std::string(), action.book ? bookLabel(*action.book) : action.currentPath));
        }
    }
    startExecution();
}

void SyncExecutor::startExecution()
{
    m_tempDir = std::make_unique<Files::TemporaryFolder>();
    if (!m_tempDir->isValid()) {
        m_report.outcome = SyncReport::Outcome::Error;
        m_report.errorString = i18n("cannot create a temporary directory: %1", Files::lastError());
        finish();
        return;
    }
    executeNext();
}

void SyncExecutor::executeNext()
{
    while (m_nextAction < m_report.plan.size()) {
        stepped(int(m_nextAction), int(m_report.plan.size()));
        const SyncAction action = m_report.plan.at(m_nextAction++);
        switch (action.type) {
        case SyncAction::Type::Skip:
            continue;
        case SyncAction::Type::Keep:
            executeKeep(action);
            continue;
        case SyncAction::Type::Remove:
            executeRemove(action);
            continue;
        case SyncAction::Type::Update:
            if (!action.needsTransfer) {
                executeRename(action);
                continue;
            }
            executeTransfer(action);
            return;
        case SyncAction::Type::Add:
            executeTransfer(action);
            return;
        }
    }
    refreshChangedBooks();
}

void SyncExecutor::refreshChangedBooks()
{
    // The firmware keeps the record it made from the file it imported: a book replaced since (a new
    // conversion, a changed file in Komga) must be imported again, or the Kobo keeps the old size,
    // cover and structure.
    if (m_options.dryRun || m_options.serial.empty() || !m_options.refreshChangedBooks) {
        setKoboSeries();
        return;
    }
    StringList paths;
    for (const ManifestEntry &entry : m_manifest->entries()) {
        paths.push_back(entry.path);
    }
    if (paths.empty()) {
        setKoboSeries();
        return;
    }
    const std::string root = m_options.deviceRoot;
    const std::string serial = m_options.serial;
    const std::string backups = m_options.backupsRoot;
    runInBackground(
        m_lifetime,
        [root, serial, backups, paths]() {
            KoboBooks books(root, serial, backups.empty() ? KoboBooks::defaultBackupsRoot() : backups);
            return books.refreshChanged(paths);
        },
        [this](const KoboBooks::ApplyResult &result) {
            if (!result.ok) {
                Log::warning(Log::Category::Sync, "updated books not refreshed in the Kobo's library: %1", result.errorString);
                progress(i18n("The Kobo's library could not be refreshed for the updated books: %1", result.errorString));
            } else if (result.changed > 0) {
                progress(i18np("1 updated book will be imported again by the Kobo.", "%1 updated books will be imported again by the Kobo.", result.changed));
            }
            setKoboSeries();
        });
}

void SyncExecutor::setKoboSeries()
{
    // The Kobo groups sideloaded books by content.SeriesID, which it leaves empty: Kobold sets
    // it for its books the Kobo already imported (SPEC-KOBO-BOOKS.md §3.2). Books copied now get
    // it at the next sync, once the Kobo has imported them.
    if (m_options.dryRun || m_options.serial.empty()) {
        finish();
        return;
    }
    std::map<std::string, KoboBooks::Series> series;
    bool manifestChanged = false;
    for (ManifestEntry entry : m_manifest->entries()) {
        const auto book = m_books.find(entry.komgaBookId);
        if (book == m_books.cend() || book->second.seriesTitle.empty()) {
            continue;
        }
        series.insert_or_assign(entry.path, KoboBooks::Series{book->second.seriesTitle, book->second.numberSort});
        // Books copied before the manifest kept series get them now, for the next connection.
        if (entry.series != book->second.seriesTitle || entry.seriesNumber != book->second.numberSort) {
            entry.series = book->second.seriesTitle;
            entry.seriesNumber = book->second.numberSort;
            m_manifest->upsert(entry);
            manifestChanged = true;
        }
    }
    if (manifestChanged) {
        saveManifest(std::string());
    }
    if (series.empty()) {
        finish();
        return;
    }
    const std::string root = m_options.deviceRoot;
    const std::string serial = m_options.serial;
    const std::string backups = m_options.backupsRoot;
    runInBackground(
        m_lifetime,
        [root, serial, backups, series]() {
            KoboBooks books(root, serial, backups.empty() ? KoboBooks::defaultBackupsRoot() : backups);
            return books.setSeries(series);
        },
        [this](const KoboBooks::ApplyResult &result) {
            if (!result.ok) {
                Log::warning(Log::Category::Sync, "series not set on the Kobo: %1", result.errorString);
                progress(i18n("The series could not be set in the Kobo's library: %1", result.errorString));
                finish();
                return;
            }
            // Every book with a series still missing from the Kobo's library, copied now or by
            // an earlier sync, waits for the next connection.
            m_report.seriesPending = result.pending;
            if (result.changed > 0) {
                m_report.seriesSet = result.changed;
                progress(i18np("Series set for 1 book in the Kobo's library.", "Series set for %1 books in the Kobo's library.", result.changed));
            }
            finish();
        });
}

void SyncExecutor::executeRemove(const SyncAction &action)
{
    const std::string path = Files::joined(m_options.deviceRoot, action.currentPath);
    activity(i18nc("@info:progress", "Removing"), m_options.hidden.book(action.bookId, std::string(), action.currentPath));
    progress(i18n("Removing %1", m_options.hidden.book(action.bookId, std::string(), action.currentPath)));
    if (Files::exists(path) && !Files::remove(path)) {
        bookFailed(action.currentPath, i18n("cannot delete the file"));
        return;
    }
    const std::string hiddenPath = valueOf(KoboBooks::hiddenFiles(m_options.deviceRoot), action.currentPath);
    if (!hiddenPath.empty()) {
        Files::remove(Files::joined(m_options.deviceRoot, hiddenPath));
    }
    m_manifest->remove(action.bookId);
    if (saveManifest(action.currentPath)) {
        ++m_report.removed;
    }
}

void SyncExecutor::executeKeep(const SyncAction &action)
{
    const auto existing = m_manifest->findByBookId(action.bookId);
    if (!existing) {
        return;
    }
    ManifestEntry entry = *existing;
    entry.kept = true;
    entry.keptReason = action.reason;
    m_manifest->upsert(entry);
    if (saveManifest(action.currentPath)) {
        ++m_report.kept;
    }
}

void SyncExecutor::executeRename(const SyncAction &action)
{
    const std::string label = m_options.hidden.book(action.book->id, action.book->seriesId, bookLabel(*action.book));
    if (action.currentPath == action.targetPath) {
        progress(i18n("%1 is selected again", label));
    } else if (m_options.hidden.hidesBook(action.bookId, action.book ? action.book->seriesId : std::string())) {
        progress(i18n("Renaming a hidden book"));
    } else {
        activity(i18nc("@info:progress", "Renaming"), action.targetPath);
        progress(i18n("Renaming %1 to %2", action.currentPath, action.targetPath));
    }

    std::string errorString;
    if (action.currentPath != action.targetPath && !moveFile(onDevice(action.currentPath), onDevice(action.targetPath), &errorString)) {
        bookFailed(label, errorString);
        return;
    }
    ManifestEntry entry = *m_manifest->findByBookId(action.bookId);
    entry.path = action.targetPath;
    entry.kept = false;
    entry.keptReason.clear();
    m_manifest->upsert(entry);
    if (saveManifest(label)) {
        ++m_report.updated;
    }
}

void SyncExecutor::executeTransfer(const SyncAction &action)
{
    const KomgaBook book = *action.book;
    const std::string label = m_options.hidden.book(book.id, book.seriesId, bookLabel(book));
    const std::string downloadPath = m_tempDir->filePath(formatted("%1.%2", std::to_string(m_nextAction), sourceSuffix(book)));

    // A local file is read from the computer instead of downloaded (SPEC-LOCAL.md §3).
    const auto fetchSource = [this, book, label, downloadPath](std::function<void(const KomgaError &)> done) {
        if (!LocalFiles::isLocalId(book.id)) {
            activity(i18nc("@info:progress", "Downloading"), label);
            progress(i18n("Downloading %1", label));
            m_client->downloadBookFile(book.id, downloadPath, std::move(done));
            return;
        }
        activity(i18nc("@info:progress", "Reading"), label);
        progress(i18n("Reading %1", label));
        const std::string source = valueOf(m_localPaths, book.id);
        runInBackground(
            m_lifetime,
            [source, downloadPath]() {
                return Files::copy(source, downloadPath);
            },
            [source, done = std::move(done)](bool copied) {
                KomgaError error;
                if (!copied) {
                    error.kind = KomgaError::Kind::File;
                    error.message = i18n("cannot read %1", source);
                }
                done(error);
            });
    };
    fetchSource([this, action, book, label, downloadPath](const KomgaError &error) {
        if (error.isError()) {
            bookFailed(label, error.message);
            executeNext();
            return;
        }

        if (isComicMediaType(book.mediaType)) {
            const std::string convertedPath = m_tempDir->filePath(formatted("%1.kepub.epub", std::to_string(m_nextAction)));
            const bool rightToLeft = valueOf(m_comicDirections, book.id) == DirectionRightToLeft;
            activity(rightToLeft ? i18nc("@info:progress", "Converting with KCC (%1, right to left)", m_options.comicProfile) : i18nc("@info:progress", "Converting with KCC (%1, left to right)", m_options.comicProfile), label);
            progress(rightToLeft ? i18n("Converting %1 with KCC (%2, right to left)", label, m_options.comicProfile)
                                        : i18n("Converting %1 with KCC (%2, left to right)", label, m_options.comicProfile));
            m_comicConverter->convert(downloadPath,
                                      convertedPath,
                                      m_options.comicProfile,
                                      book.title.empty() ? book.name : book.title,
                                      FileNaming::primaryAuthor(book),
                                      rightToLeft,
                                      [this, action, label, downloadPath, convertedPath](const ComicConverter::Result &result) {
                                          Files::remove(downloadPath);
                                          if (!result.ok) {
                                              bookFailed(label, result.errorString);
                                              Files::remove(convertedPath);
                                              executeNext();
                                              return;
                                          }
                                          const auto done = [this, convertedPath]() {
                                              Files::remove(convertedPath);
                                              executeNext();
                                          };
                                          writeKoboMetadata(*action.book, convertedPath, label, [this, action, convertedPath, done](bool ok) {
                                              if (!ok) {
                                                  done();
                                                  return;
                                              }
                                              installFile(action, convertedPath, done);
                                          });
                                      });
            return;
        }

        if (book.mediaType != MediaTypeEpub || book.epubIsKepub) {
            const bool epub = book.mediaType == MediaTypeEpub;
            const auto install = [this, action, downloadPath]() {
                installFile(action, downloadPath, [this, downloadPath]() {
                    Files::remove(downloadPath);
                    executeNext();
                });
            };
            if (!epub) {
                install();
                return;
            }
            writeKoboMetadata(book, downloadPath, label, [this, downloadPath, install](bool ok) {
                if (!ok) {
                    Files::remove(downloadPath);
                    executeNext();
                    return;
                }
                install();
            });
            return;
        }

        const std::string convertedPath = m_tempDir->filePath(formatted("%1.kepub.epub", std::to_string(m_nextAction)));
        activity(i18nc("@info:progress", "Converting"), label);
        progress(i18n("Converting %1", label));
        m_converter->convert(downloadPath, convertedPath, [this, action, book, label, downloadPath, convertedPath](const Converter::Result &result) {
            Files::remove(downloadPath);
            const auto done = [this, convertedPath]() {
                Files::remove(convertedPath);
                executeNext();
            };
            if (!result.ok) {
                bookFailed(label, result.errorString);
                done();
                return;
            }
            writeKoboMetadata(book, convertedPath, label, [this, action, convertedPath, done](bool ok) {
                if (!ok) {
                    done();
                    return;
                }
                installFile(action, convertedPath, done);
            });
        });
    });
}

void SyncExecutor::writeKoboMetadata(const KomgaBook &book, const std::string &epubPath, const std::string &label, std::function<void(bool)> done)
{
    // Shelf books carry all of Kobold's metadata into the copy (SPEC-SHELF.md §6); the others
    // only their series, which KCC and some EPUB files lack and the Kobo groups books by.
    const bool shelf = ShelfLibrary::isShelfId(book.id);
    EpubMetadata metadata;
    if (shelf) {
        metadata.title = book.title;
        for (const KomgaAuthor &author : book.authors) {
            metadata.authors.push_back(author.name);
        }
    }
    // Shelf one-shots ("…:o<id>") and local files have no series.
    if (!book.seriesTitle.empty() && !(shelf && book.seriesId.substr(book.seriesId.rfind(':') + 1).starts_with('o'))) {
        metadata.series = book.seriesTitle;
        metadata.number = book.numberSort;
    }
    if (metadata.title.empty() && metadata.series.empty()) {
        done(true);
        return;
    }
    runInBackground(
        m_lifetime,
        [epubPath, metadata]() {
            std::string errorString;
            EpubMetadataWriter::write(epubPath, metadata, &errorString);
            return errorString;
        },
        [this, shelf, label, done = std::move(done)](const std::string &errorString) {
            if (errorString.empty()) {
                done(true);
            } else if (shelf) {
                bookFailed(label, errorString);
                done(false);
            } else {
                // The series is a bonus for other books: the copy goes as it is.
                Log::warning(Log::Category::Sync, "%1: series not written: %2", label, errorString);
                progress(i18n("The series could not be written into %1 (%2); the Kobo's library gets it at the next sync.", label, errorString));
                done(true);
            }
        });
}

void SyncExecutor::installFile(const SyncAction &action, const std::string &sourcePath, std::function<void()> done)
{
    const KomgaBook book = *action.book;
    const std::string label = m_options.hidden.book(book.id, book.seriesId, bookLabel(book));
    const std::string targetPath = onDevice(action.targetPath);
    const std::string partPath = targetPath + ".part";
    const std::int64_t size = Files::size(sourcePath);

    // A file that appeared since planning and is not ours is never overwritten.
    const bool ownTarget = action.type == SyncAction::Type::Update && Text::compareIgnoringCase(action.currentPath, action.targetPath) == 0;
    if (Files::exists(targetPath) && !ownTarget) {
        bookFailed(label, i18n("%1 already exists on the device", action.targetPath));
        done();
        return;
    }

    if (!Files::createFolders(Files::parentOf(targetPath))) {
        bookFailed(label, i18n("cannot create the folder for %1", action.targetPath));
        done();
        return;
    }
    const std::int64_t available = Files::availableSpace(m_options.deviceRoot);
    if (available >= 0 && available < size + FreeSpaceMarginBytes) {
        bookFailed(label, i18n("not enough free space on the device (%1 needed)", Text::dataSize(size + FreeSpaceMarginBytes)));
        done();
        return;
    }

    activity(i18nc("@info:progress", "Copying"), m_options.hidden.book(action.bookId, action.book ? action.book->seriesId : std::string(), action.targetPath));
    progress(i18n("Copying %1", m_options.hidden.book(action.bookId, action.book ? action.book->seriesId : std::string(), action.targetPath)));
    // Writing to the Kobo is slow (USB, fsync): it runs off the main thread.
    const std::string previousPath = action.type == SyncAction::Type::Update && !ownTarget ? onDevice(action.currentPath) : std::string();
    const std::string relativeTarget = action.targetPath;
    runInBackground(
        m_lifetime,
        [sourcePath, partPath, targetPath, previousPath, relativeTarget]() {
            std::string errorString;
            if (!copyFileDurably(sourcePath, partPath, &errorString)) {
                Files::remove(partPath);
                return errorString;
            }
            if (Files::exists(targetPath) && !Files::remove(targetPath)) {
                Files::remove(partPath);
                return i18n("cannot replace %1", relativeTarget);
            }
            if (!Files::rename(partPath, targetPath)) {
                Files::remove(partPath);
                return i18n("cannot rename %1", partPath);
            }
            Files::flushFolder(Files::parentOf(targetPath));
            if (!previousPath.empty()) {
                Files::remove(previousPath);
            }
            return std::string();
        },
        [this, action, book, label, size, done = std::move(done)](const std::string &errorString) {
            if (!errorString.empty()) {
                bookFailed(label, errorString);
                done();
                return;
            }
            ManifestEntry entry;
            entry.komgaBookId = book.id;
            entry.path = action.targetPath;
            entry.sourceMediaType = book.mediaType;
            entry.komgaFileHash = book.fileHash;
            entry.komgaFileLastModified = book.fileLastModified;
            entry.komgaSizeBytes = book.sizeBytes;
            entry.outputSizeBytes = size;
            entry.syncedAt = DateTime::now();
            entry.conversionProfile = isComicMediaType(book.mediaType) ? comicConversionKey(m_options.comicProfile) : std::string();
            entry.readingDirection = isComicMediaType(book.mediaType) ? valueOf(m_comicDirections, book.id, std::string(DirectionLeftToRight)) : std::string();
            entry.localPath = valueOf(m_localPaths, book.id);
            entry.series = book.seriesTitle;
            entry.seriesNumber = book.numberSort;
            m_manifest->upsert(entry);
            if (saveManifest(label)) {
                if (action.type == SyncAction::Type::Add) {
                    ++m_report.added;
                } else {
                    ++m_report.updated;
                }
                if (!book.seriesTitle.empty()) {
                    ++m_report.seriesPending;
                }
            }
            done();
        });
}

void SyncExecutor::bookFailed(const std::string &label, const std::string &message)
{
    Log::warning(Log::Category::Sync, "%1: %2", label, message);
    ++m_report.failed;
    m_report.failures.push_back(formatted("%1: %2", label, message));
}

bool SyncExecutor::saveManifest(const std::string &label)
{
    if (m_manifest->save()) {
        return true;
    }
    bookFailed(label, m_manifest->errorString());
    return false;
}

void SyncExecutor::finish()
{
    m_tempDir.reset();
    finished(m_report);
}

} // namespace Kobold
