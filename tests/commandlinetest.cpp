// SPDX-License-Identifier: MIT

#include "commandline.h"
#include "support/check.h"

using namespace Kobold;
using namespace Kobold::Cli;

namespace
{
CommandLine commandLine()
{
    CommandLine result;
    result.addShortOption('h', "help", "Show this help.");
    result.addShortOption('v', "version", "Show the version.");
    result.addOption("dry-run", "Change nothing.");
    result.addOption("set", "A value to set.", "field=value");
    return result;
}

std::string errorOf(const StringList &arguments)
{
    CommandLine line = commandLine();
    std::string error;
    CHECK(!line.parse(arguments, &error));
    return error;
}
}

TEST(optionsStandAnywhere)
{
    CommandLine line = commandLine();
    std::string error;
    CHECK_WITH(line.parse({"shelf", "--set", "title=A", "edit", "--dry-run", "--set=genre=B=C", "-", "3"}, &error), error);
    EQUAL(line.words(), StringList({"shelf", "edit", "-", "3"}));
    CHECK(line.isSet("dry-run"));
    CHECK(!line.isSet("help"));
    EQUAL(line.values("set"), StringList({"title=A", "genre=B=C"}));
    EQUAL(line.value("set"), "genre=B=C");
    EQUAL(line.value("dry-run"), std::string());
}

TEST(shortOptionsCanBeGrouped)
{
    CommandLine line = commandLine();
    std::string error;
    CHECK(line.parse({"-hv"}, &error));
    CHECK(line.isSet("help"));
    CHECK(line.isSet("version"));
}

TEST(twoDashesEndTheOptions)
{
    CommandLine line = commandLine();
    std::string error;
    CHECK(line.parse({"add", "--", "--dry-run", "-h"}, &error));
    EQUAL(line.words(), StringList({"add", "--dry-run", "-h"}));
    CHECK(!line.isSet("dry-run"));
}

TEST(mistakesAreExplained)
{
    EQUAL(errorOf({"--nope"}), "Unknown option 'nope'.");
    EQUAL(errorOf({"-x"}), "Unknown option 'x'.");
    EQUAL(errorOf({"--dry-run=yes"}), "Unexpected value after '--dry-run'.");
    EQUAL(errorOf({"--set"}), "Missing value after '--set'.");
}

TEST(helpNamesEveryOption)
{
    const std::string help = commandLine().help("Syncs books.", "What to do.");
    CHECK_WITH(Text::contains(help, "  -h, --help           Show this help.\n"), help);
    CHECK_WITH(Text::contains(help, "  --set <field=value>  A value to set.\n"), help);
    for (const std::string &line : Text::split(help, '\n')) {
        CHECK_WITH(Text::length(line) <= 79, line);
    }
}

TEST(wordsOutOfRangeAreEmpty)
{
    const StringList words{"a", "b"};
    EQUAL(wordAt(words, 1), "b");
    EQUAL(wordAt(words, 2), std::string());
    EQUAL(wordsFrom(words, 1), StringList({"b"}));
    EQUAL(wordsFrom(words, 5), StringList());
}

TEST(theLoopEndsWithTheExitCode)
{
    EQUAL(runToEnd([](const std::function<void(int)> &finished) {
              finished(3);
          }),
          3);
}

TEST_MAIN
