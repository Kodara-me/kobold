// SPDX-License-Identifier: MIT

#pragma once

#include <KLocalizedString>

#include <QString>

namespace Kobold::InstallHint
{

// How to install a missing tool, for the diagnostics: a package command on Linux (Arch Linux,
// the distribution the project targets) and the Windows package manager or a download there.

inline QString kepubify()
{
#ifdef Q_OS_WIN
    return i18n("Download kepubify-windows-64bit.exe from github.com/pgaskin/kepubify/releases and save it as %1", QStringLiteral("%LOCALAPPDATA%\\Kobold\\bin\\kepubify.exe"));
#else
    return QStringLiteral("paru -S kepubify");
#endif
}

inline QString kepubifyUpdate()
{
#ifdef Q_OS_WIN
    return kepubify();
#else
    return QStringLiteral("paru -Syu kepubify");
#endif
}

inline QString sqlite()
{
#ifdef Q_OS_WIN
    return i18n("Reinstall Kobold: the Qt SQLite plugin is missing");
#else
    return QStringLiteral("sudo pacman -S qt6-base");
#endif
}

inline QString sevenZip()
{
#ifdef Q_OS_WIN
    return i18n("Run install-kobold.ps1 again, or: winget install 7zip.7zip");
#else
    return QStringLiteral("sudo pacman -S 7zip");
#endif
}

inline QString kcc()
{
#ifdef Q_OS_WIN
    return i18n("Run install-kobold.ps1 again: it installs kcc-c2e, or download tool_cli_c2e_*_AMD64.exe from github.com/ciromattia/kcc/releases and save it as %1", QStringLiteral("%LOCALAPPDATA%\\Kobold\\bin\\kcc-c2e.exe"));
#else
    return QStringLiteral("paru -S kcc");
#endif
}

inline QString kccWithDependencies()
{
#ifdef Q_OS_WIN
    return kcc();
#else
    return QStringLiteral("paru -S kcc python-cffi 7zip");
#endif
}

} // namespace Kobold::InstallHint
