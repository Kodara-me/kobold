// SPDX-License-Identifier: MIT

#pragma once

#include "i18n.h"

#include <functional>
#include <string>

// Diagnostic messages on standard error (SPEC.md §13). Information and warnings are always
// written; details only for the categories KOBOLD_DEBUG names ("komga,sync", or "all").
namespace Kobold::Log
{

enum class Category {
    Komga,
    Sync,
    Convert,
    Device,
    Progress,
};

enum class Level {
    Debug,
    Info,
    Warning,
};

void write(Category category, Level level, const std::string &message);

template<typename... Arguments>
void debug(Category category, std::string_view text, const Arguments &...arguments)
{
    write(category, Level::Debug, format(text, arguments...));
}

template<typename... Arguments>
void info(Category category, std::string_view text, const Arguments &...arguments)
{
    write(category, Level::Info, format(text, arguments...));
}

template<typename... Arguments>
void warning(Category category, std::string_view text, const Arguments &...arguments)
{
    write(category, Level::Warning, format(text, arguments...));
}

// Receives every message, details included, instead of standard error; for tests.
void setHandler(std::function<void(const std::string &)> handler);

} // namespace Kobold::Log
