// SPDX-License-Identifier: MIT

#include "koboconf.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>
#include <vector>

namespace Kobold::KoboConf
{

namespace
{
const std::string StoreSection = "[OneStoreServices]";
const std::string EndpointKey = "api_endpoint";
const std::string PreferencesSection = "[ApplicationPreferences]";
const std::string SideloadedKey = "SideloadedMode";

struct Line {
    // Without its line ending.
    std::string text;
    std::string ending;
};

std::vector<Line> splitLines(const std::string &content)
{
    std::vector<Line> lines;
    std::size_t start = 0;
    while (start < content.size()) {
        const std::size_t newline = content.find('\n', start);
        if (newline == std::string::npos) {
            lines.push_back({content.substr(start), std::string()});
            break;
        }
        const bool crlf = newline > start && content.at(newline - 1) == '\r';
        lines.push_back({content.substr(start, newline - start - (crlf ? 1 : 0)), crlf ? "\r\n" : "\n"});
        start = newline + 1;
    }
    return lines;
}

std::string joinLines(const std::vector<Line> &lines)
{
    std::string content;
    for (const Line &line : lines) {
        content += line.text + line.ending;
    }
    return content;
}

bool isSectionHeader(const std::string &text)
{
    return Text::trimmed(text).starts_with('[');
}

bool isKeyLine(const std::string &text, const std::string &key)
{
    const std::string trimmed = Text::trimmed(text);
    if (!trimmed.starts_with(key)) {
        return false;
    }
    return Text::trimmed(trimmed.substr(key.size())).starts_with('=');
}

// Index of the section header.
std::optional<std::size_t> findSection(const std::vector<Line> &lines, const std::string &section)
{
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (Text::trimmed(lines.at(i).text) == section) {
            return i;
        }
    }
    return std::nullopt;
}

// End of the section starting at header: index of the next header, or lines.size().
std::size_t sectionEnd(const std::vector<Line> &lines, std::size_t header)
{
    for (std::size_t i = header + 1; i < lines.size(); ++i) {
        if (isSectionHeader(lines.at(i).text)) {
            return i;
        }
    }
    return lines.size();
}

// The line ending used by the file, "\n" when it has none.
std::string fileEnding(const std::vector<Line> &lines)
{
    for (const Line &line : lines) {
        if (!line.ending.empty()) {
            return line.ending;
        }
    }
    return "\n";
}
}

std::string filePath(const std::string &deviceRoot)
{
    return Files::joined(deviceRoot, ".kobo/Kobo/Kobo eReader.conf");
}

std::string originalCopyPath(const std::string &deviceRoot)
{
    return Files::joined(deviceRoot, ".kobold/Kobo eReader.conf.orig");
}

namespace
{
std::optional<std::string> valueOf(const std::string &content, const std::string &section, const std::string &key)
{
    const std::vector<Line> lines = splitLines(content);
    const std::optional<std::size_t> header = findSection(lines, section);
    if (!header) {
        return std::nullopt;
    }
    const std::size_t end = sectionEnd(lines, *header);
    for (std::size_t i = *header + 1; i < end; ++i) {
        if (isKeyLine(lines.at(i).text, key)) {
            const std::string &text = lines.at(i).text;
            return Text::trimmed(text.substr(text.find('=') + 1));
        }
    }
    return std::nullopt;
}

std::string withValue(const std::string &content, const std::string &section, const std::string &key, const std::string &value)
{
    std::vector<Line> lines = splitLines(content);
    const std::string ending = fileEnding(lines);
    const std::string newText = key + '=' + value;

    const std::optional<std::size_t> header = findSection(lines, section);
    if (!header) {
        if (!lines.empty() && lines.back().ending.empty()) {
            lines.back().ending = ending;
        }
        lines.push_back({section, ending});
        lines.push_back({newText, ending});
        return joinLines(lines);
    }

    const std::size_t end = sectionEnd(lines, *header);
    for (std::size_t i = *header + 1; i < end; ++i) {
        if (isKeyLine(lines.at(i).text, key)) {
            lines[i].text = newText;
            return joinLines(lines);
        }
    }

    // After the last non-empty line of the section, so blank separators stay in place.
    std::size_t insertAt = *header + 1;
    for (std::size_t i = *header + 1; i < end; ++i) {
        if (!Text::trimmed(lines.at(i).text).empty()) {
            insertAt = i + 1;
        }
    }
    if (lines.at(insertAt - 1).ending.empty()) {
        lines[insertAt - 1].ending = ending;
    }
    lines.insert(lines.begin() + std::ptrdiff_t(insertAt), {newText, ending});
    return joinLines(lines);
}
}

std::optional<std::string> apiEndpoint(const std::string &content)
{
    return valueOf(content, StoreSection, EndpointKey);
}

std::string withApiEndpoint(const std::string &content, const std::string &value)
{
    return withValue(content, StoreSection, EndpointKey, value);
}

bool sideloadedMode(const std::string &content)
{
    const std::optional<std::string> value = valueOf(content, PreferencesSection, SideloadedKey);
    return value && Text::compareIgnoringCase(*value, "true") == 0;
}

std::string withSideloadedMode(const std::string &content, bool enabled)
{
    return withValue(content, PreferencesSection, SideloadedKey, enabled ? "true" : "false");
}

ReadResult read(const std::string &deviceRoot)
{
    ReadResult result;
    const std::string path = filePath(deviceRoot);
    if (!Files::exists(path)) {
        result.errorString = i18n("%1 not found; start the Kobo once before plugging it in", path);
        return result;
    }
    const auto content = Files::read(path);
    if (!content) {
        result.errorString = i18n("cannot read %1: %2", path, Files::lastError());
        return result;
    }
    result.content = *content;
    result.ok = true;
    return result;
}

bool write(const std::string &deviceRoot, const std::string &content, std::string *errorString)
{
    const std::string path = filePath(deviceRoot);
    const std::string copyPath = originalCopyPath(deviceRoot);
    if (!Files::exists(copyPath)) {
        if (!Files::createFolders(Files::parentOf(copyPath)) || !Files::copy(path, copyPath)) {
            *errorString = i18n("cannot keep a copy of %1 in %2", path, copyPath);
            return false;
        }
    }

    if (!Files::writeAtomically(path, content)) {
        *errorString = i18n("cannot write %1: %2", path, Files::lastError());
        return false;
    }
    return true;
}

} // namespace Kobold::KoboConf
