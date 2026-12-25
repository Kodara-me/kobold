// SPDX-License-Identifier: MIT

#pragma once

#include "base/eventloop.h"
#include "base/files.h"
#include "base/i18n.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

// A small test runner. Each TEST runs with an event loop of its own; a failed check ends it.
//
//     TEST(readsTheEndpoint) { EQUAL(KoboConf::apiEndpoint(conf), "https://…"); }
//
// SETUP_ONCE runs before the first test; SETUP and CLEANUP run around each one.
//
// The program takes the names of the tests to run; without any, it runs them all.
namespace Kobold::Testing
{

struct Failure {
    std::string message;
};

struct Test {
    const char *name;
    void (*function)();
};

inline std::vector<Test> &tests()
{
    static std::vector<Test> all;
    return all;
}

struct Steps {
    std::vector<void (*)()> setUpOnce;
    std::vector<void (*)()> setUp;
    std::vector<void (*)()> cleanUp;
};

inline Steps &steps()
{
    static Steps all;
    return all;
}

struct StepRegistration {
    StepRegistration(std::vector<void (*)()> &list, void (*function)())
    {
        list.push_back(function);
    }
};

// The row of a table of cases being checked, named in a failure.
inline std::string &currentCase()
{
    static std::string name;
    return name;
}

struct Registration {
    Registration(const char *name, void (*function)())
    {
        tests().push_back({name, function});
    }
};

template<typename T>
std::string shown(const T &value);

template<typename T>
concept Printable = requires(std::ostream &stream, const T &value) { stream << value; };

template<typename T>
concept Range = requires(const T &value) {
    value.begin();
    value.end();
};

template<typename T>
struct IsOptional : std::false_type { };
template<typename T>
struct IsOptional<std::optional<T>> : std::true_type { };

template<typename T>
std::string shown(const T &value)
{
    std::ostringstream text;
    if constexpr (std::is_same_v<T, bool>) {
        text << (value ? "true" : "false");
    } else if constexpr (std::is_enum_v<T>) {
        text << "enum " << static_cast<long long>(value);
    } else if constexpr (Printable<T>) {
        text << '"' << value << '"';
    } else if constexpr (IsOptional<T>::value) {
        text << (value ? shown(*value) : "nothing");
    } else if constexpr (requires { value.toIsoWithMilliseconds(); }) {
        text << value.toIsoWithMilliseconds();
    } else if constexpr (requires { value.toString(); }) {
        text << value.toString();
    } else if constexpr (Range<T>) {
        text << '{';
        for (const auto &item : value) {
            text << ' ' << shown(item);
        }
        text << " }";
    } else {
        text << "(a value that cannot be printed)";
    }
    return text.str();
}

[[noreturn]] inline void fail(const char *file, int line, const std::string &message)
{
    throw Failure{std::string(file) + ':' + std::to_string(line) + ": " + (currentCase().empty() ? std::string() : '[' + currentCase() + "] ") + message};
}

template<typename Actual, typename Expected>
void equal(const Actual &actual, const Expected &expected, const char *text, const char *file, int line)
{
    bool same = false;
    if constexpr (std::is_integral_v<Actual> && std::is_integral_v<Expected> && !std::is_same_v<Actual, bool> && !std::is_same_v<Expected, bool>) {
        same = std::cmp_equal(actual, expected);
    } else {
        same = actual == expected;
    }
    if (!same) {
        fail(file, line, std::string(text) + "\n      is       " + shown(actual) + "\n      expected " + shown(expected));
    }
}

// Runs the event loop until condition is true. False when it never was.
inline bool waitFor(const std::function<bool()> &condition, std::chrono::milliseconds patience = std::chrono::seconds(20))
{
    const auto deadline = std::chrono::steady_clock::now() + patience;
    while (!condition()) {
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        EventLoop::current().runFor(std::chrono::milliseconds(10));
    }
    return true;
}

// Runs the event loop for that long.
inline void pause(std::chrono::milliseconds duration)
{
    waitFor([]() { return false; }, duration);
}

inline void runSteps(const std::vector<void (*)()> &functions)
{
    for (void (*const function)() : functions) {
        function();
    }
}

inline int run(int count, char **arguments)
{
    // The settings, books, cache and keyring of the user are never read or written.
    const Files::TemporaryFolder home;
    if (!home.isValid()) {
        std::cout << "no temporary folder" << std::endl;
        return EXIT_FAILURE;
    }
    for (const auto &[name, folder] : {std::pair("HOME", "home"), {"XDG_CONFIG_HOME", "config"}, {"XDG_DATA_HOME", "data"}, {"XDG_CACHE_HOME", "cache"}, {"XDG_STATE_HOME", "state"}}) {
        setenv(name, home.filePath(folder).c_str(), 1);
    }
    setenv("KOBOLD_KEYCHAIN", "memory", 1);
    // English messages and numbers, whatever the language of the machine.
    setenv("LC_ALL", "C.UTF-8", 1);
    I18n::setup();
    const std::vector<std::string> wanted(arguments + 1, arguments + count);
    int failures = 0;
    int done = 0;
    for (const Test &test : tests()) {
        if (!wanted.empty() && std::find(wanted.begin(), wanted.end(), test.name) == wanted.end()) {
            continue;
        }
        ++done;
        try {
            const EventLoop loop;
            // Also after a failure, while the loop exists.
            const struct CleanUp {
                ~CleanUp()
                {
                    runSteps(steps().cleanUp);
                }
            } cleanUp;
            currentCase().clear();
            if (done == 1) {
                runSteps(steps().setUpOnce);
            }
            runSteps(steps().setUp);
            test.function();
            std::cout << "ok    " << test.name << std::endl;
        } catch (const Failure &failure) {
            ++failures;
            std::cout << "FAIL  " << test.name << "\n      " << failure.message << std::endl;
        } catch (const std::exception &error) {
            ++failures;
            std::cout << "FAIL  " << test.name << "\n      exception: " << error.what() << std::endl;
        }
    }
    std::cout << done - failures << " passed, " << failures << " failed" << std::endl;
    return failures == 0 && done > 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

} // namespace Kobold::Testing

#define TEST(name)                                                                                                                                             \
    static void name();                                                                                                                                        \
    static const Kobold::Testing::Registration registration_##name(#name, name);                                                                               \
    static void name()

#define KOBOLD_TEST_STEP(name, list)                                                                                                                           \
    static void name();                                                                                                                                        \
    static const Kobold::Testing::StepRegistration registration_##name(Kobold::Testing::steps().list, name);                                                   \
    static void name()
#define SETUP_ONCE KOBOLD_TEST_STEP(setUpOnceForTests, setUpOnce)
#define SETUP KOBOLD_TEST_STEP(setUpForTest, setUp)
#define CLEANUP KOBOLD_TEST_STEP(cleanUpAfterTest, cleanUp)

#define CHECK(condition)                                                                                                                                       \
    do {                                                                                                                                                       \
        if (!(condition)) {                                                                                                                                    \
            Kobold::Testing::fail(__FILE__, __LINE__, #condition " is false");                                                                                 \
        }                                                                                                                                                      \
    } while (false)

// With a text that explains the failure.
#define CHECK_WITH(condition, message)                                                                                                                         \
    do {                                                                                                                                                       \
        if (!(condition)) {                                                                                                                                    \
            Kobold::Testing::fail(__FILE__, __LINE__, std::string(#condition " is false: ") + (message));                                                      \
        }                                                                                                                                                      \
    } while (false)

#define EQUAL(actual, ...) Kobold::Testing::equal((actual), __VA_ARGS__, #actual, __FILE__, __LINE__)

#define WAIT_FOR(condition)                                                                                                                                    \
    do {                                                                                                                                                       \
        if (!Kobold::Testing::waitFor([&]() {                                                                                                                  \
                return bool(condition);                                                                                                                        \
            })) {                                                                                                                                              \
            Kobold::Testing::fail(__FILE__, __LINE__, #condition " never came");                                                                               \
        }                                                                                                                                                      \
    } while (false)

#define TEST_MAIN                                                                                                                                              \
    int main(int count, char **arguments)                                                                                                                      \
    {                                                                                                                                                          \
        return Kobold::Testing::run(count, arguments);                                                                                                         \
    }
