// SPDX-License-Identifier: MIT

#pragma once

#include <QtGlobal>

class QFileDevice;
class QString;

namespace Kobold::Platform
{

// Flushes the file's data to the device (fsync, FlushFileBuffers). The file must be open.
bool syncFile(QFileDevice &file);

// Makes a rename or a creation inside the folder durable. Best effort: a no-op where the
// platform has no equivalent.
void syncFolder(const QString &folderPath);

// Kills a process and the processes it started.
void killProcessTree(qint64 pid);

// True when standard input is an interactive terminal.
bool stdinIsTerminal();

// The path of an external program (kepubify, kcc-c2e, 7z): in PATH, then where the Windows
// installer puts its tools, next to the application and in %LOCALAPPDATA%/Kobold/bin, and in 7-Zip's
// own folder. Empty when it is not found.
QString findTool(const QString &name);

}
