// SPDX-License-Identifier: MIT

#pragma once

#include "kobovolumes.h"
#include "base/eventloop.h"

#include <string>
#include <vector>
#include "settings.h"

#include <optional>

namespace Kobold
{

// A Kobo plugged in but not mounted (SPEC-MOUNT.md §2).
struct UnmountedKobo {
    std::string udi;
    // The known Kobo with this volume UUID, when it was seen mounted before.
    std::optional<KnownKobo> kobo;

    std::string displayName() const;
};

// Mounts and ejects Kobos (SPEC-MOUNT.md §3, §4).
class KoboMounter
{
public:
    using Done = std::function<void(bool ok, const std::string &message)>;

    KoboMounter(Settings *settings, VolumeBackend *backend);

    std::vector<UnmountedKobo> unmounted() const;
    // Records the volume UUID of every mounted Kobo, to recognize it later.
    void rememberVolumes();

    // Mounts the volume; on success the Kobo is registered and message is its mount point.
    void mount(const std::string &udi, Done done);
    // Unmounts the Kobo mounted there, then powers its drive off. ok is true once unmounted;
    // message then says whether it can simply be unplugged.
    void eject(const std::string &mountPoint, Done done);

private:
    Settings *m_settings;
    VolumeBackend *m_backend;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
