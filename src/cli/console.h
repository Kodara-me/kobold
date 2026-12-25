// SPDX-License-Identifier: MIT

#pragma once

#include "base/text.h"

#include <string>

namespace Kobold::Cli
{

// Prints a line to standard output.
void printLine(const std::string &text);

// Prints "kobold: error: <text>" to standard error.
void printError(const std::string &text);

// Prints "kobold: warning: <text>" to standard error.
void printWarning(const std::string &text);

// Reads one line from standard input. When standard input is a terminal, shows the prompt
// on standard error and disables echo while reading. Surrounding whitespace is removed.
std::string readSecret(const std::string &prompt);

// True when standard input is a terminal, so the user can be asked something.
bool isInteractive();

// Reads one line from the terminal with echo, after showing the prompt on standard error.
std::string readLine(const std::string &prompt);

} // namespace Kobold::Cli
