// SPDX-License-Identifier: MIT

#include "installhint.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/text.h"

namespace Kobold::InstallHint
{

namespace
{
constexpr const char *KepubifyReleases = "https://github.com/pgaskin/kepubify/releases";
constexpr const char *KccReleases = "https://github.com/ciromattia/kcc/releases";

std::string command(const std::string &text)
{
    return i18n("install it with: %1", text);
}
}

System systemFrom(const std::string &osRelease)
{
    for (const std::string &line : Text::split(osRelease, '\n')) {
        if (!line.starts_with("ID=") && !line.starts_with("ID_LIKE=")) {
            continue;
        }
        const std::string names = Text::replaced(line.substr(line.find('=') + 1), "\"", "");
        for (const std::string &name : Text::splitNonEmpty(names, ' ')) {
            if (name == "arch") {
                return System::Arch;
            }
            if (name == "fedora") {
                return System::Fedora;
            }
        }
    }
    return System::Other;
}

System currentSystem()
{
    static const System system = systemFrom(Files::read("/etc/os-release").value_or(std::string()));
    return system;
}

std::string kepubify(System system)
{
    return system == System::Arch ? command("paru -S kepubify")
                                  : i18n("download it from %1 and put it in your PATH as \"kepubify\"", KepubifyReleases);
}

std::string kepubifyUpdate(System system)
{
    return system == System::Arch ? command("paru -Syu kepubify") : kepubify(system);
}

std::string sevenZip(System system)
{
    switch (system) {
    case System::Arch:
        return command("sudo pacman -S 7zip");
    case System::Fedora:
        return command("sudo dnf install 7zip");
    case System::Other:
        break;
    }
    return i18n("install the package 7zip of your distribution");
}

std::string kcc(System system)
{
    return system == System::Arch ? command("paru -S kcc") : i18n("install Kindle Comic Converter, with its command kcc-c2e, from %1", KccReleases);
}

} // namespace Kobold::InstallHint
