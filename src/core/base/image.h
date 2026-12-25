// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Kobold
{

// A picture, three bytes (red, green, blue) per pixel.
struct Image {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;

    // The largest picture decoded, in pixels: a small file can announce a huge one.
    static constexpr std::int64_t MaxPixels = 100'000'000;

    bool isEmpty() const
    {
        return width <= 0 || height <= 0;
    }

    // JPEG, PNG or WebP, by its content; transparent parts become white. Empty when it is
    // something else or damaged.
    static Image decode(const std::string &data);
    static Image read(const std::string &path);

    // Smaller, keeping its proportions; the same when it is not higher than maxHeight.
    Image scaledToHeight(int maxHeight) const;
    // Empty when it fails. quality goes from 1 to 100.
    std::string toJpeg(int quality) const;
};

} // namespace Kobold
