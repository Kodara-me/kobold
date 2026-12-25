// SPDX-License-Identifier: MIT

#pragma once

#include "base/eventloop.h"
#include "base/text.h"

#include <string>

namespace Kobold
{

// Base of the operations shared by the CLI and the application (sync, progress,
// diagnostics): they report text as they go and finish exactly once with an exit code
// (SPEC.md §12). The CLI prints the output; the application shows it.
class Runner
{
public:
    enum class OutputKind {
        Line,
        Warning,
        Error,
    };

    // Signals.
    Signal<Kobold::Runner::OutputKind, const std::string &> output;
    Signal<int> finished;
    // What is being done now, when the operation can say it: a step ("Downloading") and its book.
    Signal<const std::string &, const std::string &> activity;

protected:
    void emitLine(const std::string &text)
    {
        output(OutputKind::Line, text);
    }

    void emitWarning(const std::string &text)
    {
        output(OutputKind::Warning, text);
    }

    void emitError(const std::string &text)
    {
        output(OutputKind::Error, text);
    }
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
