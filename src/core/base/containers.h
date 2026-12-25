// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <type_traits>

namespace Kobold
{

// Whether a list, a set or a map has a value, or a text a part.
template<typename Container, typename Value>
bool contains(const Container &container, const Value &value)
{
    if constexpr (std::is_convertible_v<const Container &, std::string_view>) {
        return std::string_view(container).find(value) != std::string_view::npos;
    } else if constexpr (requires { container.contains(value); }) {
        return container.contains(value);
    } else {
        return std::find(container.begin(), container.end(), value) != container.end();
    }
}

// The value of a key in a map, or otherwise when it has none.
template<typename Map>
typename Map::mapped_type valueOf(const Map &map, const typename Map::key_type &key, typename Map::mapped_type otherwise = {})
{
    const auto found = map.find(key);
    return found == map.end() ? otherwise : found->second;
}

} // namespace Kobold
