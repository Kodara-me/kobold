// SPDX-License-Identifier: MIT

#include "commandline.h"
#include "base/containers.h"
#include "base/eventloop.h"
#include "base/i18n.h"

#include <algorithm>

namespace Kobold::Cli
{

namespace
{
constexpr std::size_t HelpWidth = 79;

// "  <name>  <description>", the description wrapped in its own column.
std::string helpLine(const std::string &name, std::size_t nameWidth, const std::string &description)
{
    std::string result = "  " + Text::padded(name, int(nameWidth)) + "  ";
    const std::size_t column = nameWidth + 4;
    const std::size_t width = HelpWidth > column + 20 ? HelpWidth - column : 20;
    std::size_t used = 0;
    for (const std::string &word : Text::splitNonEmpty(description, ' ')) {
        const std::size_t length = std::size_t(Text::length(word));
        if (used > 0 && used + 1 + length > width) {
            result += '\n' + std::string(column, ' ');
            used = 0;
        }
        if (used > 0) {
            result += ' ';
            ++used;
        }
        result += word;
        used += length;
    }
    return result + '\n';
}
}

std::string wordAt(const StringList &words, std::size_t index)
{
    return index < words.size() ? words[index] : std::string();
}

StringList wordsFrom(const StringList &words, std::size_t index)
{
    return index < words.size() ? StringList(words.begin() + std::ptrdiff_t(index), words.end()) : StringList();
}

bool isYes(const std::string &answer)
{
    return Text::toLower(answer).starts_with(Text::toLower(i18nc("@info first letter of the answer yes", "y")));
}

int runToEnd(const std::function<void(std::function<void(int exitCode)> finished)> &start)
{
    EventLoop &loop = EventLoop::current();
    loop.post([&loop, &start]() {
        start([&loop](int exitCode) {
            // On the next turn: the caller may still be using the object that finished.
            loop.post([&loop, exitCode]() {
                loop.quit(exitCode);
            });
        });
    });
    return loop.run();
}

void CommandLine::addOption(const std::string &name, const std::string &description, const std::string &valueName)
{
    m_options.push_back(Option{0, name, description, valueName});
}

void CommandLine::addShortOption(char letter, const std::string &name, const std::string &description)
{
    m_options.push_back(Option{letter, name, description, std::string()});
}

const CommandLine::Option *CommandLine::find(const std::string &name) const
{
    const auto it = std::find_if(m_options.begin(), m_options.end(), [&name](const Option &option) {
        return option.name == name;
    });
    return it == m_options.end() ? nullptr : &*it;
}

bool CommandLine::parse(const StringList &arguments, std::string *errorString)
{
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string &argument = arguments[i];
        if (argument == "--") {
            m_words.insert(m_words.end(), arguments.begin() + std::ptrdiff_t(i) + 1, arguments.end());
            break;
        }
        if (argument.size() < 2 || argument[0] != '-') {
            m_words.push_back(argument);
            continue;
        }
        if (argument[1] != '-') {
            for (const char letter : argument.substr(1)) {
                const auto it = std::find_if(m_options.begin(), m_options.end(), [letter](const Option &option) {
                    return option.letter == letter;
                });
                if (it == m_options.end()) {
                    *errorString = i18n("Unknown option '%1'.", std::string(1, letter));
                    return false;
                }
                m_values[it->name];
            }
            continue;
        }
        const std::size_t equal = argument.find('=');
        const std::string name = argument.substr(2, equal == std::string::npos ? equal : equal - 2);
        const Option *option = find(name);
        if (!option) {
            *errorString = i18n("Unknown option '%1'.", name);
            return false;
        }
        StringList &values = m_values[name];
        if (option->valueName.empty()) {
            if (equal != std::string::npos) {
                *errorString = i18n("Unexpected value after '%1'.", "--" + name);
                return false;
            }
        } else if (equal != std::string::npos) {
            values.push_back(argument.substr(equal + 1));
        } else if (++i < arguments.size()) {
            values.push_back(arguments[i]);
        } else {
            *errorString = i18n("Missing value after '%1'.", "--" + name);
            return false;
        }
    }
    return true;
}

bool CommandLine::isSet(const std::string &name) const
{
    return m_values.contains(name);
}

std::string CommandLine::value(const std::string &name) const
{
    const StringList all = values(name);
    return all.empty() ? std::string() : all.back();
}

StringList CommandLine::values(const std::string &name) const
{
    return valueOf(m_values, name);
}

const StringList &CommandLine::words() const
{
    return m_words;
}

std::string CommandLine::help(const std::string &description, const std::string &commandDescription) const
{
    std::vector<std::pair<std::string, std::string>> lines;
    std::size_t width = 0;
    for (const Option &option : m_options) {
        std::string name = option.letter ? std::string("-") + option.letter + ", --" + option.name : "--" + option.name;
        if (!option.valueName.empty()) {
            name += " <" + option.valueName + '>';
        }
        width = std::max(width, std::size_t(Text::length(name)));
        lines.push_back({name, option.description});
    }
    std::string result = i18n("Usage: %1 [options] <command> [arguments]", "kobold") + '\n' + description + "\n\n" + i18n("Options:") + '\n';
    for (const auto &[name, text] : lines) {
        result += helpLine(name, width, text);
    }
    return result + '\n' + i18n("Arguments:") + '\n' + helpLine("command", width, commandDescription);
}

} // namespace Kobold::Cli
