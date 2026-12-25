// SPDX-License-Identifier: MIT

#include "shelffolder.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>
#include <vector>

#include <algorithm>

namespace Kobold::ShelfFolder
{

std::string defaultParent()
{
    return Files::documentsFolder();
}

std::optional<Shelf> createLibrary(ShelfDatabase *database, const std::string &parent, std::string *errorString)
{
    const std::string baseName = i18nc("@info folder and shelf name", "Kobold Library");
    std::string name = baseName;
    std::string folder = Files::joined(parent, name);
    const auto isTaken = [](const std::string &path) {
        return Files::exists(path) && !Files::entries(path, {.files = true, .folders = true, .hidden = true}).empty();
    };
    // An empty folder of that name is taken as it is; another one gets a number.
    for (int number = 2; isTaken(folder); ++number) {
        name = formatted("%1 %2", baseName, number);
        folder = Files::joined(parent, name);
    }
    if (!Files::createFolders(folder)) {
        *errorString = i18n("cannot create %1", folder);
        return std::nullopt;
    }

    // Dolphin and the KDE file dialogs read the folder's icon here.
    Files::writeAtomically(Files::joined(folder, ".directory"), "[Desktop Entry]\nIcon=" + std::string(IconName) + "\n");

    const std::vector<Shelf> shelves = database->shelves();
    const auto taken = [&shelves](const std::string &candidate) {
        return std::any_of(shelves.cbegin(), shelves.cend(), [&candidate](const Shelf &shelf) {
            return Text::compareIgnoringCase(shelf.name, candidate) == 0;
        });
    };
    std::string shelfName = name;
    for (int number = 2; taken(shelfName); ++number) {
        shelfName = formatted("%1 %2", baseName, number);
    }
    return database->addShelf(shelfName, folder, errorString);
}

} // namespace Kobold::ShelfFolder
