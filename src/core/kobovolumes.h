// SPDX-License-Identifier: MIT

#pragma once

#include "base/eventloop.h"
#include "udisks.h"

#include <string>
#include <vector>
#include <functional>

namespace Kobold
{

// A storage volume labelled KOBOeReader, mounted or not (SPEC-MOUNT.md §2).
struct KoboVolume {
    // D-Bus object of the volume in UDisks.
    std::string udi;
    // File system UUID: recognizes a known Kobo before it is mounted.
    std::string uuid;
    bool mounted = false;
    std::string mountPoint;
};

// Lists, mounts, unmounts and powers off Kobo volumes. Replaced in tests.
class VolumeBackend
{
public:
    using Done = std::function<void(bool ok, const std::string &errorString)>;

    virtual ~VolumeBackend() = default;
    virtual std::vector<KoboVolume> volumes() const = 0;
    virtual void mount(const std::string &udi, Done done) = 0;
    virtual void unmount(const std::string &udi, Done done) = 0;
    // Powers off the drive holding the volume, so that the Kobo leaves USB mode.
    virtual void powerOff(const std::string &udi, Done done) = 0;
};

// UDisks over D-Bus (SPEC-MOUNT.md §3, §4). Lists nothing when $KOBOLD_MEDIA_ROOT is set, so
// that tests never see real devices.
class UDisksVolumeBackend : public VolumeBackend
{
public:
    std::vector<KoboVolume> volumes() const override;
    void mount(const std::string &udi, Done done) override;
    void unmount(const std::string &udi, Done done) override;
    void powerOff(const std::string &udi, Done done) override;

private:
    void run(std::function<UDisks::Outcome()> work, Done done);

    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
