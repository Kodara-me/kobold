// SPDX-License-Identifier: MIT

#include "console.h"
#include "base/files.h"
#include "base/text.h"

#include <cstdio>
#include <iostream>
#include <string>


#include <termios.h>
#include <unistd.h>

namespace Kobold::Cli
{

namespace
{
// Disables terminal echo for its lifetime.
class EchoGuard
{
public:
    EchoGuard()
    {
        if (tcgetattr(STDIN_FILENO, &m_saved) == 0) {
            termios silent = m_saved;
            silent.c_lflag &= ~tcflag_t(ECHO);
            m_active = tcsetattr(STDIN_FILENO, TCSAFLUSH, &silent) == 0;
        }
    }

    ~EchoGuard()
    {
        if (m_active) {
            tcsetattr(STDIN_FILENO, TCSAFLUSH, &m_saved);
        }
    }

    EchoGuard(const EchoGuard &) = delete;
    EchoGuard &operator=(const EchoGuard &) = delete;

private:
    termios m_saved{};
    bool m_active = false;
};
}

void printLine(const std::string &text)
{
    std::fputs(text.c_str(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

void printError(const std::string &text)
{
    std::fprintf(stderr, "kobold: error: %s\n", text.c_str());
}

void printWarning(const std::string &text)
{
    std::fprintf(stderr, "kobold: warning: %s\n", text.c_str());
}

std::string readSecret(const std::string &prompt)
{
    std::string line;
    if (Files::inputIsTerminal()) {
        std::fputs(prompt.c_str(), stderr);
        std::fflush(stderr);
        EchoGuard guard;
        std::getline(std::cin, line);
        std::fputc('\n', stderr);
    } else {
        std::getline(std::cin, line);
    }
    return Text::trimmed(line);
}

bool isInteractive()
{
    return Files::inputIsTerminal();
}

std::string readLine(const std::string &prompt)
{
    std::fputs(prompt.c_str(), stderr);
    std::fflush(stderr);
    std::string line;
    std::getline(std::cin, line);
    return Text::trimmed(line);
}

} // namespace Kobold::Cli
