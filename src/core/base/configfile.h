// SPDX-License-Identifier: MIT

#pragma once

#include "text.h"

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Kobold
{

// A settings file in the format of KDE's KConfig, which wrote koboldrc up to version 0.2: groups
// of Key=Value lines. Only the entries that change are written: comments, order, other groups and
// keys stay as they are.
class ConfigFile
{
public:
    // Reads the file; a missing one is empty.
    explicit ConfigFile(std::string path);

    const std::string &path() const
    {
        return m_path;
    }

    // In the order of the file, new ones last.
    StringList groups() const;
    bool has(const std::string &group, const std::string &key) const;

    std::string text(const std::string &group, const std::string &key, const std::string &otherwise = {}) const;
    int integer(const std::string &group, const std::string &key, int otherwise) const;
    bool boolean(const std::string &group, const std::string &key, bool otherwise) const;
    StringList list(const std::string &group, const std::string &key) const;

    void setText(const std::string &group, const std::string &key, const std::string &value);
    void setInteger(const std::string &group, const std::string &key, int value);
    void setBoolean(const std::string &group, const std::string &key, bool value);
    void setList(const std::string &group, const std::string &key, const StringList &values);
    void remove(const std::string &group, const std::string &key);

    // Applies the changes to the file as it is now, so that what another program wrote to other
    // entries is kept. Returns false when the file cannot be read or written.
    bool save();

private:
    struct Line {
        // Empty in the part before the first group.
        std::string group;
        // Empty for a group header, a comment, a blank line or a line that is not understood.
        std::string key;
        std::string value;
        // The line as it is in the file.
        std::string source;
        bool isHeader = false;
    };

    static std::vector<Line> parse(const std::string &content);
    static void apply(std::vector<Line> &lines, const std::string &group, const std::string &key, const std::optional<std::string> &value);
    const Line *find(const std::string &group, const std::string &key) const;
    void change(const std::string &group, const std::string &key, std::optional<std::string> value);

    std::string m_path;
    std::vector<Line> m_lines;
    // Not saved yet; no value for a removed entry.
    std::vector<std::pair<std::pair<std::string, std::string>, std::optional<std::string>>> m_changes;
};

} // namespace Kobold
