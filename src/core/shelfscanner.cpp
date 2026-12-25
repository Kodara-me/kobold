// SPDX-License-Identifier: MIT

#include "shelfscanner.h"
#include "base/checksum.h"
#include "base/containers.h"
#include "base/eventloop.h"
#include "base/files.h"
#include "base/i18n.h"

#include <map>
#include <set>
#include <string>
#include <vector>
#include "localfiles.h"


namespace Kobold
{

namespace
{
constexpr std::int64_t FingerprintBytes = 1024 * 1024;

struct Known {
    std::int64_t size = 0;
    DateTime modified;
    std::optional<double> number;
};

struct FoundFile {
    std::string path;
    std::int64_t size = 0;
    DateTime modified;
    // Read this time: fingerprint, media type and metadata are set.
    bool read = false;
    std::string fingerprint;
    std::string mediaType;
    BookMetadata metadata;
};

struct WorkResult {
    bool reachable = false;
    bool cancelled = false;
    std::vector<FoundFile> files;
};

// The books of a folder and the ones inside it; links are followed, each folder once.
void collect(const std::string &root, const std::string &relative, std::set<std::string> &visited, std::vector<FoundFile> &files)
{
    const std::string folder = relative.empty() ? root : Files::joined(root, relative);
    if (!visited.insert(Files::canonical(folder)).second) {
        return;
    }
    for (const std::string &name : Files::entries(folder)) {
        if (LocalFiles::mediaTypeFor(name).empty()) {
            continue;
        }
        FoundFile file;
        file.path = relative.empty() ? name : relative + '/' + name;
        const std::string path = Files::joined(root, file.path);
        file.size = Files::size(path);
        file.modified = Files::modified(path);
        files.push_back(std::move(file));
    }
    for (const std::string &name : Files::entries(folder, {.files = false, .folders = true, .hidden = false})) {
        collect(root, relative.empty() ? name : relative + '/' + name, visited, files);
    }
}

// Runs on a worker thread: no database access.
WorkResult walk(const std::string &root,
                const std::map<std::string, Known> &known,
                const std::shared_ptr<std::atomic_bool> &cancelled,
                const std::function<void(int, int)> &progress)
{
    WorkResult result;
    if (!Files::isFolder(root)) {
        return result;
    }
    result.reachable = true;
    std::set<std::string> visited;
    collect(root, {}, visited, result.files);

    int done = 0;
    const int total = int(result.files.size());
    // Folders where some book has a volume number: the others are one-shots (§4.2).
    std::set<std::string> numberedFolders;
    std::map<std::string, bool> embeddedSeries;
    for (FoundFile &file : result.files) {
        if (cancelled->load()) {
            result.cancelled = true;
            return result;
        }
        const auto it = known.find(file.path);
        const bool unchanged = it != known.cend() && it->second.size == file.size && it->second.modified == file.modified;
        if (unchanged) {
            if (it->second.number) {
                numberedFolders.insert(Files::parentOf(file.path));
            }
        } else {
            const std::string absolute = Files::joined(root, file.path);
            file.read = true;
            file.fingerprint = ShelfScanner::fingerprint(absolute);
            file.mediaType = LocalFiles::mediaTypeFor(absolute);
            const BookMetadata embedded = ShelfMetadata::readEmbedded(absolute);
            file.metadata = ShelfMetadata::merge(embedded, ShelfMetadata::fromNames(file.path));
            embeddedSeries.insert_or_assign(file.path, !embedded.series.empty());
            if (file.metadata.number) {
                numberedFolders.insert(Files::parentOf(file.path));
            }
        }
        progress(++done, total);
    }

    // A folder whose books have no volume numbers is not a series (§4.2).
    for (FoundFile &file : result.files) {
        const std::string folder = Files::parentOf(file.path);
        if (file.read && !valueOf(embeddedSeries, file.path) && folder != "." && !contains(numberedFolders, folder)) {
            file.metadata.series.clear();
        }
    }
    return result;
}
}

ShelfScanner::ShelfScanner(ShelfDatabase *database)
    : m_database(database)
    , m_cancelled(std::make_shared<std::atomic_bool>(false))
{
}

ShelfScanner::~ShelfScanner()
{
    m_cancelled->store(true);
}

std::string ShelfScanner::fingerprint(const std::string &filePath)
{
    const auto head = Files::readStart(filePath, FingerprintBytes);
    return head ? std::to_string(Files::size(filePath)) + '-' + Checksum::sha1(*head) : std::string();
}

void ShelfScanner::cancel()
{
    m_cancelled->store(true);
}

void ShelfScanner::scan(std::int64_t shelfId, int forgetAfterDays)
{
    m_cancelled->store(false);
    const std::optional<Shelf> shelf = m_database->shelf(shelfId);
    if (!shelf) {
        ShelfScanReport report;
        report.errorString = i18n("unknown shelf");
        m_lifetime.later([this, report]() {
            finished(report);
        });
        return;
    }

    const std::vector<ShelfBook> books = m_database->books(shelfId);
    std::map<std::string, Known> known;
    for (const ShelfBook &book : books) {
        known.insert_or_assign(book.path, Known{book.size, book.modified, book.metadata.number});
    }

    const std::function<void(int, int)> report = m_lifetime.guard([this](int done, int total) {
        progress(done, total);
    });
    const auto reportLater = [&loop = EventLoop::current(), report](int done, int total) {
        loop.post([report, done, total]() {
            report(done, total);
        });
    };
    const auto work = [root = shelf->path, known, cancelled = m_cancelled, reportLater]() {
        return walk(root, known, cancelled, reportLater);
    };
    runInBackground(m_lifetime, work, [this, shelfId, books, forgetAfterDays](const WorkResult &work) {
        ShelfScanReport report;
        if (work.cancelled || m_cancelled->load()) {
            report.cancelled = true;
            finished(report);
            return;
        }
        if (!work.reachable) {
            report.unavailable = true;
            report.errorString = i18n("the folder of this shelf cannot be read; is the share mounted?");
            finished(report);
            return;
        }

        const DateTime now = DateTime::now();
        std::map<std::string, ShelfBook> byPath;
        for (const ShelfBook &book : books) {
            byPath.insert_or_assign(book.path, book);
        }
        std::set<std::string> seen;
        for (const FoundFile &file : work.files) {
            seen.insert(file.path);
        }

        m_database->transaction();
        std::set<std::int64_t> movedIds;
        for (const FoundFile &file : work.files) {
            auto existing = byPath.find(file.path);
            if (existing != byPath.end()) {
                ShelfBook book = existing->second;
                const bool wasMissing = book.missingSince.isValid();
                book.missingSince = DateTime();
                if (file.read) {
                    book.size = file.size;
                    book.modified = file.modified;
                    book.fingerprint = file.fingerprint;
                    book.mediaType = file.mediaType;
                    book.metadata = file.metadata;
                    m_database->saveBook(book);
                    ++report.updated;
                } else {
                    if (wasMissing) {
                        m_database->saveBook(book);
                    }
                    ++report.unchanged;
                }
                continue;
            }
            // A new path: a moved book when a vanished one has the same fingerprint (§3).
            ShelfBook book;
            for (const ShelfBook &candidate : books) {
                if (!contains(seen, candidate.path) && !contains(movedIds, candidate.id) && !file.fingerprint.empty()
                    && candidate.fingerprint == file.fingerprint) {
                    book = candidate;
                    movedIds.insert(candidate.id);
                    break;
                }
            }
            const bool moved = book.id != 0;
            book.shelfId = shelfId;
            book.path = file.path;
            book.size = file.size;
            book.modified = file.modified;
            book.fingerprint = file.fingerprint;
            book.mediaType = file.mediaType;
            book.metadata = file.metadata;
            book.missingSince = DateTime();
            m_database->saveBook(book);
            moved ? ++report.moved : ++report.added;
        }

        for (ShelfBook book : books) {
            if (contains(seen, book.path) || contains(movedIds, book.id)) {
                continue;
            }
            if (!book.missingSince.isValid()) {
                book.missingSince = now;
                m_database->saveBook(book);
                ++report.missing;
            } else if (book.missingSince.plusDays(forgetAfterDays) <= now) {
                m_database->removeBook(book.id);
                ++report.forgotten;
            }
        }
        m_database->setLastScan(shelfId, now);
        m_database->commit();
        report.ok = true;
        finished(report);
    });
}

} // namespace Kobold
