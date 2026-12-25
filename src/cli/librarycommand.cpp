// SPDX-License-Identifier: MIT

#include "librarycommand.h"
#include "base/containers.h"
#include "base/i18n.h"
#include "base/text.h"

#include <map>
#include <set>
#include <string>
#include <vector>
#include "bookformat.h"
#include "commandline.h"
#include "console.h"
#include "exitcode.h"
#include "kobotarget.h"
#include "komgasession.h"
#include "parentalfilter.h"

#include "browsing.h"
#include "selectionresolver.h"
#include "selectionstore.h"

#include <algorithm>
#include <memory>

namespace Kobold::Cli
{

using namespace Kobold::Browsing;

namespace
{
const std::string Usage =
    "usage: kobold library libraries | series [<series>] | collections | collection <collection> | readlists | readlist <readlist> [--library <library>]";

// Error message for an unresolved argument; kind is "series", "collection", "read list" or "library".
template<typename T, typename Describe>
std::string resolutionError(const Resolution<T> &resolution, const std::string &kind, const std::string &argument, Describe describe)
{
    if (resolution.status == Resolution<T>::Status::NotFound) {
        return i18n("no %1 named \"%2\"", kind, argument);
    }
    StringList candidates;
    for (const T &item : resolution.matches) {
        candidates.push_back(describe(item));
    }
    return i18n("several %1 named \"%2\": %3; pass an id or --library", kind, argument, Text::join(candidates, ", "));
}
}

LibraryCommand::LibraryCommand(Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient)
    : m_settings(settings)
    , m_apiKeyStore(apiKeyStore)
    , m_httpClient(httpClient)
{
}

void LibraryCommand::run(const StringList &arguments, const std::string &library, const std::string &kobo, const std::string &devicePath)
{
    m_arguments = arguments;
    m_libraryArgument = library;

    const std::string action = wordAt(arguments, 0);
    const std::size_t count = arguments.size();
    const bool valid = (action == "libraries" && count == 1 && library.empty()) || (action == "series" && count >= 1)
        || (action == "collections" && count == 1) || (action == "collection" && count >= 2)
        || (action == "readlists" && count == 1) || (action == "readlist" && count >= 2);
    if (!valid) {
        fail(UsageError, Usage);
        return;
    }

    std::shared_ptr<SelectionStore> selection;
    const KoboTarget target = resolveSelectionTarget(m_settings, kobo, devicePath);
    if (target.ok) {
        selection = std::make_shared<SelectionStore>(target.selectionPath());
    } else {
        printLine(i18n("Note: no selection markers (%1)", target.errorString));
    }
    if (selection && !selection->load()) {
        printWarning(i18n("%1; books are shown without selection markers", selection->errorString()));
        selection.reset();
    }

    openKomgaSession(
        m_lifetime,
        m_settings,
        m_apiKeyStore,
        m_httpClient,
        [this, selection](const std::shared_ptr<KomgaClient> &client) {
            m_client = client;
            if (!selection) {
                start();
                return;
            }
            // Markers show the effective selection (SPEC-SELECTION.md §8).
            resolveSelection(m_client.get(), *selection, [this](const ResolvedSelection &resolved) {
                if (resolved.ok()) {
                    m_selection = std::set<std::string>(resolved.bookIds.cbegin(), resolved.bookIds.cend());
                } else {
                    printWarning(i18n("%1; books are shown without selection markers", resolved.errorString));
                }
                start();
            });
        },
        [this](int exitCode, const std::string &message) {
            fail(exitCode, message);
        });
}

void LibraryCommand::setUnlocked(bool unlocked)
{
    m_unlocked = unlocked;
}

void LibraryCommand::start()
{
    // Selection markers above were resolved unfiltered; listings leave adult series out.
    loadHiddenSeries(m_lifetime, m_settings, m_client.get(), m_unlocked, [this](const std::vector<KomgaSeries> &adult) {
        m_hiddenSeries = adult;
        m_client->setHiddenSeries(seriesIds(adult));
        fetchLibrariesAndDispatch();
    });
}

void LibraryCommand::fetchLibrariesAndDispatch()
{
    m_client->fetchLibraries([this](const KomgaResult<std::vector<KomgaLibrary>> &libraries) {
        if (failed(libraries)) {
            return;
        }
        m_libraries = libraries.value;
        if (!m_libraryArgument.empty()) {
            const auto resolution = resolveLibrary(m_libraries, m_libraryArgument);
            if (resolution.status != Resolution<KomgaLibrary>::Status::Found) {
                fail(UsageError, resolutionError(resolution, i18n("library"), m_libraryArgument, [](const KomgaLibrary &library) {
                         return library.id;
                     }));
                return;
            }
            m_libraryId = resolution.matches.front().id;
        }
        dispatch();
    });
}

void LibraryCommand::dispatch()
{
    const std::string action = m_arguments.front();
    const std::string argument = Text::join(wordsFrom(m_arguments, 1), " ");
    if (action == "libraries") {
        listLibraries();
    } else if (action == "series") {
        argument.empty() ? listSeries() : showSeries(argument);
    } else if (action == "collections") {
        listCollections();
    } else if (action == "collection") {
        showCollection(argument);
    } else if (action == "readlists") {
        listReadLists();
    } else {
        showReadList(argument);
    }
}

void LibraryCommand::listLibraries()
{
    if (m_libraries.empty()) {
        printLine(i18n("No libraries."));
        finished(Success);
        return;
    }

    struct State {
        std::map<std::string, int> counts;
        std::size_t pending = 0;
        bool failed = false;
    };
    auto state = std::make_shared<State>();
    state->pending = m_libraries.size();
    for (const KomgaLibrary &library : m_libraries) {
        m_client->countSeries(library.id, [this, state, id = library.id](const KomgaResult<int> &result) {
            if (state->failed) {
                return;
            }
            if (failed(result)) {
                state->failed = true;
                return;
            }
            state->counts.insert_or_assign(id, result.value);
            if (--state->pending > 0) {
                return;
            }
            for (const KomgaLibrary &library : sortedByName(m_libraries, &KomgaLibrary::name)) {
                // Adult series are left out; a library left with nothing is hidden.
                int hidden = 0;
                for (const KomgaSeries &series : m_hiddenSeries) {
                    hidden += series.libraryId == library.id ? 1 : 0;
                }
                const int visible = valueOf(state->counts, library.id) - hidden;
                if (hidden > 0 && visible <= 0) {
                    continue;
                }
                printLine(formatted("  %1  %2  %3", Text::padded(library.id, 13), Text::padded(library.name, 38), i18np("1 series", "%1 series", visible)));
            }
            finished(Success);
        });
    }
}

void LibraryCommand::listSeries()
{
    m_client->fetchSeries(m_libraryId, [this](const KomgaResult<std::vector<KomgaSeries>> &series) {
        if (failed(series)) {
            return;
        }
        if (series.value.empty()) {
            printLine(i18n("No series."));
            finished(Success);
            return;
        }

        // Selected books per series, from the metadata of each selected book.
        struct State {
            std::map<std::string, int> selectedPerSeries;
            std::size_t pending = 0;
        };
        auto state = std::make_shared<State>();
        auto print = [this, all = series.value, state]() {
            for (const KomgaSeries &item : sortedByName(all, &KomgaSeries::title)) {
                const int selected = valueOf(state->selectedPerSeries, item.id);
                std::string line = formatted("  %1  %2  %3", Text::padded(item.id, 13), Text::padded(seriesName(item), 38), i18np("1 book", "%1 books", item.booksCount));
                if (selected > 0) {
                    line += "  " + i18n("(%1 selected)", selected);
                }
                printLine(line);
            }
            finished(Success);
        };

        state->pending = m_selection.size();
        if (state->pending == 0) {
            print();
            return;
        }
        for (const std::string &bookId : m_selection) {
            m_client->fetchBook(bookId, [state, print](const KomgaResult<KomgaBook> &book) {
                if (book.ok()) {
                    ++state->selectedPerSeries[book.value.seriesId];
                }
                if (--state->pending == 0) {
                    print();
                }
            });
        }
    });
}

void LibraryCommand::showSeries(const std::string &argument)
{
    m_client->fetchSeries(m_libraryId, [this, argument](const KomgaResult<std::vector<KomgaSeries>> &series) {
        if (failed(series)) {
            return;
        }
        const auto resolution = resolveSeries(series.value, argument);
        if (resolution.status != Resolution<KomgaSeries>::Status::Found) {
            fail(UsageError, resolutionError(resolution, i18n("series"), argument, [this](const KomgaSeries &item) {
                     return formatted("%1 (%2)", item.id, libraryName(item.libraryId));
                 }));
            return;
        }

        m_client->fetchSeriesBooks(resolution.matches.front().id, [this](const KomgaResult<std::vector<KomgaBook>> &books) {
            if (failed(books)) {
                return;
            }
            const std::vector<KomgaBook> sorted = sortSeriesBooks(books.value);
            printBooks(sorted);
            const int selected = std::count_if(sorted.cbegin(), sorted.cend(), [this](const KomgaBook &book) {
                return contains(m_selection, book.id);
            });
            printBookCount(sorted.size(), selected);
            finished(Success);
        });
    });
}

void LibraryCommand::listCollections()
{
    m_client->fetchCollections(m_libraryId, [this](const KomgaResult<std::vector<KomgaCollection>> &collections) {
        if (failed(collections)) {
            return;
        }
        if (collections.value.empty()) {
            printLine(i18n("No collections."));
        }
        const std::set<std::string> hidden = seriesIds(m_hiddenSeries);
        for (const KomgaCollection &collection : sortedByName(collections.value, &KomgaCollection::name)) {
            std::size_t visible = 0;
            for (const std::string &id : collection.seriesIds) {
                visible += contains(hidden, id) ? 0 : 1;
            }
            if (visible == 0 && !collection.seriesIds.empty()) {
                continue;
            }
            printLine(formatted("  %1  %2  %3", Text::padded(collection.id, 13), Text::padded(collection.name, 38), i18np("1 series", "%1 series", visible)));
        }
        finished(Success);
    });
}

void LibraryCommand::showCollection(const std::string &argument)
{
    m_client->fetchCollections(m_libraryId, [this, argument](const KomgaResult<std::vector<KomgaCollection>> &collections) {
        if (failed(collections)) {
            return;
        }
        const auto resolution = resolveCollection(collections.value, argument);
        if (resolution.status != Resolution<KomgaCollection>::Status::Found) {
            fail(UsageError, resolutionError(resolution, i18n("collection"), argument, [](const KomgaCollection &item) {
                     return item.id;
                 }));
            return;
        }

        const KomgaCollection collection = resolution.matches.front();
        m_client->fetchCollectionSeries(collection.id, m_libraryId, [this, collection](const KomgaResult<std::vector<KomgaSeries>> &series) {
            if (failed(series)) {
                return;
            }
            showCollectionSeries(orderCollectionSeries(collection, series.value), 0, 0, 0);
        });
    });
}

void LibraryCommand::showCollectionSeries(const std::vector<KomgaSeries> &series, std::size_t index, int books, int selected)
{
    if (index >= series.size()) {
        if (series.empty()) {
            printLine(i18n("No series."));
        } else {
            printBookCount(books, selected);
        }
        finished(Success);
        return;
    }

    const KomgaSeries current = series.at(index);
    m_client->fetchSeriesBooks(current.id, [this, series, index, books, selected, current](const KomgaResult<std::vector<KomgaBook>> &result) {
        if (failed(result)) {
            return;
        }
        const std::vector<KomgaBook> sorted = sortSeriesBooks(result.value);
        printLine(formatted("## %1  [%2]", seriesName(current), current.id));
        printBooks(sorted, "   ");
        const int seriesSelected = std::count_if(sorted.cbegin(), sorted.cend(), [this](const KomgaBook &book) {
            return contains(m_selection, book.id);
        });
        showCollectionSeries(series, index + 1, books + sorted.size(), selected + seriesSelected);
    });
}

void LibraryCommand::listReadLists()
{
    m_client->fetchReadLists(m_libraryId, [this](const KomgaResult<std::vector<KomgaReadList>> &readLists) {
        if (failed(readLists)) {
            return;
        }
        if (readLists.value.empty()) {
            printLine(i18n("No read lists."));
        }
        for (const KomgaReadList &readList : sortedByName(readLists.value, &KomgaReadList::name)) {
            printLine(formatted("  %1  %2  %3", Text::padded(readList.id, 13), Text::padded(readList.name, 38), i18np("1 book", "%1 books", readList.bookIds.size())));
        }
        finished(Success);
    });
}

void LibraryCommand::showReadList(const std::string &argument)
{
    m_client->fetchReadLists(m_libraryId, [this, argument](const KomgaResult<std::vector<KomgaReadList>> &readLists) {
        if (failed(readLists)) {
            return;
        }
        const auto resolution = resolveReadList(readLists.value, argument);
        if (resolution.status != Resolution<KomgaReadList>::Status::Found) {
            fail(UsageError, resolutionError(resolution, i18n("read list"), argument, [](const KomgaReadList &item) {
                     return item.id;
                 }));
            return;
        }

        const KomgaReadList readList = resolution.matches.front();
        m_client->fetchReadListBooks(readList.id, m_libraryId, [this, readList](const KomgaResult<std::vector<KomgaBook>> &books) {
            if (failed(books)) {
                return;
            }
            const std::vector<KomgaBook> ordered = orderReadListBooks(readList, books.value);
            printBooks(ordered);
            const int selected = std::count_if(ordered.cbegin(), ordered.cend(), [this](const KomgaBook &book) {
                return contains(m_selection, book.id);
            });
            printBookCount(ordered.size(), selected);
            finished(Success);
        });
    });
}

void LibraryCommand::printBooks(const std::vector<KomgaBook> &books, const std::string &indent)
{
    for (const KomgaBook &book : books) {
        printLine(bookLine(book, contains(m_selection, book.id), indent));
    }
}

void LibraryCommand::printBookCount(int books, int selected)
{
    printLine(i18np("1 book, %2 selected.", "%1 books, %2 selected.", books, selected));
    printLine(i18n("Add books with: kobold select add <id>..."));
}

std::string LibraryCommand::seriesName(const KomgaSeries &series) const
{
    return showLibraries() ? formatted("%1 [%2]", series.title, libraryName(series.libraryId)) : series.title;
}

std::string LibraryCommand::libraryName(const std::string &libraryId) const
{
    for (const KomgaLibrary &library : m_libraries) {
        if (library.id == libraryId) {
            return library.name;
        }
    }
    return libraryId;
}

bool LibraryCommand::showLibraries() const
{
    return m_libraries.size() > 1;
}

template<typename T>
bool LibraryCommand::failed(const KomgaResult<T> &result)
{
    if (result.ok()) {
        return false;
    }
    fail(KomgaFailure, result.error.message);
    return true;
}

void LibraryCommand::fail(int exitCode, const std::string &message)
{
    printError(message);
    finished(exitCode);
}

} // namespace Kobold::Cli
