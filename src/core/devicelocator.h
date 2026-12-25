// SPDX-License-Identifier: MIT

#pragma once

#include "base/text.h"

#include <string>

namespace Kobold
{

// Finds the mount point of the Kobo (SPEC.md §6).
namespace DeviceLocator
{

inline const std::string VolumeLabel = "KOBOeReader";

struct Result {
    enum class Status {
        Found,
        // No valid device.
        NotFound,
        // Several valid devices; candidates lists them.
        Ambiguous,
    };

    Status status = Status::NotFound;
    // Canonical mount point when found.
    std::string mountPoint;
    StringList candidates;
    std::string errorString;

    bool found() const
    {
        return status == Status::Found;
    }
};

// True when path contains .kobo/KoboReader.sqlite.
bool isKoboRoot(const std::string &path);

// Uses an explicit path (--device).
Result fromPath(const std::string &path);

// Keeps valid candidates, removes duplicates (by canonical path) and requires exactly one.
Result fromCandidates(const StringList &mountPoints);

// Mounted volumes labelled KOBOeReader, as reported by Solid.
StringList mountedCandidates();

// Every directory directly under mediaRoot (normally /run/media/$USER).
StringList directoryCandidates(const std::string &mediaRoot);

// /run/media/<user name>, or $KOBOLD_MEDIA_ROOT when set (tests).
std::string defaultMediaRoot();

// Solid candidates plus the default media root scan. When $KOBOLD_MEDIA_ROOT is set, only
// that directory is scanned, so that tests never see real devices.
Result locate();

// Mount points of every connected Kobo (same sources as locate()), without duplicates.
StringList connected();

} // namespace DeviceLocator

} // namespace Kobold
