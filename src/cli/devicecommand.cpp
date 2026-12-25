// SPDX-License-Identifier: MIT

#include "devicecommand.h"
#include "base/containers.h"
#include "base/eventloop.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>
#include <vector>
#include "comicsetup.h"
#include "commandline.h"
#include "console.h"
#include "exitcode.h"
#include "kobomounter.h"
#include "kobotarget.h"

#include "deviceidentity.h"
#include "selectionstore.h"
#include "settings.h"

namespace Kobold::Cli
{

namespace
{
std::string selectionSummary(const std::string &serial)
{
    SelectionStore selection(SelectionStore::koboFilePath(serial));
    if (!selection.load()) {
        return selection.errorString();
    }
    const std::size_t groups = selection.followedSeries().size() + selection.followedCollections().size() + selection.followedReadLists().size();
    return i18n("%1 book(s), %2 followed group(s)", selection.bookIds().size(), groups);
}

std::string modelOf(int productId)
{
    if (const auto model = koboModel(productId)) {
        return formatted("%1 (%2)", model->name, productId);
    }
    return productId == 0 ? i18n("unknown model") : i18n("unknown model (%1)", productId);
}

std::string profileOf(Settings *settings, const KnownKobo &kobo)
{
    DeviceIdentity identity;
    identity.ok = true;
    identity.serial = kobo.serial;
    identity.productId = kobo.productId;
    const ComicProfileChoice choice = chooseComicProfile(identity, settings->comicProfileOverride(kobo.serial));
    return choice.profile.empty() ? i18n("no comic profile") : formatted("%1 (%2)", choice.profile, choice.source);
}

int showConnected(Settings *settings, const std::string &kobo, const std::string &devicePath)
{
    const KoboTarget target = resolveConnectedTarget(settings, kobo, devicePath);
    if (!target.ok) {
        printError(target.errorString);
        return target.exitCode;
    }
    printLine(target.mountPoint);
    printLine(i18n("  Name:      %1", target.kobo.name));
    printLine(i18n("  Serial:    %1", target.kobo.serial));
    printLine(i18n("  Model:     %1", modelOf(target.kobo.productId)));
    printLine(i18n("  Comics:    %1", profileOf(settings, target.kobo)));
    printLine(i18n("  Selection: %1", selectionSummary(target.kobo.serial)));
    return Success;
}

// Runs one asynchronous mount or eject to its end.
std::pair<bool, std::string> wait(const std::function<void(KoboMounter::Done)> &call)
{
    std::pair<bool, std::string> outcome;
    runToEnd([&](const std::function<void(int)> &finished) {
        call([&outcome, finished](bool ok, const std::string &message) {
            outcome = {ok, message};
            finished(Success);
        });
    });
    return outcome;
}

int mount(Settings *settings, const std::string &kobo)
{
    UDisksVolumeBackend backend;
    KoboMounter mounter(settings, &backend);
    std::vector<UnmountedKobo> candidates = mounter.unmounted();
    if (!kobo.empty()) {
        std::erase_if(candidates, [&kobo](const UnmountedKobo &item) {
            return !item.kobo || (Text::compareIgnoringCase(item.kobo->name, kobo) != 0 && item.kobo->serial != kobo);
        });
    }
    if (candidates.empty()) {
        printError(i18n("no Kobo waiting to be mounted"));
        return DeviceError;
    }
    if (candidates.size() > 1) {
        StringList names;
        for (const UnmountedKobo &item : candidates) {
            names.push_back(item.displayName());
        }
        printError(i18n("several Kobos are not mounted (%1); pass --kobo <name>", Text::join(names, ", ")));
        return DeviceError;
    }
    const auto [ok, message] = wait([&](KoboMounter::Done done) {
        mounter.mount(candidates.front().udi, done);
    });
    if (!ok) {
        printError(message);
        return UsageError;
    }
    printLine(i18n("Mounted at %1.", message));
    return Success;
}
}

int ejectKobo(Settings *settings, const std::string &mountPoint)
{
    UDisksVolumeBackend backend;
    KoboMounter mounter(settings, &backend);
    const auto [ok, message] = wait([&](KoboMounter::Done done) {
        mounter.eject(mountPoint, done);
    });
    if (!ok) {
        printError(message);
        return UsageError;
    }
    printLine(message);
    return Success;
}

namespace
{
int eject(Settings *settings, const std::string &kobo, const std::string &devicePath, bool all)
{
    StringList mountPoints;
    if (all) {
        for (const ConnectedKobo &device : connectedKobos(settings)) {
            mountPoints.push_back(device.mountPoint);
        }
        if (mountPoints.empty()) {
            printError(i18n("no Kobo connected"));
            return DeviceError;
        }
    } else {
        const KoboTarget target = resolveConnectedTarget(settings, kobo, devicePath);
        if (!target.ok) {
            printError(target.errorString);
            return target.exitCode;
        }
        mountPoints.push_back(target.mountPoint);
    }
    int code = Success;
    for (const std::string &mountPoint : mountPoints) {
        code = std::max(code, ejectKobo(settings, mountPoint));
    }
    return code;
}

int list(Settings *settings)
{
    // Registers connected Kobos first, so that a Kobo plugged in for the first time appears.
    const std::vector<ConnectedKobo> connected = connectedKobos(settings);
    UDisksVolumeBackend backend;
    KoboMounter mounter(settings, &backend);
    mounter.rememberVolumes();
    const std::vector<UnmountedKobo> unmounted = mounter.unmounted();
    const std::vector<KnownKobo> known = settings->knownKobos();
    for (const UnmountedKobo &item : unmounted) {
        if (!item.kobo) {
            printLine(i18n("A Kobo is connected but not mounted: kobold device mount"));
        }
    }
    if (known.empty()) {
        printLine(i18n("No Kobo known yet. Plug one in."));
        return Success;
    }
    for (const KnownKobo &kobo : known) {
        std::string mountPoint = i18n("not connected");
        for (const ConnectedKobo &device : connected) {
            if (device.kobo.serial == kobo.serial) {
                mountPoint = device.mountPoint;
            }
        }
        for (const UnmountedKobo &item : unmounted) {
            if (item.kobo && item.kobo->serial == kobo.serial) {
                mountPoint = i18n("connected, not mounted (kobold device mount)");
            }
        }
        printLine(formatted("%1  %2", Text::padded(kobo.name, 16), kobo.serial));
        printLine(i18n("    model %1, comics %2", modelOf(kobo.productId), profileOf(settings, kobo)));
        printLine(i18n("    %1; selection: %2", mountPoint, selectionSummary(kobo.serial)));
    }
    return Success;
}

int rename(Settings *settings, const std::string &name, const std::string &kobo, const std::string &devicePath)
{
    const KoboTarget target = resolveSelectionTarget(settings, kobo, devicePath);
    if (!target.ok) {
        printError(target.errorString);
        return target.exitCode;
    }
    std::string errorString;
    if (!settings->renameKobo(target.kobo.serial, name, &errorString)) {
        printError(errorString);
        return UsageError;
    }
    if (!settings->sync()) {
        printError(i18n("cannot write the configuration file"));
        return UsageError;
    }
    printLine(i18n("Kobo %1 renamed from \"%2\" to \"%3\".", target.kobo.serial, target.kobo.name, Text::trimmed(name)));
    return Success;
}
}

int runDeviceCommand(Settings *settings, const StringList &arguments, const std::string &kobo, const std::string &devicePath, bool all)
{
    if (wordAt(arguments, 0) == "mount" && arguments.size() == 1) {
        return mount(settings, kobo);
    }
    if (wordAt(arguments, 0) == "eject" && arguments.size() == 1) {
        return eject(settings, kobo, devicePath, all);
    }
    const std::string action = wordAt(arguments, 0);
    if (action.empty()) {
        return showConnected(settings, kobo, devicePath);
    }
    if (action == "list" && arguments.size() == 1) {
        return list(settings);
    }
    if (action == "rename" && arguments.size() >= 2) {
        return rename(settings, Text::join(wordsFrom(arguments, 1), " "), kobo, devicePath);
    }
    printError(i18n("usage: kobold device [list | rename <name> | mount | eject [--all]] [--kobo <kobo>] [--device <path>]"));
    return UsageError;
}

} // namespace Kobold::Cli
