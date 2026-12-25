// SPDX-License-Identifier: MIT

#pragma once

#include "shelfdatabase.h"
#include "base/eventloop.h"

#include <string>

#include <atomic>
#include <memory>

namespace Kobold
{

struct ShelfScanReport {
    bool ok = false;
    // The folder cannot be read (share not mounted): nothing changed (SPEC-SHELF.md §2).
    bool unavailable = false;
    bool cancelled = false;
    std::string errorString;
    int added = 0;
    int updated = 0;
    int moved = 0;
    int missing = 0;
    int forgotten = 0;
    int unchanged = 0;
};

// Scans a shelf folder (SPEC-SHELF.md §3): files are read on a worker thread, only when new
// or changed; the database is updated on the caller's thread in one transaction.
class ShelfScanner
{
public:
    static constexpr int DefaultForgetAfterDays = 30;

    explicit ShelfScanner(ShelfDatabase *database);
    ~ShelfScanner();

    // finished() is emitted exactly once.
    void scan(std::int64_t shelfId, int forgetAfterDays = DefaultForgetAfterDays);
    // Stops before the database changes.
    void cancel();

    // Fingerprint of a file: its size and the SHA-1 of its first MiB.
    static std::string fingerprint(const std::string &filePath);

    // Signals.
    Signal<int, int> progress;
    Signal<const Kobold::ShelfScanReport &> finished;

private:
    ShelfDatabase *m_database;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
