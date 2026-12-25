// SPDX-License-Identifier: MIT

#include "shelfcovers.h"
#include "base/checksum.h"
#include "base/files.h"
#include "base/i18n.h"

#include <string>

namespace Kobold::ShelfCovers
{

namespace
{
Image scaled(const Image &image)
{
    return image.scaledToHeight(MaxHeight);
}
}

std::string cacheFolder()
{
    return Files::cacheFolder() + "/kobold/shelves";
}

std::string cachePath(std::int64_t bookId)
{
    return cacheFolder() + formatted("/%1.jpg", bookId);
}

std::string imagesFolder()
{
    return Files::dataFolder() + "/kobold" + "/shelves/covers";
}

Image cover(const ShelfBook &book, const Shelf &shelf)
{
    const BookMetadata metadata = book.effective();
    if (!metadata.coverImage.empty()) {
        const Image image = Image::read(metadata.coverImage);
        if (!image.isEmpty()) {
            return scaled(image);
        }
    }
    const std::string filePath = Files::joined(shelf.path, book.path);
    // A chosen page is cached under its own name.
    const std::string path = metadata.coverPage >= 0 ? cacheFolder() + formatted("/%1-p%2.jpg", book.id, metadata.coverPage) : cachePath(book.id);
    if (Files::exists(path) && Files::modified(path) >= book.modified) {
        Image image = Image::read(path);
        if (!image.isEmpty()) {
            return image;
        }
    }

    Image image = metadata.coverPage >= 0 ? ShelfMetadata::readPage(filePath, metadata.coverPage) : Image();
    if (image.isEmpty()) {
        image = ShelfMetadata::readCover(filePath);
    }
    if (image.isEmpty()) {
        return image;
    }
    image = scaled(image);
    Files::createFolders(cacheFolder());
    Files::writeAtomically(path, image.toJpeg(85));
    return image;
}

Image seriesCover(const SeriesMetadata &series)
{
    if (series.coverImage.empty()) {
        return {};
    }
    return scaled(Image::read(series.coverImage));
}

void forget(std::int64_t bookId)
{
    Files::remove(cachePath(bookId));
}

std::string storeImage(const std::string &data, std::string *errorString)
{
    const Image image = Image::decode(data);
    if (image.isEmpty()) {
        *errorString = i18n("this is not an image Kobold can read");
        return {};
    }
    // Named after its content: the same image is kept once.
    const std::string name = Checksum::sha1(data).substr(0, 16) + ".jpg";
    const std::string path = Files::joined(imagesFolder(), name);
    Files::createFolders(imagesFolder());
    if (!Files::exists(path) && !Files::writeAtomically(path, scaled(image).toJpeg(90))) {
        *errorString = i18n("cannot write %1", path);
        return {};
    }
    return path;
}

std::string storeImageFile(const std::string &path, std::string *errorString)
{
    const auto data = Files::read(path);
    if (!data) {
        *errorString = i18n("cannot read %1", path);
        return {};
    }
    return storeImage(*data, errorString);
}

} // namespace Kobold::ShelfCovers
