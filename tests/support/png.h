// SPDX-License-Identifier: MIT

#pragma once

#include "base/image.h"
#include "check.h"

#include <png.h>

#include <array>
#include <cstdlib>
#include <string>
#include <vector>

namespace Kobold::Testing
{

using Color = std::array<int, 3>;
inline constexpr Color Red{255, 0, 0};
inline constexpr Color Green{0, 255, 0};
inline constexpr Color Blue{0, 0, 255};
inline constexpr Color Yellow{255, 255, 0};

// A PNG picture of one color.
inline std::string png(const Color &color, int width = 20, int height = 30)
{
    std::vector<png_byte> pixels;
    for (int i = 0; i < width * height; ++i) {
        for (const int part : color) {
            pixels.push_back(png_byte(part));
        }
    }
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = png_uint_32(width);
    image.height = png_uint_32(height);
    image.format = PNG_FORMAT_RGB;
    png_alloc_size_t size = 0;
    CHECK(png_image_write_to_memory(&image, nullptr, &size, 0, pixels.data(), 0, nullptr));
    std::string data(size, '\0');
    CHECK(png_image_write_to_memory(&image, data.data(), &size, 0, pixels.data(), 0, nullptr));
    data.resize(size);
    return data;
}

// Whether the middle of the picture has this color, within what JPEG changes.
inline bool shows(const Image &image, const Color &color)
{
    if (image.isEmpty()) {
        return false;
    }
    const std::size_t middle = std::size_t(image.height / 2) * std::size_t(image.width) + std::size_t(image.width / 2);
    for (std::size_t i = 0; i < color.size(); ++i) {
        if (std::abs(image.pixels[middle * 3 + i] - color[i]) > 12) {
            return false;
        }
    }
    return true;
}

} // namespace Kobold::Testing
