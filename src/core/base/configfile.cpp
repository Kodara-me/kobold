// SPDX-License-Identifier: MIT

#include "configfile.h"
#include "files.h"

#include <glib.h>

#include <algorithm>
#include <limits>

namespace Kobold
{

namespace
{
std::string unescaped(std::string_view text)
{
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 >= text.size()) {
            result += text[i];
            continue;
        }
        const char code = text[++i];
        switch (code) {
        case 's':
            result += ' ';
            break;
        case 't':
            result += '\t';
            break;
        case 'n':
            result += '\n';
            break;
        case 'r':
            result += '\r';
            break;
        case '\\':
            result += '\\';
            break;
        case 'x':
            if (i + 2 < text.size() && g_ascii_isxdigit(text[i + 1]) && g_ascii_isxdigit(text[i + 2])) {
                result += char(g_ascii_xdigit_value(text[i + 1]) * 16 + g_ascii_xdigit_value(text[i + 2]));
                i += 2;
                break;
            }
            [[fallthrough]];
        default:
            // "\;" and "\," belong to lists.
            result += '\\';
            result += code;
        }
    }
    return result;
}

std::string hexadecimal(char character)
{
    return "\\x" + Text::toHex(std::string_view(&character, 1));
}

std::string escapedValue(std::string_view text)
{
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char character = text[i];
        switch (character) {
        case ' ':
            // The spaces around a value are not part of it.
            result += i == 0 || i + 1 == text.size() ? "\\s" : " ";
            break;
        case '\t':
            result += "\\t";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\\':
            result += "\\\\";
            break;
        default:
            result += static_cast<unsigned char>(character) < 32 ? hexadecimal(character) : std::string(1, character);
        }
    }
    return result;
}

// Names also hide what separates them from the rest of the line.
std::string escapedName(std::string_view text)
{
    std::string result;
    for (const char character : escapedValue(text)) {
        result += character == '=' || character == '[' || character == ']' ? hexadecimal(character) : std::string(1, character);
    }
    return result;
}
}

ConfigFile::ConfigFile(std::string path)
    : m_path(std::move(path))
    , m_lines(parse(Files::read(m_path).value_or(std::string())))
{
}

std::vector<ConfigFile::Line> ConfigFile::parse(const std::string &content)
{
    std::vector<Line> lines;
    if (content.empty()) {
        return lines;
    }
    StringList sources = Text::split(content, '\n');
    if (sources.back().empty()) {
        sources.pop_back();
    }
    std::string group;
    for (std::string &source : sources) {
        Line line;
        const std::string text = Text::trimmed(source);
        const std::size_t equals = text.find('=');
        if (text.starts_with('[') && text.ends_with(']')) {
            group = unescaped(std::string_view(text).substr(1, text.size() - 2));
            line.isHeader = true;
        } else if (!text.empty() && !text.starts_with('#') && equals != std::string::npos) {
            line.key = unescaped(Text::trimmed(std::string_view(text).substr(0, equals)));
            line.value = unescaped(Text::trimmed(std::string_view(text).substr(equals + 1)));
        }
        line.group = group;
        line.source = std::move(source);
        lines.push_back(std::move(line));
    }
    return lines;
}

void ConfigFile::apply(std::vector<Line> &lines, const std::string &group, const std::string &key, const std::optional<std::string> &value)
{
    const auto isEntry = [&](const Line &line) {
        return !line.isHeader && line.group == group && line.key == key;
    };
    if (!value) {
        std::erase_if(lines, isEntry);
        return;
    }
    Line entry{group, key, *value, escapedName(key) + '=' + escapedValue(*value), false};
    // The last of several lines is the one that counts.
    if (const auto found = std::find_if(lines.rbegin(), lines.rend(), isEntry); found != lines.rend()) {
        *found = std::move(entry);
        return;
    }
    // After the group's last line that is not blank.
    const auto last = std::find_if(lines.rbegin(), lines.rend(), [&](const Line &line) {
        return line.group == group && (line.isHeader || !Text::trimmed(line.source).empty());
    });
    if (last != lines.rend()) {
        lines.insert(last.base(), std::move(entry));
        return;
    }
    if (!lines.empty() && !Text::trimmed(lines.back().source).empty()) {
        lines.push_back(Line{lines.back().group, {}, {}, {}, false});
    }
    lines.push_back(Line{group, {}, {}, '[' + escapedName(group) + ']', true});
    lines.push_back(std::move(entry));
}

