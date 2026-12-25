// SPDX-License-Identifier: MIT

#include "configcommand.h"
#include "base/containers.h"
#include "base/eventloop.h"
#include "base/httpclient.h"
#include "base/i18n.h"
#include "base/logging.h"
#include "base/text.h"

#include <map>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "commandline.h"
#include "console.h"
#include "devicecommand.h"
#include "kobobookscommand.h"
#include "diagnosticsrunner.h"
#include "exitcode.h"
#include "kobosynccommand.h"
#include "parentalcommand.h"
#include "removalprompt.h"
#include "shelfcommand.h"
#include "kobotarget.h"
#include "librarycommand.h"
#include "progressrunner.h"
#include "selectcommand.h"
#include "syncrunner.h"

#include "apikeystore.h"
#include "comicsetup.h"
#include "deviceidentity.h"
#include "devicelocator.h"
#include "kobold_version.h"
#include "settings.h"




using namespace Kobold;
using namespace Kobold::Cli;

namespace
{
constexpr const char *License =
    "Permission is hereby granted, free of charge, to any person obtaining a copy\n"
    "of this software and associated documentation files (the \"Software\"), to deal\n"
    "in the Software without restriction, including without limitation the rights\n"
    "to use, copy, modify, merge, publish, distribute, sublicense, and/or sell\n"
    "copies of the Software, and to permit persons to whom the Software is\n"
    "furnished to do so, subject to the following conditions:\n"
    "\n"
    "The above copyright notice and this permission notice shall be included in all\n"
    "copies or substantial portions of the Software.\n"
    "\n"
    "THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR\n"
    "IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,\n"
    "FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE\n"
    "AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER\n"
    "LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,\n"
    "OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE\n"
    "SOFTWARE.\n";

// Prints what a runner reports.
void attachConsole(Runner *runner)
{
    runner->output.connect([](Runner::OutputKind kind, const std::string &text) {
        switch (kind) {
        case Runner::OutputKind::Line:
            printLine(text);
            break;
        case Runner::OutputKind::Warning:
            printWarning(text);
            break;
        case Runner::OutputKind::Error:
            printError(text);
            break;
        }
    });
}

// The commands, for the help.
std::string commandList()
{
    return i18n(
        "Commands:\n"
        "  config set-url <url>   Set the Komga server URL\n"
        "  config set-api-key     Read the Komga API key from standard input and store it\n"
        "  config show            Show the configuration (never the API key)\n"
        "  config set-profile <p> Set the KCC comic profile of the connected Kobo (--clear removes it)\n"
        "  device                 Show the connected Kobo (name, model, profile, selection)\n"
        "  device list            List the known Kobos\n"
        "  device rename <name>   Rename a Kobo (--kobo to choose which)\n"                                            "  device mount           Mount a Kobo that is plugged in but not mounted\n"
        "  device eject           Eject the Kobo so that it indexes its books (--all for every one)\n"
        "  device books           List every book of the Kobo (--hidden, --visible, --origin, --search)\n"
        "  device hide <id>... | show <id>...\n"
        "                         Hide books from the Kobo's library, or show them again\n"
        "  device mark-read <id>... | mark-unread <id>...\n"
        "                         Change the read status of books on the Kobo\n"
        "  device delete <id>...  Delete Komga books and files from the Kobo (undoable; not store books)\n"
        "  device history | undo [<batch>]\n"
        "                         List or undo the changes made to the Kobo's books\n"
        "  device backups | restore <backup>\n"
        "                         List or restore the backups of the Kobo's database\n"
        "  select search <text>   Search Komga for books\n"
        "  select add <id>...     Add books to the selection\n"
        "  select add --series <s> [--volumes <range>] | --collection <c> | --readlist <r>\n"
        "                         Follow a series, collection or read list\n"
        "  select remove <id>...  Remove books from the selection\n"
        "  select add-file <path>...  Add files from the computer (EPUB, PDF, CBZ, CBR)\n"
        "  select remove-file <path>...\n"
        "                         Take files from the computer out of the selection\n"
        "  select list            List the selected books\n"
        "  library libraries      List the Komga libraries\n"
        "  library series [<series>]            List series, or the books of one\n"
        "  library collections | collection <c> List collections, or the books of one\n"
        "  library readlists | readlist <r>     List read lists, or the books of one\n"
        "  sync                   Copy the selected books to the Kobo and remove deselected ones\n"
        "  pull-progress          Send reading progress from the Kobo to Komga\n"
        "  status                 Show the configuration, the Kobo and the pending changes\n"
        "  doctor                 Check dependencies and configuration\n"
        "  kobo-sync status       Show the Komga sync endpoint of a Kobo\n"
        "  kobo-sync install      Point the Kobo to Komga's own Kobo sync (creates its key)\n"
        "  kobo-sync uninstall    Point the Kobo back to the Kobo Store\n"
        "  kobo-sync reinstall    Write the endpoint again, after a firmware update\n"
        "  kobo-sync set-key      Change the Kobo's Komga key (standard input, or --create)\n"
        "  kobo-sync reset        Make the Kobo download every book again from Komga\n"
        "  parental status        Show parental control (enable, disable, set-age, add-keyword, remove-keyword)\n"
        "  shelf add <name> <folder>  Add a shelf: a folder of books outside Komga, scanned by Kobold\n"
        "  shelf scan [<shelf>]   Scan shelves for new, changed and missing books\n"
        "  shelf list | series [<shelf>] | books <series> | show <book or series>\n"
        "                         Browse shelves (also: remove, rename)\n"
        "  shelf edit <book or series>... --set <field>=<value> --unset <field>\n"
        "                         Edit metadata; several books share series, authors, genres, age...\n"
        "  shelf lookup <book or series>  Find metadata online (Open Library, Google Books, ComicVine)\n"
        "  shelf export <file> | import <file>  Move the edits to another computer\n"
        "  shelf create-library [<folder>]  Create a Kobold Library folder (in Documents) as a shelf\n"
        "  shelf set-comicvine-key  Read the ComicVine API key from standard input and store it");
}
}

