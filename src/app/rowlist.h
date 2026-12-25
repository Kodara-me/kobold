// SPDX-License-Identifier: MIT

#pragma once

#include "base/eventloop.h"
#include "base/json.h"

#include <utility>
#include <vector>

namespace Kobold
{

// A row the interface shows: an object of texts, numbers and booleans.
using Rows = std::vector<Json>;

// Rows that tell when they changed.
class RowList
{
public:
    const Rows &items() const
    {
        return m_items;
    }
    int size() const
    {
        return int(m_items.size());
    }
    void setItems(Rows items)
    {
        m_items = std::move(items);
        changed();
    }
    void append(Json item)
    {
        m_items.push_back(std::move(item));
        changed();
    }
    void clear()
    {
        setItems({});
    }

    // Signals.
    Signal<> changed;

private:
    Rows m_items;
};

} // namespace Kobold
