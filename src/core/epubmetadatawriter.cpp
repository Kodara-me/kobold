// SPDX-License-Identifier: MIT

#include "epubmetadatawriter.h"
#include "base/archive.h"
#include "base/xml.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/json.h"

#include <regex>
#include <cctype>
#include <optional>
#include <regex>
#include <string>



#include <memory>

namespace Kobold::EpubMetadataWriter
{

namespace
{
// The path of the package document, from the container.
std::string opfPath(const ZipReader &zip)
{
    for (const XmlElement &element : readXml(zip.read("META-INF/container.xml").value_or(std::string()))) {
        if (element.name == "rootfile") {
            return element.attribute("full-path");
        }
    }
    return {};
}

// The start and the end of the next element of this name, "prefix" being the one it has, from
// position. Its own children do not hold another one: these are Dublin Core elements.
struct Found {
    std::size_t start = std::string::npos;
    std::size_t end = 0;
    std::string prefix;
};

bool isNameCharacter(char character)
{
    return std::isalnum(static_cast<unsigned char>(character)) || character == '_' || character == '-' || character == '.';
}

std::optional<Found> findElement(const std::string &text, const std::string &name, std::size_t position)
{
    for (std::size_t start = text.find('<', position); start != std::string::npos; start = text.find('<', start + 1)) {
        std::size_t end = start + 1;
        while (end < text.size() && (isNameCharacter(text[end]) || text[end] == ':')) {
            ++end;
        }
        const std::string qualified = text.substr(start + 1, end - start - 1);
        const std::size_t colon = qualified.find(':');
        if (end == text.size() || (colon == std::string::npos ? qualified : qualified.substr(colon + 1)) != name) {
            continue;
        }
        const std::size_t tagEnd = text.find('>', end);
        if (tagEnd == std::string::npos) {
            return std::nullopt;
        }
        Found found{start, tagEnd + 1, colon == std::string::npos ? std::string() : qualified.substr(0, colon + 1)};
        if (text[tagEnd - 1] != '/') {
            const std::string closing = "</" + qualified + '>';
            const std::size_t close = text.find(closing, tagEnd);
            if (close == std::string::npos) {
                return std::nullopt;
            }
            found.end = close + closing.size();
        }
        return found;
    }
    return std::nullopt;
}

// Removes an element with the white space before it.
void removeElement(std::string &text, const Found &found)
{
    std::size_t start = found.start;
    while (start > 0 && std::isspace(static_cast<unsigned char>(text[start - 1]))) {
        --start;
    }
    text.erase(start, found.end - start);
}

// Whether a <meta/> element is one of Calibre's for the series.
bool isSeriesMeta(const std::string &element)
{
    return element.find("name=\"calibre:series\"") != std::string::npos || element.find("name=\"calibre:series_index\"") != std::string::npos;
}
}

std::string rewriteOpf(const std::string &opf, const EpubMetadata &metadata)
{
    // Edited as text: everything else in the document stays as it is.
    std::string text = opf;
    // The prefix used for Dublin Core elements ("dc:" in practice).
    const std::optional<Found> title = findElement(text, "title", 0);
    const std::string prefix = title ? title->prefix : "dc:";
    if (title && !metadata.title.empty()) {
        text.replace(title->start, title->end - title->start, formatted("<%1title>%2</%1title>", prefix, escapedXml(metadata.title)));
    }
    std::string added;
    if (!metadata.authors.empty()) {
        while (const auto creator = findElement(text, "creator", 0)) {
            removeElement(text, *creator);
        }
        for (const std::string &author : metadata.authors) {
            added += formatted("\n    <%1creator opf:role=\"aut\">%2</%1creator>", prefix, escapedXml(author));
        }
    }
    for (std::size_t position = 0; const auto meta = findElement(text, "meta", position);) {
        if (isSeriesMeta(text.substr(meta->start, meta->end - meta->start))) {
            removeElement(text, *meta);
            position = 0;
        } else {
            position = meta->start + 1;
        }
    }
    if (!metadata.series.empty()) {
        added += formatted("\n    <meta name=\"calibre:series\" content=\"%1\"/>", escapedXml(metadata.series));
        if (metadata.number) {
            added += formatted("\n    <meta name=\"calibre:series_index\" content=\"%1\"/>", Text::fromDouble(*metadata.number));
        }
    }
    static const std::regex metadataEnd("</(\\w+:)?metadata>");
    std::smatch end;
    if (std::regex_search(text, end, metadataEnd)) {
        text.insert(std::size_t(end.position()), added + "\n  ");
    }
    return text;
}

bool write(const std::string &epubPath, const EpubMetadata &metadata, std::string *errorString)
{
    const ZipReader source(epubPath);
    if (!source.isValid()) {
        *errorString = i18n("cannot read %1", epubPath);
        return false;
    }
    const std::string opf = opfPath(source);
    if (opf.empty()) {
        *errorString = i18n("%1 has no package document", epubPath);
        return false;
    }

    const std::string temporaryPath = epubPath + ".meta";
    Files::remove(temporaryPath);
    {
        ZipWriter target(temporaryPath);
        // The mimetype entry comes first and is stored uncompressed (EPUB OCF).
        target.add("mimetype", "application/epub+zip", false);
        const bool complete = source.readAll([&](const std::string &file, const std::string &content) {
            if (file != "mimetype") {
                target.add(file, file == opf ? rewriteOpf(content, metadata) : content);
            }
            return true;
        });
        if (!target.close() || !complete) {
            Files::remove(temporaryPath);
            *errorString = i18n("cannot write %1", temporaryPath);
            return false;
        }
    }
    Files::remove(epubPath);
    if (!Files::rename(temporaryPath, epubPath)) {
        *errorString = i18n("cannot replace %1", epubPath);
        return false;
    }
    return true;
}

} // namespace Kobold::EpubMetadataWriter
