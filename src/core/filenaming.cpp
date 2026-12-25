// SPDX-License-Identifier: MIT

#include "filenaming.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>
#include "localfiles.h"
#include "komgabook.h"

namespace Kobold::FileNaming
{

namespace
{
bool isForbidden(char character)
{
    static constexpr std::string_view Forbidden = "/\\:*?\"<>|";
    return static_cast<unsigned char>(character) < 0x20 || character == 0x7f || contains(Forbidden, std::string_view(&character, 1));
}

std::string trimSpacesAndDots(const std::string &text)
{
    std::string result = text;
    for (;;) {
        std::string trimmed = Text::trimmed(result);
        const std::size_t begin = std::min(trimmed.find_first_not_of('.'), trimmed.size());
        trimmed.erase(0, begin);
        trimmed.erase(trimmed.find_last_not_of('.') + 1);
        if (trimmed == result) {
            return result;
        }
        result = std::move(trimmed);
    }
}

std::string composeFileName(const std::string &stem, const std::string &suffix, const std::string &extension)
{
    const std::string tail = suffix + '.' + extension;
    const std::size_t stemBudget = MaxFileNameBytes - tail.size();
    std::string truncatedStem = trimSpacesAndDots(truncateUtf8(stem, stemBudget));
    if (truncatedStem.empty()) {
        truncatedStem = "_";
    }
    return truncatedStem + tail;
}
}

std::string primaryAuthor(const KomgaBook &book)
{
    for (const KomgaAuthor &author : book.authors) {
        if (Text::compareIgnoringCase(author.role, "writer") == 0 && !Text::trimmed(author.name).empty()) {
            return Text::trimmed(author.name);
        }
    }
    for (const KomgaAuthor &author : book.authors) {
        if (!Text::trimmed(author.name).empty()) {
            return Text::trimmed(author.name);
        }
    }
    return Text::trimmed(book.seriesTitle);
}

std::string sanitize(const std::string &component)
{
    std::string result = component;
    for (char &character : result) {
        if (isForbidden(character)) {
            character = '_';
        }
    }
    result = trimSpacesAndDots(result);
    return result.empty() ? "_" : result;
}

std::string extensionFor(const std::string &mediaType)
{
    if (mediaType == MediaTypeEpub || isComicMediaType(mediaType)) {
        return "kepub.epub";
    }
    if (mediaType == MediaTypePdf) {
        return "pdf";
    }
    return {};
}

std::string truncateUtf8(const std::string &text, std::size_t maxBytes)
{
    if (text.size() <= maxBytes) {
        return text;
    }
    std::size_t end = maxBytes;
    // Not in the middle of a character.
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) {
        --end;
    }
    return text.substr(0, end);
}

StringList candidateFileNames(const KomgaBook &book)
{
    const std::string extension = extensionFor(book.mediaType);
    if (extension.empty()) {
        return {};
    }

    std::string title = Text::trimmed(book.title);
    if (title.empty()) {
        title = Text::trimmed(book.name);
    }
    if (title.empty()) {
        title = book.id;
    }
    // A local file keeps its own name (SPEC-LOCAL.md §3).
    if (LocalFiles::isLocalId(book.id)) {
        const std::string stem = sanitize(title);
        StringList names{composeFileName(stem, std::string(), extension)};
        for (int n = 2; n <= 9; ++n) {
            names.push_back(composeFileName(stem, formatted(" [%1]", n), extension));
        }
        return names;
    }

    std::string author = primaryAuthor(book);
    if (author.empty()) {
        author = "Unknown";
    }

    const std::string stem = sanitize(author) + " - " + sanitize(title);
    return {
        composeFileName(stem, std::string(), extension),
        composeFileName(stem, formatted(" [%1]", sanitize(Text::left(book.id, 6))), extension),
        composeFileName(stem, formatted(" [%1]", sanitize(book.id)), extension),
    };
}

} // namespace Kobold::FileNaming
