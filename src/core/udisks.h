// SPDX-License-Identifier: MIT

#pragma once

#include <string>
#include <vector>

// The system's disk service, UDisks2, over D-Bus. Every call waits for its answer: use a
// background thread for what may take time. Tests never call it.
namespace Kobold::UDisks
{

struct Volume {
    // Its D-Bus object, "/org/freedesktop/UDisks2/block_devices/sdb".
    std::string objectPath;
    std::string label;
    // Of the file system: the same each time the device is plugged in.
    std::string uuid;
    // Empty when it is not mounted.
    std::string mountPoint;
};

// The volumes that hold a file system with this label; empty as well without UDisks.
std::vector<Volume> volumesLabelled(const std::string &label);

struct Outcome {
    bool ok = false;
    // Another program has files open on the volume.
    bool busy = false;
    std::string error;
};
Outcome mount(const std::string &objectPath);
Outcome unmount(const std::string &objectPath);
// The drive that holds the volume. "/" when UDisks knows none.
std::string driveOf(const std::string &objectPath);
Outcome powerOff(const std::string &drivePath);

} // namespace Kobold::UDisks
