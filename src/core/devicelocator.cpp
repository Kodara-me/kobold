// SPDX-License-Identifier: MIT

#include "devicelocator.h"
#include "udisks.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>
#include <vector>
#include "base/logging.h"


#include <pwd.h>
#include <unistd.h>

namespace Kobold::DeviceLocator
{

bool isKoboRoot(const std::string &path)
{
    return !path.empty() && Files::isFile(Files::joined(path, ".kobo/KoboReader.sqlite"));
}

Result fromPath(const std::string &path)
{
    Result result;
    if (!isKoboRoot(path)) {
        result.errorString = i18n("%1 is not a Kobo: .kobo/KoboReader.sqlite not found", path);
        return result;
    }
    result.status = Result::Status::Found;
    result.mountPoint = Files::canonical(path);
    result.candidates = {result.mountPoint};
    return result;
}

Result fromCandidates(const StringList &mountPoints)
{
    Result result;
    for (const std::string &mountPoint : mountPoints) {
        if (!isKoboRoot(mountPoint)) {
            continue;
        }
        const std::string canonical = Files::canonical(mountPoint);
        if (!contains(result.candidates, canonical)) {
            result.candidates.push_back(canonical);
        }
    }

    if (result.candidates.empty()) {
        result.errorString = i18n("no Kobo found; plug it in and unlock it, or pass --device <path>");
    } else if (result.candidates.size() > 1) {
        result.status = Result::Status::Ambiguous;
        result.errorString = i18n("several Kobo devices found (%1); pass --device <path>", Text::join(result.candidates, ", "));
    } else {
        result.status = Result::Status::Found;
        result.mountPoint = result.candidates.front();
    }
    return result;
}

StringList mountedCandidates()
{
    StringList mountPoints;
    for (const UDisks::Volume &volume : UDisks::volumesLabelled(VolumeLabel)) {
        if (!volume.mountPoint.empty()) {
            Log::debug(Log::Category::Device, "volume %1 mounted at %2", volume.objectPath, volume.mountPoint);
            mountPoints.push_back(volume.mountPoint);
        }
    }
    return mountPoints;
}

StringList directoryCandidates(const std::string &mediaRoot)
{
    StringList mountPoints;
    for (const std::string &entry : Files::entries(mediaRoot, {.files = false, .folders = true, .hidden = false})) {
        mountPoints.push_back(Files::joined(mediaRoot, entry));
    }
    return mountPoints;
}

std::string defaultMediaRoot()
{
    if (Files::environmentIsSet("KOBOLD_MEDIA_ROOT")) {
        return Files::environment("KOBOLD_MEDIA_ROOT");
    }
    const passwd *user = getpwuid(getuid());
    return user ? "/run/media/" + std::string(user->pw_name) : std::string();
}

StringList connected()
{
    StringList candidates = Files::environmentIsSet("KOBOLD_MEDIA_ROOT") ? StringList() : mountedCandidates();
    const std::string mediaRoot = defaultMediaRoot();
    if (!mediaRoot.empty()) {
        const StringList folders = directoryCandidates(mediaRoot);
        candidates.insert(candidates.end(), folders.begin(), folders.end());
    }
    return fromCandidates(candidates).candidates;
}

Result locate()
{
    StringList candidates = Files::environmentIsSet("KOBOLD_MEDIA_ROOT") ? StringList() : mountedCandidates();
    const std::string mediaRoot = defaultMediaRoot();
    if (!mediaRoot.empty()) {
        const StringList folders = directoryCandidates(mediaRoot);
        candidates.insert(candidates.end(), folders.begin(), folders.end());
    }
    return fromCandidates(candidates);
}

} // namespace Kobold::DeviceLocator