int main(int argc, char *argv[])
{
    I18n::setup();
    EventLoop loop;

    CommandLine line;
    line.addShortOption('h', "help", i18n("Show this help."));
    line.addShortOption('v', "version", i18n("Show the version."));
    line.addOption("author", i18n("Show who wrote Kobold."));
    line.addOption("license", i18n("Show the license."));
    line.addOption("no-check", i18n("config set-api-key: store the key without checking it against Komga."));
    line.addOption("clear", i18n("config set-profile: remove the comic profile override of the Kobo."));
    line.addOption("device", i18n("Use the Kobo mounted at <path> instead of detecting it."), "path");
    line.addOption("verbose", i18n("Print debug messages."));
    line.addOption("dry-run", i18n("sync, pull-progress, kobo-sync: print the planned changes without modifying anything."));
    line.addOption("force-url-change", i18n("sync: accept a Kobo previously synced from another Komga server."));
    line.addOption("library", i18n("library, select search: only consider the Komga library <library> (id or name)."), "library");
    line.addOption("series", i18n("select add/remove: follow or stop following the series <series> (id or name)."), "series");
    line.addOption("collection", i18n("select add/remove: follow or stop following the collection <collection>."), "collection");
    line.addOption("readlist", i18n("select add/remove: follow or stop following the read list <readlist>."), "readlist");
    line.addOption("volumes", i18n("select add --series: only the volumes in <range>, e.g. 1-10 or 1-3,7,10-."), "range");
    line.addOption("kobo", i18n("The Kobo to work on, by name or serial number (see kobold device list)."), "kobo");
    line.addOption("key-from-stdin", i18n("kobo-sync install: read the Kobo's Komga key from standard input."));
    line.addOption("create", i18n("kobo-sync set-key: create a new Komga key instead of reading one."));
    line.addOption("delete-old", i18n("kobo-sync set-key: delete the former key in Komga."));
    line.addOption("delete-key", i18n("kobo-sync uninstall: also delete the Kobo's key in Komga."));
    line.addOption("yes", i18n("sync, kobo-sync reset, device hide/show/undo/restore: answer every question with its default."));
    line.addOption("remove-deselected", i18n("sync: remove the books that left the selection without asking."));
    line.addOption("remove-missing", i18n("sync: remove the books their library (Komga or a shelf) no longer has, without asking."));
    line.addOption("eject", i18n("sync: eject the Kobo afterwards when the sync changed it."));
    line.addOption("unlock", i18n("Ask for the parental PIN and show adult content."));
    line.addOption("reset-pin", i18n("parental disable: forget a lost PIN."));
    line.addOption("hidden", i18n("device books: only the hidden books."));
    line.addOption("visible", i18n("device books: only the books shown on the Kobo."));
    line.addOption("origin", i18n("device books: only the books from <origin>: store, komga, kobold or other."), "origin");
    line.addOption("search", i18n("device books: only the books whose title, author or series contains <text>."), "text");
    line.addOption("set", i18n("shelf edit: set <field>=<value> (repeat for several fields)."), "field=value");
    line.addOption("unset", i18n("shelf edit: clear the manual value of <field>, falling back to the next source."), "field");
    line.addOption("pick", i18n("shelf lookup: use result <n> (1 is the first)."), "n");
    line.addOption("fields", i18n("shelf lookup: apply these fields (comma separated, or all)."), "fields");
    line.addOption("all", i18n("sync, pull-progress: run for every connected Kobo."));

    std::string error;
    if (!line.parse(StringList(argv + 1, argv + argc), &error)) {
        std::fprintf(stderr, "kobold: %s\n", error.c_str());
        return EXIT_FAILURE;
    }
    if (line.isSet("author")) {
        printLine(i18n("Kobold was written by:"));
        printLine("    Jonathan St-Michel");
        printLine(i18n("Please report bugs to %1.", "https://github.com/Kodara-me/kobold/issues"));
        return Success;
    }
    if (line.isSet("license")) {
        printLine(i18n("This program is distributed under the terms of the MIT License.") + "\n");
        printLine(License);
        return Success;
    }
    if (line.isSet("version")) {
        printLine(formatted("kobold %1", KOBOLD_VERSION_STRING));
        return Success;
    }
    const auto help = [&line]() {
        return line.help(i18n("Synchronize Komga books with a Kobo e-reader") + "\n\n" + commandList(), i18n("Command to run, see above."));
    };
    if (line.isSet("help")) {
        std::fputs(help().c_str(), stdout);
        return Success;
    }
    if (line.isSet("verbose")) {
        Log::showDetails();
    }

    const StringList arguments = line.words();
    const std::string command = wordAt(arguments, 0);

    if (line.isSet("all") && command != "sync" && command != "pull-progress" && command != "device") {
        printError(i18n("--all only applies to sync, pull-progress and device eject"));
        return UsageError;
    }

    Settings settings;
    ApiKeyStore apiKeyStore;
    HttpClient httpClient;

    if (command == "parental") {
        return runParentalCommand(&settings, wordsFrom(arguments, 1), line.isSet("reset-pin"));
    }
    // Adult content stays hidden unless the PIN is given (SPEC-PARENTAL.md §4).
    const bool unlocked = line.isSet("unlock") && unlockParental(&settings);
    if (line.isSet("unlock") && !unlocked) {
        return UsageError;
    }

    if (command == "config") {
        ConfigCommand config(&settings, &apiKeyStore, &httpClient);
        return runToEnd([&](const std::function<void(int)> &finished) {
            config.finished.connect(finished);
            config.run(wordsFrom(arguments, 1),
                       ConfigCommand::Options{line.isSet("no-check"), line.isSet("clear"), line.value("device"), line.value("kobo")});
        });
    }

    if (command == "library") {
        LibraryCommand library(&settings, &apiKeyStore, &httpClient);
        library.setUnlocked(unlocked);
        return runToEnd([&](const std::function<void(int)> &finished) {
            library.finished.connect(finished);
            library.run(wordsFrom(arguments, 1), line.value("library"), line.value("kobo"), line.value("device"));
        });
    }

    if (command == "select") {
        SelectCommand select(&settings, &apiKeyStore, &httpClient);
        return runToEnd([&](const std::function<void(int)> &finished) {
            select.finished.connect(finished);
            SelectCommand::Options options;
            options.library = line.value("library");
            options.series = line.value("series");
            options.collection = line.value("collection");
            options.readList = line.value("readlist");
            options.hasVolumes = line.isSet("volumes");
            options.volumes = line.value("volumes");
            options.kobo = line.value("kobo");
            options.devicePath = line.value("device");
            options.unlocked = unlocked;
            select.run(wordsFrom(arguments, 1), options);
        });
    }

    if (command == "status" || command == "doctor") {
        DiagnosticsRunner doctor(command == "status" ? DiagnosticsRunner::Mode::Status : DiagnosticsRunner::Mode::Doctor,
                                 &settings,
                                 &apiKeyStore,
                                 &httpClient);
        attachConsole(&doctor);
        doctor.setUnlocked(unlocked);
        return runToEnd([&](const std::function<void(int)> &finished) {
            doctor.finished.connect(finished);
            doctor.run(line.value("device"), line.value("kobo"));
        });
    }

    // Removals (SPEC-UNSYNC.md §5): flags answer in advance; --yes takes the defaults; a
    // terminal asks; otherwise nothing is removed.
    // SPEC-MOUNT.md §4: --eject, or the setting.
    const bool ejectAfterSync = !line.isSet("dry-run") && (line.isSet("eject") || settings.ejectAfterSync());
    const bool removalFlags = line.isSet("remove-deselected") || line.isSet("remove-missing");
    const auto syncOptions = [&](const std::string &devicePath, const std::string &kobo) {
        SyncRunner::Options options;
        options.dryRun = line.isSet("dry-run");
        options.forceUrlChange = line.isSet("force-url-change");
        options.devicePath = devicePath;
        options.kobo = kobo;
        options.hideAdult = !unlocked;
        options.askRemovals = !removalFlags && (line.isSet("yes") || isInteractive());
        options.removeDeselected = line.isSet("remove-deselected");
        options.removeMissing = line.isSet("remove-missing");
        return options;
    };
    const auto attachRemovalPrompts = [&](SyncRunner *sync) {
        sync->removalsToConfirm.connect([&, sync](const std::vector<RemovalQuestion> &questions) {
            if (line.isSet("yes")) {
                sync->answerRemovals({});
                return;
            }
            bool cancelled = false;
            const std::map<std::string, bool> answers = askRemovals(questions, sync->hiddenContent(), &cancelled);
            cancelled ? sync->cancelRemovals() : sync->answerRemovals(answers);
        });
    };

    // Runs start(mountPoint, finished) for every connected Kobo, one after the other.
    const auto runForAll = [&](const std::function<void(const std::string &mountPoint, const std::function<void(int)> &finished)> &start,
                               const std::function<int(int code)> &afterwards) {
        if (line.isSet("kobo") || line.isSet("device")) {
            printError(i18n("--all cannot be combined with --kobo or --device"));
            return int(UsageError);
        }
        const std::vector<ConnectedKobo> kobos = connectedKobos(&settings);
        if (kobos.empty()) {
            printError(i18n("no Kobo connected"));
            return int(DeviceError);
        }
        std::vector<int> codes;
        for (const ConnectedKobo &device : kobos) {
            printLine(formatted("== %1 (%2) at %3", device.kobo.name, device.kobo.serial, device.mountPoint));
            codes.push_back(afterwards(runToEnd([&](const std::function<void(int)> &finished) {
                start(device.mountPoint, finished);
            })));
            printLine(std::string());
        }
        return combineExitCodes(codes);
    };

    if (command == "pull-progress" && line.isSet("all")) {
        std::unique_ptr<ProgressRunner> pull;
        return runForAll([&](const std::string &mountPoint, const std::function<void(int)> &finished) {
            pull = std::make_unique<ProgressRunner>(&settings, &apiKeyStore, &httpClient);
            attachConsole(pull.get());
            pull->finished.connect(finished);
            pull->run(ProgressRunner::Options{line.isSet("dry-run"), mountPoint, std::string(), {}, !unlocked});
        }, [](int code) {
            return code;
        });
    }

    if (command == "sync" && line.isSet("all")) {
        std::unique_ptr<SyncRunner> sync;
        return runForAll([&](const std::string &mountPoint, const std::function<void(int)> &finished) {
            sync = std::make_unique<SyncRunner>(&settings, &apiKeyStore, &httpClient);
            attachConsole(sync.get());
            sync->finished.connect(finished);
            attachRemovalPrompts(sync.get());
            sync->run(syncOptions(mountPoint, std::string()));
        }, [&](int code) {
            const bool eject = ejectAfterSync && code <= PartialFailure && sync->changedKobo();
            return eject ? std::max(code, ejectKobo(&settings, sync->deviceRoot())) : code;
        });
    }

    if (command == "pull-progress") {
        ProgressRunner pull(&settings, &apiKeyStore, &httpClient);
        attachConsole(&pull);
        return runToEnd([&](const std::function<void(int)> &finished) {
            pull.finished.connect(finished);
            pull.run(ProgressRunner::Options{line.isSet("dry-run"), line.value("device"), line.value("kobo"), {}, !unlocked});
        });
    }

    if (command == "sync") {
        SyncRunner sync(&settings, &apiKeyStore, &httpClient);
        attachConsole(&sync);
        attachRemovalPrompts(&sync);
        const int code = runToEnd([&](const std::function<void(int)> &finished) {
            sync.finished.connect(finished);
            sync.run(syncOptions(line.value("device"), line.value("kobo")));
        });
        if (ejectAfterSync && code <= PartialFailure && sync.changedKobo()) {
            return std::max(code, ejectKobo(&settings, sync.deviceRoot()));
        }
        return code;
    }

    if (command == "shelf") {
        ShelfCommandOptions options;
        options.unlocked = unlocked;
        options.sets = line.values("set");
        options.unsets = line.values("unset");
        options.pick = int(Text::toInteger(line.value("pick")).value_or(0));
        options.fields = Text::splitNonEmpty(line.value("fields"), ',');
        options.yes = line.isSet("yes");
        options.httpClient = &httpClient;
        return runShelfCommand(&settings, wordsFrom(arguments, 1), options);
    }

    if (command == "kobo-sync") {
        KoboSyncCommandOptions options;
        options.dryRun = line.isSet("dry-run");
        options.keyFromStdin = line.isSet("key-from-stdin");
        options.create = line.isSet("create");
        options.deleteOld = line.isSet("delete-old");
        options.deleteKey = line.isSet("delete-key");
        options.yes = line.isSet("yes");
        options.kobo = line.value("kobo");
        options.devicePath = line.value("device");
        return runKoboSyncCommand(&settings, &apiKeyStore, &httpClient, wordsFrom(arguments, 1), options);
    }

    if (command == "device" && isKoboBooksCommand(wordAt(arguments, 1))) {
        KoboBooksCommandOptions options;
        options.kobo = line.value("kobo");
        options.devicePath = line.value("device");
        options.yes = line.isSet("yes");
        options.unlocked = unlocked;
        options.hiddenOnly = line.isSet("hidden");
        options.visibleOnly = line.isSet("visible");
        options.origin = line.value("origin");
        options.search = line.value("search");
        return runKoboBooksCommand(&settings, &apiKeyStore, &httpClient, wordsFrom(arguments, 1), options);
    }

    if (command == "device") {
        return runDeviceCommand(&settings, wordsFrom(arguments, 1), line.value("kobo"), line.value("device"), line.isSet("all"));
    }

    if (command.empty()) {
        std::fputs(help().c_str(), stdout);
        return UsageError;
    }
    printError(i18n("unknown command \"%1\"; see kobold --help", command));
    return UsageError;
}