const ConfigFile::Line *ConfigFile::find(const std::string &group, const std::string &key) const
{
    const auto found = std::find_if(m_lines.rbegin(), m_lines.rend(), [&](const Line &line) {
        return !line.isHeader && line.group == group && line.key == key;
    });
    return found == m_lines.rend() ? nullptr : &*found;
}

void ConfigFile::change(const std::string &group, const std::string &key, std::optional<std::string> value)
{
    apply(m_lines, group, key, value);
    m_changes.emplace_back(std::pair(group, key), std::move(value));
}

StringList ConfigFile::groups() const
{
    StringList names;
    for (const Line &line : m_lines) {
        if (line.isHeader && std::find(names.begin(), names.end(), line.group) == names.end()) {
            names.push_back(line.group);
        }
    }
    return names;
}

bool ConfigFile::has(const std::string &group, const std::string &key) const
{
    return find(group, key) != nullptr;
}

std::string ConfigFile::text(const std::string &group, const std::string &key, const std::string &otherwise) const
{
    const Line *line = find(group, key);
    return line ? line->value : otherwise;
}

int ConfigFile::integer(const std::string &group, const std::string &key, int otherwise) const
{
    const auto number = Text::toInteger(text(group, key));
    const bool fits = number && *number >= std::numeric_limits<int>::min() && *number <= std::numeric_limits<int>::max();
    return fits ? int(*number) : otherwise;
}

bool ConfigFile::boolean(const std::string &group, const std::string &key, bool otherwise) const
{
    const Line *line = find(group, key);
    if (!line) {
        return otherwise;
    }
    const std::string value = Text::toLower(line->value);
    return value == "true" || value == "1" || value == "on" || value == "yes";
}

StringList ConfigFile::list(const std::string &group, const std::string &key) const
{
    const std::string value = text(group, key);
    // How KConfig writes a list holding one empty text.
    if (value == "\\0") {
        return {std::string()};
    }
    StringList values;
    if (value.empty()) {
        return values;
    }
    std::string current;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 1 < value.size()) {
            current += value[++i];
        } else if (value[i] == ',') {
            values.push_back(std::exchange(current, {}));
        } else {
            current += value[i];
        }
    }
    values.push_back(current);
    return values;
}

void ConfigFile::setText(const std::string &group, const std::string &key, const std::string &value)
{
    change(group, key, value);
}

void ConfigFile::setInteger(const std::string &group, const std::string &key, int value)
{
    change(group, key, std::to_string(value));
}

void ConfigFile::setBoolean(const std::string &group, const std::string &key, bool value)
{
    change(group, key, value ? "true" : "false");
}

void ConfigFile::setList(const std::string &group, const std::string &key, const StringList &values)
{
    if (values.size() == 1 && values.front().empty()) {
        change(group, key, "\\0");
        return;
    }
    StringList escaped;
    for (const std::string &value : values) {
        escaped.push_back(Text::replaced(Text::replaced(value, "\\", "\\\\"), ",", "\\,"));
    }
    change(group, key, Text::join(escaped, ","));
}

void ConfigFile::remove(const std::string &group, const std::string &key)
{
    if (has(group, key)) {
        change(group, key, std::nullopt);
    }
}

bool ConfigFile::save()
{
    if (m_changes.empty()) {
        return true;
    }
    const auto content = Files::read(m_path);
    if (!content && Files::exists(m_path)) {
        return false;
    }
    std::vector<Line> lines = parse(content.value_or(std::string()));
    for (const auto &[entry, value] : m_changes) {
        apply(lines, entry.first, entry.second, value);
    }
    std::string written;
    for (const Line &line : lines) {
        written += line.source + '\n';
    }
    if (!Files::createFolders(Files::parentOf(m_path)) || !Files::writeAtomically(m_path, written, Files::Access::Private)) {
        return false;
    }
    m_lines = std::move(lines);
    m_changes.clear();
    return true;
}

} // namespace Kobold
