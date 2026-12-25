// SPDX-License-Identifier: MIT

#include "kobotarget.h"
#include "base/i18n.h"
#include "base/text.h"

#include <algorithm>
#include <string>
#include <vector>
#include "exitcode.h"

#include "devicelocator.h"
#include "selectionstore.h"

namespace Kobold
{

namespace
{
KoboTarget failure(const std::string &message)
{
    KoboTarget target;
    target.exitCode = DeviceError;
    target.errorString = message;
    return target;
}

std::string knownNames(Settings *settings)
{
    StringList names;
    for (const KnownKobo &kobo : settings->knownKobos()) {
        names.push_back(formatted("\"%1\"", kobo.name));
    }
    return names.empty() ? i18n("none") : Text::join(names, ", ");
}

// Registers the Kobo mounted at mountPoint.
KoboTarget fromMountPoint(Settings *settings, const std::string &mountPoint)
{
    const DeviceIdentity identity = DeviceIdentity::read(mountPoint);
    if (!identity.ok) {
        return failure(i18n("cannot identify the Kobo at %1: %2", mountPoint, identity.errorString));
    }
    KoboTarget target;
    target.ok = true;
    target.kobo = settings->registerKobo(identity);
    target.mountPoint = mountPoint;
    settings->sync();
    return target;
}

// Mount point of a known Kobo when it is connected.
std::string mountPointOf(Settings *settings, const KnownKobo &kobo)
{
    for (const ConnectedKobo &connected : connectedKobos(settings)) {
        if (connected.kobo.serial == kobo.serial) {
            return connected.mountPoint;
        }
    }
    return {};
}
}

std::string KoboTarget::selectionPath() const
{
    return SelectionStore::koboFilePath(kobo.serial);
}

std::vector<ConnectedKobo> connectedKobos(Settings *settings)
{
    std::vector<ConnectedKobo> result;
    for (const std::string &mountPoint : DeviceLocator::connected()) {
        const DeviceIdentity identity = DeviceIdentity::read(mountPoint);
        if (identity.ok) {
            result.push_back({mountPoint, settings->registerKobo(identity)});
        }
    }
    settings->sync();
    std::sort(result.begin(), result.end(), [](const ConnectedKobo &a, const ConnectedKobo &b) {
        return Text::compareIgnoringCase(a.kobo.name, b.kobo.name) < 0;
    });
    return result;
}

KoboTarget resolveSelectionTarget(Settings *settings, const std::string &kobo, const std::string &devicePath)
{
    if (!kobo.empty()) {
        const auto known = settings->findKobo(kobo);
        if (!known) {
            return failure(i18n("unknown Kobo \"%1\"; known Kobos: %2", kobo, knownNames(settings)));
        }
        KoboTarget target;
        target.ok = true;
        target.kobo = *known;
        target.mountPoint = mountPointOf(settings, *known);
        return target;
    }
    if (!devicePath.empty()) {
        return resolveConnectedTarget(settings, std::string(), devicePath);
    }

    const std::vector<ConnectedKobo> connected = connectedKobos(settings);
    if (connected.size() == 1) {
        KoboTarget target;
        target.ok = true;
        target.kobo = connected.front().kobo;
        target.mountPoint = connected.front().mountPoint;
        return target;
    }
    const std::vector<KnownKobo> known = settings->knownKobos();
    if (connected.empty() && known.size() == 1) {
        KoboTarget target;
        target.ok = true;
        target.kobo = known.front();
        return target;
    }
    if (known.empty()) {
        return failure(i18n("no Kobo known yet; plug one in, or pass --device <path>"));
    }
    return failure(i18n("several Kobo devices; pass --kobo <name> (known Kobos: %1)", knownNames(settings)));
}

KoboTarget resolveConnectedTarget(Settings *settings, const std::string &kobo, const std::string &devicePath)
{
    if (!kobo.empty()) {
        const auto known = settings->findKobo(kobo);
        if (!known) {
            return failure(i18n("unknown Kobo \"%1\"; known Kobos: %2", kobo, knownNames(settings)));
        }
        const std::string mountPoint = mountPointOf(settings, *known);
        if (mountPoint.empty()) {
            return failure(i18n("the Kobo \"%1\" is not connected", known->name));
        }
        return fromMountPoint(settings, mountPoint);
    }

    const DeviceLocator::Result device = devicePath.empty() ? DeviceLocator::locate() : DeviceLocator::fromPath(devicePath);
    if (!device.found()) {
        if (device.status == DeviceLocator::Result::Status::Ambiguous) {
            return failure(i18n("several Kobo devices connected; pass --kobo <name> or --all (known Kobos: %1)", knownNames(settings)));
        }
        return failure(device.errorString);
    }
    return fromMountPoint(settings, device.mountPoint);
}

} // namespace Kobold
