// SPDX-License-Identifier: MIT

#include "image.h"
#include "files.h"

#include <png.h>
#include <webp/decode.h>

// jpeglib.h needs the standard types to be declared first.
#include <cstddef>
#include <cstdio>

#include <jpeglib.h>

#include <algorithm>
#include <csetjmp>
#include <cstdlib>
#include <limits>
#include <memory>
#include <string_view>

namespace Kobold
{

namespace
{
bool isReasonable(std::int64_t width, std::int64_t height)
{
    return width > 0 && height > 0 && width <= 65535 && height <= 65535 && width * height <= Image::MaxPixels;
}

std::uint8_t overWhite(int color, int alpha)
{
    return std::uint8_t((color * alpha + 255 * (255 - alpha) + 127) / 255);
}

Image fromRgba(const std::uint8_t *rgba, int width, int height)
{
    Image image{width, height, {}};
    const std::size_t count = std::size_t(width) * std::size_t(height);
    image.pixels.resize(count * 3);
    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t channel = 0; channel < 3; ++channel) {
            image.pixels[i * 3 + channel] = overWhite(rgba[i * 4 + channel], rgba[i * 4 + 3]);
        }
    }
    return image;
}

struct JpegError {
    jpeg_error_mgr manager;
    std::jmp_buf leave;
};

void leaveOnError(j_common_ptr info)
{
    std::longjmp(reinterpret_cast<JpegError *>(info->err)->leave, 1);
}

void ignoreMessage(j_common_ptr)
{
}

// Nothing with a destructor lives in the functions libjpeg may leave by longjmp.
bool decodeJpegInto(const std::string &data, Image *image, std::vector<std::uint8_t> *row)
{
    jpeg_decompress_struct info{};
    JpegError error{};
    info.err = jpeg_std_error(&error.manager);
    error.manager.error_exit = leaveOnError;
    error.manager.output_message = ignoreMessage;
    if (setjmp(error.leave)) {
        jpeg_destroy_decompress(&info);
        return false;
    }
    jpeg_create_decompress(&info);
    jpeg_mem_src(&info, reinterpret_cast<const unsigned char *>(data.data()), data.size());
    jpeg_read_header(&info, TRUE);
    if (!isReasonable(info.image_width, info.image_height)) {
        jpeg_destroy_decompress(&info);
        return false;
    }
    const bool isCmyk = info.jpeg_color_space == JCS_CMYK || info.jpeg_color_space == JCS_YCCK;
    info.out_color_space = isCmyk ? JCS_CMYK : JCS_RGB;
    jpeg_start_decompress(&info);
    image->width = int(info.output_width);
    image->height = int(info.output_height);
    image->pixels.resize(std::size_t(info.output_width) * info.output_height * 3);
    row->resize(std::size_t(info.output_width) * std::size_t(info.output_components));
    while (info.output_scanline < info.output_height) {
        std::uint8_t *target = image->pixels.data() + std::size_t(info.output_scanline) * info.output_width * 3;
        JSAMPROW lines[] = {isCmyk ? row->data() : target};
        jpeg_read_scanlines(&info, lines, 1);
        for (std::size_t x = 0; isCmyk && x < info.output_width; ++x) {
            // Adobe writes these inks inverted.
            const int black = (*row)[x * 4 + 3];
            for (std::size_t channel = 0; channel < 3; ++channel) {
                target[x * 3 + channel] = std::uint8_t((*row)[x * 4 + channel] * black / 255);
            }
        }
    }
    jpeg_finish_decompress(&info);
    jpeg_destroy_decompress(&info);
    return true;
}

Image decodeJpeg(const std::string &data)
{
    Image image;
    std::vector<std::uint8_t> row;
    return decodeJpegInto(data, &image, &row) ? image : Image();
}

Image decodePng(const std::string &data)
{
    png_image png{};
    png.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&png, data.data(), data.size()) || !isReasonable(png.width, png.height)) {
        png_image_free(&png);
        return {};
    }
    png.format = PNG_FORMAT_RGB;
    Image image{int(png.width), int(png.height), {}};
    image.pixels.resize(PNG_IMAGE_SIZE(png));
    const png_color white{255, 255, 255};
    if (!png_image_finish_read(&png, &white, image.pixels.data(), 0, nullptr)) {
        png_image_free(&png);
        return {};
    }
    return image;
}

