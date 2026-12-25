// SPDX-License-Identifier: MIT

#include "parentalfilter.h"
#include "base/eventloop.h"

#include <string>
#include <vector>

#include "komgaclient.h"
#include "settings.h"

namespace Kobold
{

void loadHiddenSeries(const Lifetime &owner, Settings *settings, KomgaClient *client, bool unlocked, std::function<void(const std::vector<KomgaSeries> &adultSeries)> callback)
{
    const ParentalRules rules = settings->parentalRules();
    if (!rules.enabled || unlocked) {
        owner.later([callback = std::move(callback)]() {
            callback({});
        });
        return;
    }
    client->fetchSeries(std::string(), owner.guard([rules, callback = std::move(callback)](const KomgaResult<std::vector<KomgaSeries>> &result) {
        std::vector<KomgaSeries> adult;
        for (const KomgaSeries &series : result.value) {
            if (rules.isAdult(series)) {
                adult.push_back(series);
            }
        }
        callback(adult);
    }));
}

} // namespace Kobold
