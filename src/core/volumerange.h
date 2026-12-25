// SPDX-License-Identifier: MIT

#pragma once

#include "base/containers.h"
#include "base/text.h"

#include <string>
#include <vector>
#include <optional>

namespace Kobold
{

// Volume range of a followed series, e.g. "1-3,7,10-" (SPEC-SELECTION.md §4).
class VolumeRange
{
public:
    // Returns std::nullopt for an invalid range, including an empty one.
    static std::optional<VolumeRange> parse(const std::string &text);

    // True when number falls in at least one item.
    bool contains(double number) const;

    // Normalized text: items sorted, no spaces.
    std::string toString() const;

private:
    struct Item {
        double from = 0;
        // Absent for "N-" (to the end).
        std::optional<double> to;
    };

    std::vector<Item> m_items;
};

} // namespace Kobold
