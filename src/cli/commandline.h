// SPDX-License-Identifier: MIT

#pragma once

#include "base/text.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace Kobold::Cli
{

// The word at index, or an empty one.
std::string wordAt(const StringList &words, std::size_t index);
// The words from index on.
StringList wordsFrom(const StringList &words, std::size_t index);

// Whether an answer to a [y/N] question is yes, in the user's language.
bool isYes(const std::string &answer);

// Runs start on the event loop, then the loop until start's argument is called with an exit code.
int runToEnd(const std::function<void(std::function<void(int exitCode)> finished)> &start);

// Options and words of a command line. Options may stand anywhere: --name, --name value and
// --name=value; "--" ends them.
class CommandLine
{
public:
    // valueName is empty for an option without a value.
    void addOption(const std::string &name, const std::string &description, const std::string &valueName = std::string());
    void addShortOption(char letter, const std::string &name, const std::string &description);
    // False with a message when an option is unknown or misses its value.
    bool parse(const StringList &arguments, std::string *errorString);

    bool isSet(const std::string &name) const;
    // The last value given, or an empty one.
    std::string value(const std::string &name) const;
    StringList values(const std::string &name) const;
    const StringList &words() const;

    // The usage line, the description and the options.
    std::string help(const std::string &description, const std::string &commandDescription) const;

private:
    struct Option {
        char letter = 0;
        std::string name;
        std::string description;
        std::string valueName;
    };
    const Option *find(const std::string &name) const;

    std::vector<Option> m_options;
    std::map<std::string, StringList> m_values;
    StringList m_words;
};

} // namespace Kobold::Cli
