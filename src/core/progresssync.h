// SPDX-License-Identifier: MIT

#pragma once

#include "komgaclient.h"
#include "base/eventloop.h"
#include "base/files.h"
#include "base/files.h"
#include "base/text.h"

#include <set>
#include <string>
#include <vector>
#include "parental.h"
#include "progresscalculator.h"

#include <memory>
#include <optional>

namespace Kobold
{

class Manifest;

struct ProgressReport {
    enum class Outcome {
        Completed,
        // The manifest could not be read.
        ManifestError,
        // KoboReader.sqlite could not be read.
        DatabaseError,
    };

    struct Change {
        std::string bookId;
        std::string label;
        ReadProgressUpdate update;
    };

    Outcome outcome = Outcome::Completed;
    std::string errorString;
    // Updates sent, or that would be sent in a dry run.
    std::vector<Change> changes;
    int updated = 0;
    int unchanged = 0;
    // Sideloaded books on the Kobo that Kobold did not place.
    int unmatched = 0;
    // Books from shelves or the computer: no server to send their progress to (SPEC-SHELF.md §6).
    int withoutServer = 0;
    int failed = 0;
    StringList failures;
};

// Sends reading progress from the Kobo to Komga (SPEC.md §11).
class ProgressSync
{
public:
    struct Options {
        std::string deviceRoot;
        bool dryRun = false;
        // Only these books, when set (SPEC-KOBO-SYNC.md §3).
        std::optional<std::set<std::string>> onlyBooks;
        // Books whose names the report leaves out (SPEC-PARENTAL.md §4).
        HiddenContent hidden;
    };

    explicit ProgressSync(KomgaClient *client);
    ~ProgressSync();

    // finished() is emitted exactly once.
    void run(const Options &options);

    // Signals.
    Signal<const Kobold::ProgressReport &> finished;

private:
    struct Pending {
        std::string bookId;
        KoboReadingState state;
    };

    void processNext();
    void bookDone();
    void finish();
    void readBooks();

    KomgaClient *m_client;
    Options m_options;
    std::unique_ptr<Files::TemporaryFolder> m_workDir;
    std::vector<Pending> m_pending;
    std::size_t m_next = 0;
    int m_inFlight = 0;
    ProgressReport m_report;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
