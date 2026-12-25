// SPDX-License-Identifier: MIT

#pragma once

#include "eventloop.h"
#include "text.h"

#include <chrono>
#include <functional>
#include <string>

namespace Kobold::ProcessRunner
{

struct Result {
    // False when the program could not be started; error says why.
    bool started = false;
    std::string error;
    bool timedOut = false;
    // It ended by itself, not by a signal.
    bool exited = false;
    int exitCode = -1;
    std::string output;
    std::string errorOutput;

    bool succeeded() const
    {
        return started && !timedOut && exited && exitCode == 0;
    }
};

// Starts program (no shell) and calls done once, after it finishes, fails to start or exceeds the
// timeout. The program runs in its own process group, so a timeout also kills the processes it
// started (KCC uses worker processes). Destroying owner kills the program, without calling done.
void run(const Lifetime &owner,
         const std::string &program,
         const StringList &arguments,
         std::chrono::milliseconds timeout,
         std::function<void(const Result &)> done);

// The same, waiting for the end: for code that already runs in the background.
Result runAndWait(const std::string &program, const StringList &arguments, std::chrono::milliseconds timeout);

// Trimmed output, cut to its last maxBytes bytes (where errors are usually printed).
std::string tail(const std::string &output, std::size_t maxBytes);

} // namespace Kobold::ProcessRunner
