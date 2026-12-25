// SPDX-License-Identifier: MIT

#include "selectcommand.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/text.h"

#include <map>
#include <algorithm>
#include <memory>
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
#include "komgaclient.h"
#include "localfiles.h"
#include "selectionstore.h"
#include "shelflibrary.h"
#include "settings.h"
#include "syncexecutor.h"
#include "volumerange.h"

namespace Kobold::Cli
{

namespace
{
constexpr int SearchResultLimit = 25;
}

SelectCommand::SelectCommand(Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient)
    : m_settings(settings)
    , m_apiKeyStore(apiKeyStore)
    , m_httpClient(httpClient)
{
}

SelectCommand::~SelectCommand() = default;

void SelectCommand::run(const StringList &arguments, const Options &options)
{
    m_options = options;
    const std::string action = wordAt(arguments, 0);

    // Search works without a designated Kobo; it then shows no selection markers.
    const KoboTarget target = resolveSelectionTarget(m_settings, options.kobo, options.devicePath);
    if (!target.ok && action != "search") {
        fail(target.exitCode, target.errorString);
        return;
    }
    if (target.ok) {
        m_selection = std::make_unique<SelectionStore>(target.selectionPath());
        if (!m_selection->load()) {
            fail(UsageError, m_selection->errorString());
            return;
        }
        if (action != "search") {
            printLine(i18n("Selection of %1:", target.kobo.name));
        }
    } else {
        printLine(i18n("Note: no selection markers (%1)", target.errorString));
        m_selection = std::make_unique<SelectionStore>(std::string());
        m_selection->load();
    }

    const std::string usage = i18n(
        "usage: kobold select add <id>... | add --series <series> [--volumes <range>] | add --collection <collection> | add --readlist <readlist>\n"
        "       kobold select remove <id>... | remove --series|--collection|--readlist <name or id>\n"
        "       kobold select add-file <path>... | remove-file <path>...\n"
        "       kobold select list | search <text> [--library <library>]");

    const StringList rest = wordsFrom(arguments, 1);
    const int groupOptions = int(!options.series.empty()) + int(!options.collection.empty()) + int(!options.readList.empty());
    if (groupOptions > 1 || (options.hasVolumes && options.series.empty())) {
        fail(UsageError, usage);
        return;
    }

    if (groupOptions == 1) {
        if (!rest.empty() || (action != "add" && action != "remove")) {
            fail(UsageError, usage);
            return;
        }
        const GroupKind kind = !options.series.empty() ? GroupKind::Series : !options.collection.empty() ? GroupKind::Collection : GroupKind::ReadList;
        const std::string argument = !options.series.empty() ? options.series : !options.collection.empty() ? options.collection : options.readList;
        if (action == "remove") {
            if (options.hasVolumes) {
                fail(UsageError, usage);
                return;
            }
            removeGroup(kind, argument);
            return;
        }
        std::string volumes;
        if (options.hasVolumes) {
            const auto range = VolumeRange::parse(options.volumes);
            if (!range) {
                fail(UsageError, i18n("invalid volume range \"%1\"; examples: 1-10, 5, 1-3,7,10-", options.volumes));
                return;
            }
            volumes = range->toString();
        }
        addGroup(kind, argument, volumes);
        return;
    }

    if (action == "add-file" && !rest.empty()) {
        addFiles(rest);
    } else if (action == "remove-file" && !rest.empty()) {
        removeFiles(rest);
    } else if (action == "add" && !rest.empty()) {
        add(rest);
    } else if (action == "remove" && !rest.empty()) {
        remove(rest);
    } else if (action == "list" && rest.empty()) {
        list();
    } else if (action == "search" && !rest.empty()) {
        search(Text::join(rest, " "));
    } else {
        fail(UsageError, usage);
    }
}

void SelectCommand::add(const StringList &bookIds)
{
    withKomga([this, bookIds]() {
        fetchBooks(bookIds, [this, bookIds](const std::map<std::string, KomgaBook> &books, const std::map<std::string, KomgaError> &errors) {
            // All or nothing: one unknown id leaves the selection unchanged.
            if (!errors.empty()) {
                int exitCode = UsageError;
                for (const auto &[id, error] : errors) {
                    if (error.kind == KomgaError::Kind::NotFound) {
                        printError(i18n("unknown book id %1", id));
                    } else {
                        printError(formatted("%1: %2", id, error.message));
                        exitCode = KomgaFailure;
                    }
                }
                fail(exitCode, i18n("the selection was not changed"));
                return;
            }

            for (const std::string &bookId : bookIds) {
                const KomgaBook &book = valueOf(books, bookId);
                if (!m_selection->add(bookId)) {
                    printLine(i18n("Already selected: %1", bookLabel(book)));
                    continue;
                }
                printLine(i18n("Added: %1 (%2)", bookLabel(book), formatName(book)));
                if (!isSupportedMediaType(book.mediaType)) {
                    printWarning(i18n("%1 is not supported yet and will be skipped by sync", formatName(book)));
                }
            }
            if (!m_selection->save()) {
                fail(UsageError, m_selection->errorString());
                return;
            }
            finished(Success);
        });
    });
}

void SelectCommand::remove(const StringList &bookIds)
{
    StringList notDirect;
    int removed = 0;
    for (const std::string &bookId : bookIds) {
        if (m_selection->remove(bookId)) {
            ++removed;
        } else {
            notDirect.push_back(bookId);
        }
    }
    if (removed > 0 && !m_selection->save()) {
        fail(UsageError, m_selection->errorString());
        return;
    }
    printLine(i18np("Removed 1 book from the selection.", "Removed %1 books from the selection.", removed));

    if (notDirect.empty() || !m_selection->hasFollowedGroups()) {
        for (const std::string &bookId : notDirect) {
            printWarning(i18n("%1 is not in the selection", bookId));
        }
        finished(Success);
        return;
    }

    // Books selected through a group stay selected: say which group (SPEC-SELECTION.md §3).
    withKomga([this, notDirect]() {
        withResolvedSelection([this, notDirect](const ResolvedSelection &resolved) {
            for (const std::string &bookId : notDirect) {
                if (const ResolvedGroup *group = resolved.groupOf(bookId)) {
                    printWarning(i18n("%1 is selected through the followed %2; use --volumes or remove the %2", bookId, group->description()));
                } else {
                    printWarning(i18n("%1 is not in the selection", bookId));
                }
            }
            finished(Success);
        });
    });
}

void SelectCommand::addGroup(GroupKind kind, const std::string &argument, const std::string &volumes)
{
    withKomga([this, kind, argument, volumes]() {
        findGroup(kind, argument, [this, kind, volumes](const std::string &id) {
            switch (kind) {
            case GroupKind::Series:
                m_selection->followSeries(id, volumes);
                break;
            case GroupKind::Collection:
                m_selection->followCollection(id);
                break;
            case GroupKind::ReadList:
                m_selection->followReadList(id);
                break;
            }
            if (!m_selection->save()) {
                fail(UsageError, m_selection->errorString());
                return;
            }

            withResolvedSelection([this, id](const ResolvedSelection &resolved) {
                for (const ResolvedGroup &group : resolved.groups) {
                    if (group.id != id) {
                        continue;
                    }
                    const int skipped = std::count_if(group.books.cbegin(), group.books.cend(), [](const KomgaBook &book) {
                        return !isSupportedMediaType(book.mediaType) || book.mediaStatus != MediaStatusReady;
                    });
                    std::string line = i18np("Following %2: 1 book", "Following %2: %1 books", group.books.size(), group.description());
                    if (!group.volumes.empty()) {
                        line += i18n(" (volumes %1)", group.volumes);
                    }
                    printLine(line + '.');
                    if (skipped > 0) {
                        printWarning(i18np("1 of them will be skipped by sync (unsupported format or not analyzed by Komga)",
                                           "%1 of them will be skipped by sync (unsupported format or not analyzed by Komga)",
                                           skipped));
                    }
                }
                printLine(i18np("Effective selection: 1 book.", "Effective selection: %1 books.", resolved.bookIds.size()));
                finished(Success);
            });
        });
    });
}

void SelectCommand::removeGroup(GroupKind kind, const std::string &argument)
{
    const auto unfollow = [this, kind](const std::string &id) {
        switch (kind) {
        case GroupKind::Series:
            return m_selection->unfollowSeries(id);
        case GroupKind::Collection:
            return m_selection->unfollowCollection(id);
        case GroupKind::ReadList:
            return m_selection->unfollowReadList(id);
        }
        return false;
    };
    const auto done = [this](bool changed, const std::string &argument) {
        if (!changed) {
            printWarning(i18n("\"%1\" is not followed", argument));
            finished(Success);
            return;
        }
        if (!m_selection->save()) {
            fail(UsageError, m_selection->errorString());
            return;
        }
        printLine(i18n("Stopped following \"%1\". Books it selected leave the Kobo at the next sync, unless selected otherwise.", argument));
        finished(Success);
    };

    // A followed id is removed without asking Komga, so that a group deleted in Komga can
    // still be removed.
    if (unfollow(Text::trimmed(argument))) {
        done(true, argument);
        return;
    }
    withKomga([this, kind, argument, unfollow, done]() {
        findGroup(kind, argument, [argument, unfollow, done](const std::string &id) {
            done(unfollow(id), argument);
        });
    });
}

void SelectCommand::findGroup(GroupKind kind, const std::string &argument, std::function<void(const std::string &id)> found)
{
    // A shelf series is given by its id (kobold shelf series lists them).
    if (kind == GroupKind::Series && ShelfLibrary::isShelfId(argument)) {
        m_client->fetchOneSeries(argument, [this, argument, found](const KomgaResult<KomgaSeries> &series) {
            if (!series.ok()) {
                fail(UsageError, i18n("no series named \"%1\"", argument));
                return;
            }
            found(argument);
        });
        return;
    }
    withLibrary([this, kind, argument, found](const std::string &libraryId) {
        const auto report = [this, argument](auto resolution, const std::string &kindName, auto describe) {
            using Status = typename decltype(resolution)::Status;
            if (resolution.status == Status::Found) {
                return true;
            }
            if (resolution.status == Status::NotFound) {
                fail(UsageError, i18n("no %1 named \"%2\"", kindName, argument));
            } else {
                StringList candidates;
                for (const auto &item : resolution.matches) {
                    candidates.push_back(describe(item));
                }
                fail(UsageError, i18n("several %1 named \"%2\": %3; pass an id or --library", kindName, argument, Text::join(candidates, ", ")));
            }
            return false;
        };

        switch (kind) {
        case GroupKind::Series:
            m_client->fetchSeries(libraryId, [this, argument, found, report](const KomgaResult<std::vector<KomgaSeries>> &series) {
                if (!series.ok()) {
                    fail(KomgaFailure, series.error.message);
                    return;
                }
                const auto resolution = Browsing::resolveSeries(series.value, argument);
                if (report(resolution, i18n("series"), [](const KomgaSeries &item) {
                        return item.id;
                    })) {
                    found(resolution.matches.front().id);
                }
            });
            break;
        case GroupKind::Collection:
            m_client->fetchCollections(libraryId, [this, argument, found, report](const KomgaResult<std::vector<KomgaCollection>> &collections) {
                if (!collections.ok()) {
                    fail(KomgaFailure, collections.error.message);
                    return;
                }
                const auto resolution = Browsing::resolveCollection(collections.value, argument);
                if (report(resolution, i18n("collection"), [](const KomgaCollection &item) {
                        return item.id;
                    })) {
                    found(resolution.matches.front().id);
                }
            });
            break;
        case GroupKind::ReadList:
            m_client->fetchReadLists(libraryId, [this, argument, found, report](const KomgaResult<std::vector<KomgaReadList>> &readLists) {
                if (!readLists.ok()) {
                    fail(KomgaFailure, readLists.error.message);
                    return;
                }
                const auto resolution = Browsing::resolveReadList(readLists.value, argument);
                if (report(resolution, i18n("read list"), [](const KomgaReadList &item) {
                        return item.id;
                    })) {
                    found(resolution.matches.front().id);
                }
            });
            break;
        }
    });
}

void SelectCommand::addFiles(const StringList &paths)
{
    // Every file is checked before anything changes (SPEC-LOCAL.md §2).
    StringList absolutePaths;
    for (const std::string &path : paths) {
        if (!Files::isFile(path)) {
            fail(UsageError, i18n("%1 is not a file", path));
            return;
        }
        if (LocalFiles::mediaTypeFor(path).empty()) {
            fail(UsageError, i18n("%1 is not an EPUB, PDF, CBZ or CBR file", path));
            return;
        }
        absolutePaths.push_back(Files::absolute(path));
    }
    for (const std::string &path : absolutePaths) {
        printLine(m_selection->addLocalFile(path) ? i18n("Added: %1", path) : i18n("Already selected: %1", path));
    }
    if (!m_selection->save()) {
        fail(UsageError, m_selection->errorString());
        return;
    }
    finished(Success);
}

void SelectCommand::removeFiles(const StringList &paths)
{
    for (const std::string &path : paths) {
        const std::string absolutePath = Files::absolute(path);
        if (m_selection->removeLocalFile(absolutePath)) {
            printLine(i18n("Removed: %1 (it leaves the Kobo at the next sync, after confirmation)", absolutePath));
        } else {
            printWarning(i18n("%1 is not in the selection", absolutePath));
        }
    }
    if (!m_selection->save()) {
        fail(UsageError, m_selection->errorString());
        return;
    }
    finished(Success);
}

void SelectCommand::printLocalFiles()
{
    const StringList files = m_selection->localFiles();
    if (files.empty()) {
        return;
    }
    printLine(i18n("Local files:"));
    for (const std::string &path : files) {
        printLine("  " + (Files::exists(path) ? path : i18n("%1 (missing on the computer)", path)));
    }
}

void SelectCommand::list()
{
    if (m_selection->bookIds().empty() && !m_selection->hasFollowedGroups()) {
        if (!m_selection->localFiles().empty()) {
            printLocalFiles();
            finished(Success);
            return;
        }
        printLine(i18n("The selection is empty. Find books with: kobold select search <text> or kobold library series"));
        finished(Success);
        return;
    }

    withKomga([this]() {
        withResolvedSelection([this](const ResolvedSelection &resolved) {
            auto hiddenItems = std::make_shared<int>(0);
            const auto printGroups = [this, &resolved, hiddenItems](ResolvedGroup::Kind kind, const std::string &title) {
                printLine(title);
                bool any = false;
                for (const ResolvedGroup &group : resolved.groups) {
                    if (group.kind != kind) {
                        continue;
                    }
                    if (kind == ResolvedGroup::Kind::Series && contains(m_hiddenSeries, group.id)) {
                        ++*hiddenItems;
                        continue;
                    }
                    any = true;
                    std::string line = formatted("  %1  %2", Text::padded(group.id, 13), Text::padded(group.name, 28));
                    if (!group.volumes.empty()) {
                        line += "  " + Text::padded(i18n("volumes %1", group.volumes), 14);
                    }
                    printLine(line + "  " + i18np("1 book", "%1 books", group.books.size()));
                }
                if (!any) {
                    printLine("  " + i18n("(none)"));
                }
            };
            printGroups(ResolvedGroup::Kind::Series, i18n("Series:"));
            printGroups(ResolvedGroup::Kind::Collection, i18n("Collections:"));
            printGroups(ResolvedGroup::Kind::ReadList, i18n("Read lists:"));

            const StringList bookIds = resolved.directBookIds;
            const std::size_t effective = resolved.bookIds.size();
            const auto finish = [this, effective, hiddenItems]() {
                printLocalFiles();
                if (*hiddenItems > 0) {
                    printLine(i18np("1 item hidden", "%1 items hidden", *hiddenItems));
                }
                printLine(i18np("Effective selection: 1 book.", "Effective selection: %1 books.", effective));
                finished(Success);
            };
            printLine(i18n("Books:"));
            if (bookIds.empty()) {
                printLine("  " + i18n("(none)"));
                finish();
                return;
            }
            fetchBooks(bookIds, [this, bookIds, finish, hiddenItems](const std::map<std::string, KomgaBook> &books, const std::map<std::string, KomgaError> &errors) {
                for (const std::string &bookId : bookIds) {
                    if (contains(books, bookId) && contains(m_hiddenSeries, valueOf(books, bookId).seriesId)) {
                        ++*hiddenItems;
                    } else if (contains(books, bookId)) {
                        printBook(valueOf(books, bookId), false);
                    } else {
                        printLine(
                            formatted("  %1  %2  (%3)", Text::padded(bookId, 13), Text::padded("?", 5), valueOf(errors, bookId).message));
                    }
                }
                finish();
            });
        });
    });
}

void SelectCommand::search(const std::string &text)
{
    withKomga([this, text]() {
        withLibrary([this, text](const std::string &libraryId) {
            withResolvedSelection([this, text, libraryId](const ResolvedSelection &resolved) {
                m_client->searchBooks(
                    text,
                    SearchResultLimit,
                    [this, resolved](const KomgaResult<std::vector<KomgaBook>> &result) {
                        if (!result.ok()) {
                            fail(KomgaFailure, result.error.message);
                            return;
                        }
                        if (result.value.empty()) {
                            printLine(i18n("No book matches."));
                            finished(Success);
                            return;
                        }
                        for (const KomgaBook &book : result.value) {
                            if (!contains(m_hiddenSeries, book.seriesId)) {
                                printBook(book, contains(resolved, book.id));
                            }
                        }
                        printLine(i18n("* = already selected. Add books with: kobold select add <id>..."));
                        finished(Success);
                    },
                    libraryId);
            });
        });
    });
}

void SelectCommand::withLibrary(std::function<void(const std::string &libraryId)> done)
{
    if (m_options.library.empty()) {
        done(std::string());
        return;
    }
    m_client->fetchLibraries([this, done](const KomgaResult<std::vector<KomgaLibrary>> &libraries) {
        if (!libraries.ok()) {
            fail(KomgaFailure, libraries.error.message);
            return;
        }
        const auto resolution = Browsing::resolveLibrary(libraries.value, m_options.library);
        if (resolution.status != Browsing::Resolution<KomgaLibrary>::Status::Found) {
            fail(UsageError,
                 resolution.status == Browsing::Resolution<KomgaLibrary>::Status::NotFound
                     ? i18n("no library named \"%1\"", m_options.library)
                     : i18n("several libraries named \"%1\"; pass an id", m_options.library));
            return;
        }
        done(resolution.matches.front().id);
    });
}

void SelectCommand::withResolvedSelection(std::function<void(const ResolvedSelection &)> done)
{
    resolveSelection(m_client.get(), *m_selection, [this, done](const ResolvedSelection &resolved) {
        if (!resolved.ok()) {
            fail(resolved.status == ResolvedSelection::Status::GroupMissing ? UsageError : KomgaFailure, resolved.errorString);
            return;
        }
        done(resolved);
    });
}

void SelectCommand::fetchBooks(const StringList &bookIds, std::function<void(const std::map<std::string, KomgaBook> &, const std::map<std::string, KomgaError> &)> done)
{
    struct State {
        std::map<std::string, KomgaBook> books;
        std::map<std::string, KomgaError> errors;
        std::size_t pending = 0;
    };
    auto state = std::make_shared<State>();
    state->pending = bookIds.size();
    for (const std::string &bookId : bookIds) {
        m_client->fetchBook(bookId, [state, bookId, done](const KomgaResult<KomgaBook> &result) {
            if (result.ok()) {
                state->books.insert_or_assign(bookId, result.value);
            } else {
                state->errors.insert_or_assign(bookId, result.error);
            }
            if (--state->pending == 0) {
                done(state->books, state->errors);
            }
        });
    }
}

void SelectCommand::withKomga(std::function<void()> onReady)
{
    openKomgaSession(
        m_lifetime,
        m_settings,
        m_apiKeyStore,
        m_httpClient,
        [this, onReady](const std::shared_ptr<KomgaClient> &client) {
            m_client = client;
            loadHiddenSeries(m_lifetime, m_settings, m_client.get(), m_options.unlocked, [this, onReady](const std::vector<KomgaSeries> &adult) {
                m_hiddenSeries = seriesIds(adult);
                onReady();
            });
        },
        [this](int exitCode, const std::string &message) {
            fail(exitCode, message);
        });
}

void SelectCommand::printBook(const KomgaBook &book, bool selected)
{
    printLine(bookLine(book, selected));
}

void SelectCommand::fail(int exitCode, const std::string &message)
{
    printError(message);
    finished(exitCode);
}

} // namespace Kobold::Cli
