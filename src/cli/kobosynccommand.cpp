// SPDX-License-Identifier: MIT

#include "kobosynccommand.h"
#include "base/containers.h"
#include "base/eventloop.h"
#include "base/i18n.h"

#include <map>
#include <string>

#include "commandline.h"
#include "console.h"
#include "exitcode.h"
#include "kobosyncrunner.h"

namespace Kobold::Cli
{

int runKoboSyncCommand(Settings *settings,
                       ApiKeyStore *apiKeyStore,
                       HttpClient *httpClient,
                       const StringList &arguments,
                       const KoboSyncCommandOptions &options)
{
    static const std::map<std::string, KoboSyncRunner::Action> actions{
        {"status", KoboSyncRunner::Action::Status},
        {"install", KoboSyncRunner::Action::Install},
        {"uninstall", KoboSyncRunner::Action::Uninstall},
        {"reinstall", KoboSyncRunner::Action::Reinstall},
        {"set-key", KoboSyncRunner::Action::SetKey},
        {"reset", KoboSyncRunner::Action::Reset},
        {"sideload-on", KoboSyncRunner::Action::SideloadOn},
        {"sideload-off", KoboSyncRunner::Action::SideloadOff},
    };
    const std::string name = wordAt(arguments, 0);
    if (arguments.size() != 1 || !contains(actions, name)) {
        printError(i18n("usage: kobold kobo-sync status | install [--key-from-stdin] | uninstall [--delete-key] | reinstall | set-key [--create] "
                        "[--delete-old] | reset [--yes] | sideload-on | sideload-off"));
        return UsageError;
    }

    KoboSyncRunner::Options runOptions;
    runOptions.action = valueOf(actions, name);
    runOptions.dryRun = options.dryRun;
    runOptions.kobo = options.kobo;
    runOptions.devicePath = options.devicePath;
    runOptions.createKey = options.create;
    runOptions.deleteOldKey = options.deleteOld;
    runOptions.deleteKey = options.deleteKey;

    const bool readsKey = (runOptions.action == KoboSyncRunner::Action::Install && options.keyFromStdin)
        || (runOptions.action == KoboSyncRunner::Action::SetKey && !options.create);
    if (readsKey && !options.dryRun) {
        runOptions.pastedKey = readSecret(i18n("Komga API key for the Kobo: "));
        if (runOptions.pastedKey.empty()) {
            printError(i18n("no API key read from standard input"));
            return UsageError;
        }
    } else if (readsKey) {
        runOptions.pastedKey = "****";
    }

    if (runOptions.action == KoboSyncRunner::Action::Reset && !options.yes && !options.dryRun) {
        if (!isInteractive()) {
            printError(i18n("kobo-sync reset asks for confirmation; pass --yes to skip it"));
            return UsageError;
        }
        const std::string answer = readLine(i18n("Every book will be downloaded again by the Kobo. Continue? [y/N] "));
        if (!isYes(answer)) {
            printLine(i18n("Nothing was changed."));
            return Success;
        }
    }

    KoboSyncRunner runner(settings, apiKeyStore, httpClient);
    runner.output.connect([](Runner::OutputKind kind, const std::string &text) {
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
    // Komga refused to create a key with the API key: sign in once (§4.2).
    runner.credentialsNeeded.connect([&runner]() {
        if (!isInteractive()) {
            printError(i18n("Komga does not let the API key create keys; run this in a terminal to sign in, or pass --key-from-stdin"));
            runner.cancelCredentials();
            return;
        }
        printLine(i18n("Komga asks for your email and password to create the Kobo's key. They are used once and not kept."));
        const std::string email = readLine(i18n("Komga email: "));
        const std::string password = readSecret(i18n("Komga password: "));
        if (email.empty() || password.empty()) {
            runner.cancelCredentials();
            return;
        }
        runner.provideCredentials(email, password);
    });

    return runToEnd([&runner, &runOptions](const std::function<void(int)> &finished) {
        runner.finished.connect(finished);
        runner.run(runOptions);
    });
}

} // namespace Kobold::Cli