Image decodeWebp(const std::string &data)
{
    const auto *bytes = reinterpret_cast<const std::uint8_t *>(data.data());
    int width = 0;
    int height = 0;
    if (!WebPGetInfo(bytes, data.size(), &width, &height) || !isReasonable(width, height)) {
        return {};
    }
    const std::unique_ptr<std::uint8_t, decltype(&WebPFree)> rgba(WebPDecodeRGBA(bytes, data.size(), &width, &height), &WebPFree);
    return rgba ? fromRgba(rgba.get(), width, height) : Image();
}

bool encodeJpegInto(const Image &image, int quality, unsigned char **buffer, unsigned long *size)
{
    jpeg_compress_struct info{};
    JpegError error{};
    info.err = jpeg_std_error(&error.manager);
    error.manager.error_exit = leaveOnError;
    error.manager.output_message = ignoreMessage;
    if (setjmp(error.leave)) {
        jpeg_destroy_compress(&info);
        return false;
    }
    jpeg_create_compress(&info);
    jpeg_mem_dest(&info, buffer, size);
    info.image_width = JDIMENSION(image.width);
    info.image_height = JDIMENSION(image.height);
    info.input_components = 3;
    info.in_color_space = JCS_RGB;
    jpeg_set_defaults(&info);
    jpeg_set_quality(&info, quality, TRUE);
    jpeg_start_compress(&info, TRUE);
    while (info.next_scanline < info.image_height) {
        JSAMPROW line = const_cast<JSAMPROW>(image.pixels.data() + std::size_t(info.next_scanline) * info.image_width * 3);
        jpeg_write_scanlines(&info, &line, 1);
    }
    jpeg_finish_compress(&info);
    jpeg_destroy_compress(&info);
    return true;
}
}

Image Image::decode(const std::string &data)
{
    const std::string_view start = std::string_view(data).substr(0, 12);
    if (start.starts_with("\xFF\xD8\xFF")) {
        return decodeJpeg(data);
    }
    if (start.starts_with("\x89PNG\r\n\x1A\n")) {
        return decodePng(data);
    }
    if (start.starts_with("RIFF") && start.ends_with("WEBP") && start.size() == 12) {
        return decodeWebp(data);
    }
    return {};
}

Image Image::read(const std::string &path)
{
    const auto data = Files::read(path);
    return data ? decode(*data) : Image();
}

Image Image::scaledToHeight(int maxHeight) const
{
    if (isEmpty() || maxHeight <= 0 || height <= maxHeight) {
        return *this;
    }
    Image result;
    result.height = maxHeight;
    result.width = std::max(1, int((std::int64_t(width) * maxHeight + height / 2) / height));
    result.pixels.resize(std::size_t(result.width) * std::size_t(result.height) * 3);
    // Each pixel is the average of the ones it covers.
    for (int y = 0; y < result.height; ++y) {
        const int top = int(std::int64_t(y) * height / result.height);
        const int bottom = std::max(top + 1, int(std::int64_t(y + 1) * height / result.height));
        for (int x = 0; x < result.width; ++x) {
            const int left = int(std::int64_t(x) * width / result.width);
            const int right = std::max(left + 1, int(std::int64_t(x + 1) * width / result.width));
            std::uint64_t sums[3] = {0, 0, 0};
            for (int row = top; row < bottom; ++row) {
                const std::uint8_t *pixel = pixels.data() + (std::size_t(row) * std::size_t(width) + std::size_t(left)) * 3;
                for (int column = left; column < right; ++column, pixel += 3) {
                    sums[0] += pixel[0];
                    sums[1] += pixel[1];
                    sums[2] += pixel[2];
                }
            }
            const std::uint64_t count = std::uint64_t(bottom - top) * std::uint64_t(right - left);
            std::uint8_t *target = result.pixels.data() + (std::size_t(y) * std::size_t(result.width) + std::size_t(x)) * 3;
            for (int channel = 0; channel < 3; ++channel) {
                target[channel] = std::uint8_t((sums[channel] + count / 2) / count);
            }
        }
    }
    return result;
}

std::string Image::toJpeg(int quality) const
{
    if (isEmpty() || width > 65500 || height > 65500) {
        return {};
    }
    unsigned char *buffer = nullptr;
    unsigned long size = 0;
    const bool encoded = encodeJpegInto(*this, quality, &buffer, &size);
    std::string data;
    if (encoded) {
        data.assign(reinterpret_cast<const char *>(buffer), size);
    }
    std::free(buffer);
    return data;
}

} // namespace Kobold
