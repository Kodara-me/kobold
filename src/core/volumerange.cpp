// SPDX-License-Identifier: MIT

#include "volumerange.h"
#include "base/containers.h"
#include "base/text.h"

#include <regex>
#include <string>

#include <algorithm>

namespace Kobold
{

namespace
{
std::string formatNumber(double number)
{
    return Text::fromDouble(number, 12);
}
}

std::optional<VolumeRange> VolumeRange::parse(const std::string &text)
{
    static const std::regex itemPattern("([0-9]+(?:\\.[0-9]+)?)(?:(-)([0-9]+(?:\\.[0-9]+)?)?)?");

    const std::string compact = Text::replaced(Text::simplified(text), " ", "");
    if (compact.empty()) {
        return std::nullopt;
    }

    VolumeRange range;
    const StringList parts = Text::split(compact, ',');
    for (const std::string &part : parts) {
        std::smatch match;
        if (!std::regex_match(part, match, itemPattern)) {
            return std::nullopt;
        }
        Item item;
        item.from = Text::toDouble(match[1].str()).value_or(0);
        if (match[2].length() == 0) {
            item.to = item.from;
        } else if (match[3].length() > 0) {
            item.to = Text::toDouble(match[3].str()).value_or(0);
            if (*item.to < item.from) {
                return std::nullopt;
            }
        }
        range.m_items.push_back(item);
    }

    std::sort(range.m_items.begin(), range.m_items.end(), [](const Item &a, const Item &b) {
        if (a.from != b.from) {
            return a.from < b.from;
        }
        // An open end sorts after any bounded end.
        return a.to.has_value() && (!b.to.has_value() || *a.to < *b.to);
    });
    return range;
}

bool VolumeRange::contains(double number) const
{
    return std::any_of(m_items.cbegin(), m_items.cend(), [number](const Item &item) {
        return number >= item.from && (!item.to || number <= *item.to);
    });
}

std::string VolumeRange::toString() const
{
    StringList parts;
    for (const Item &item : m_items) {
        if (!item.to) {
            parts.push_back(formatNumber(item.from) + '-');
        } else if (*item.to == item.from) {
            parts.push_back(formatNumber(item.from));
        } else {
            parts.push_back(formatNumber(item.from) + '-' + formatNumber(*item.to));
        }
    }
    return Text::join(parts, ",");
}

} // namespace Kobold
