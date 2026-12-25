// SPDX-License-Identifier: MIT

#include "kobovolumes.h"
#include "base/files.h"
#include "base/i18n.h"
#include "devicelocator.h"
#include "udisks.h"

#include <algorithm>
#include <optional>

namespace Kobold
{

namespace
{
std::optional<UDisks::Volume> find(const std::string &udi)
{
    const std::vector<UDisks::Volume> volumes = UDisks::volumesLabelled(DeviceLocator::VolumeLabel);
    const auto found = std::find_if(volumes.begin(), volumes.end(), [&udi](const UDisks::Volume &volume) {
        return volume.objectPath == udi;
    });
    return found == volumes.end() ? std::nullopt : std::optional(*found);
}

UDisks::Outcome powerOffDriveOf(const std::string &udi)
{
    const std::string drive = UDisks::driveOf(udi);
    if (drive.empty() || drive == "/") {
        return {false, false, i18n("the Kobo cannot be powered off; unplug it")};
    }
    UDisks::Outcome outcome = UDisks::powerOff(drive);
    if (!outcome.ok) {
        outcome.error = i18n("the Kobo is unmounted but could not be powered off (%1); unplug it", outcome.error);
    }
    return outcome;
}
}

void UDisksVolumeBackend::run(std::function<UDisks::Outcome()> work, Done done)
{
    runInBackground(m_lifetime, std::move(work), [done = std::move(done)](const UDisks::Outcome &outcome) {
        done(outcome.ok, outcome.error);
    });
}

std::vector<KoboVolume> UDisksVolumeBackend::volumes() const
{
    std::vector<KoboVolume> result;
    if (Files::environmentIsSet("KOBOLD_MEDIA_ROOT")) {
        return result;
    }
    for (const UDisks::Volume &volume : UDisks::volumesLabelled(DeviceLocator::VolumeLabel)) {
        result.push_back(KoboVolume{volume.objectPath, volume.uuid, !volume.mountPoint.empty(), volume.mountPoint});
    }
    return result;
}

void UDisksVolumeBackend::mount(const std::string &udi, Done done)
{
    run([udi]() -> UDisks::Outcome {
        const auto volume = find(udi);
        if (!volume) {
            return {false, false, i18n("this Kobo cannot be mounted")};
        }
        return volume->mountPoint.empty() ? UDisks::mount(udi) : UDisks::Outcome{true, false, {}};
    }, std::move(done));
}

void UDisksVolumeBackend::unmount(const std::string &udi, Done done)
{
    run([udi]() -> UDisks::Outcome {
        const auto volume = find(udi);
        if (!volume) {
            return {false, false, i18n("this Kobo cannot be unmounted")};
        }
        UDisks::Outcome outcome = volume->mountPoint.empty() ? UDisks::Outcome{true, false, {}} : UDisks::unmount(udi);
        if (outcome.busy) {
            outcome.error = i18n("the Kobo is busy: close the file manager or terminal using it, then try again");
        }
        return outcome;
    }, std::move(done));
}

void UDisksVolumeBackend::powerOff(const std::string &udi, Done done)
{
    run([udi]() {
        return powerOffDriveOf(udi);
    }, std::move(done));
}

} // namespace Kobold
