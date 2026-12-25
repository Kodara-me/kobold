// SPDX-License-Identifier: MIT

#include "kobomounter.h"
#include "base/files.h"
#include "base/i18n.h"

#include <string>
#include <vector>

#include "deviceidentity.h"

namespace Kobold
{

namespace
{
std::string canonical(const std::string &path)
{
    const std::string resolved = Files::canonical(path);
    return resolved.empty() ? Files::cleaned(path) : resolved;
}
}

std::string UnmountedKobo::displayName() const
{
    return kobo ? kobo->name : i18n("Kobo (not mounted)");
}

KoboMounter::KoboMounter(Settings *settings, VolumeBackend *backend)
    : m_settings(settings)
    , m_backend(backend)
{
}

std::vector<UnmountedKobo> KoboMounter::unmounted() const
{
    std::vector<UnmountedKobo> result;
    for (const KoboVolume &volume : m_backend->volumes()) {
        if (!volume.mounted) {
            result.push_back(UnmountedKobo{volume.udi, m_settings->findKoboByVolumeUuid(volume.uuid)});
        }
    }
    return result;
}

void KoboMounter::rememberVolumes()
{
    bool changed = false;
    for (const KoboVolume &volume : m_backend->volumes()) {
        if (!volume.mounted || volume.uuid.empty()) {
            continue;
        }
        const DeviceIdentity identity = DeviceIdentity::read(volume.mountPoint);
        if (identity.ok && m_settings->koboVolumeUuid(identity.serial) != volume.uuid) {
            m_settings->registerKobo(identity);
            m_settings->setKoboVolumeUuid(identity.serial, volume.uuid);
            changed = true;
        }
    }
    if (changed) {
        m_settings->sync();
    }
}

void KoboMounter::mount(const std::string &udi, Done done)
{
    m_backend->mount(udi, [this, udi, done](bool ok, const std::string &errorString) {
        if (!ok) {
            done(false, errorString.empty() ? i18n("the Kobo could not be mounted") : errorString);
            return;
        }
        for (const KoboVolume &volume : m_backend->volumes()) {
            if (volume.udi == udi && volume.mounted) {
                const DeviceIdentity identity = DeviceIdentity::read(volume.mountPoint);
                if (identity.ok) {
                    m_settings->registerKobo(identity);
                    m_settings->setKoboVolumeUuid(identity.serial, volume.uuid);
                    m_settings->sync();
                }
                done(true, volume.mountPoint);
                return;
            }
        }
        done(true, std::string());
    });
}

void KoboMounter::eject(const std::string &mountPoint, Done done)
{
    std::optional<KoboVolume> target;
    for (const KoboVolume &volume : m_backend->volumes()) {
        if (volume.mounted && canonical(volume.mountPoint) == canonical(mountPoint)) {
            target = volume;
        }
    }
    if (!target) {
        done(false, i18n("no mounted Kobo at %1", mountPoint));
        return;
    }
    rememberVolumes();
    const std::string udi = target->udi;
    m_backend->unmount(udi, [this, udi, done](bool ok, const std::string &errorString) {
        if (!ok) {
            done(false, errorString);
            return;
        }
        m_backend->powerOff(udi, [done](bool poweredOff, const std::string &powerError) {
            done(true, poweredOff ? i18n("The Kobo was ejected; it indexes its books now and can be unplugged.") : powerError);
        });
    });
}

} // namespace Kobold
