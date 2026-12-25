// SPDX-License-Identifier: MIT

#pragma once

#include "syncexecutor.h"
#include "base/text.h"

#include <map>
#include <string>
#include <vector>

namespace Kobold::Cli
{

// Asks the removal questions in a terminal (SPEC-UNSYNC.md §5): book id → remove. Sets
// cancelled when the user cancels; the answers are then empty.
std::map<std::string, bool> askRemovals(const std::vector<RemovalQuestion> &questions, const HiddenContent &hidden, bool *cancelled);

} // namespace Kobold::Cli
