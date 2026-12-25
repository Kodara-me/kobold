// SPDX-License-Identifier: MIT

#pragma once

#include "komgatypes.h"
#include "base/eventloop.h"

#include <set>
#include <string>
#include <vector>

#include <functional>

namespace Kobold
{
class KomgaClient;
class Settings;

inline std::set<std::string> seriesIds(const std::vector<KomgaSeries> &series)
{
    std::set<std::string> ids;
    for (const KomgaSeries &item : series) {
        ids.insert(item.id);
    }
    return ids;
}

// The adult series to hide on the command line (SPEC-PARENTAL.md §4): empty when parental
// control is off or the PIN was given (unlocked). Reads every series once.
void loadHiddenSeries(const Lifetime &owner, Settings *settings, KomgaClient *client, bool unlocked, std::function<void(const std::vector<KomgaSeries> &adultSeries)> callback);

} // namespace Kobold
