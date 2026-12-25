// SPDX-License-Identifier: MIT

#include "volumerange.h"
#include "base/containers.h"
#include "support/check.h"

#include <string>

using namespace Kobold;
using namespace Kobold::Testing;

// SAC 3
TEST(matches)
{
    const struct {
        const char *label;
        std::string range;
        double number;
        bool contained;
    } rows[] = {
        {"in list start", "1-3,7,10-", 1.0, true},
        {"in list end", "1-3,7,10-", 3.0, true},
        {"gap", "1-3,7,10-", 4.0, false},
        {"single", "1-3,7,10-", 7.0, true},
        {"open end", "1-3,7,10-", 73.0, true},
        {"before open end", "1-3,7,10-", 9.5, false},
        {"exact only", "5", 5.0, true},
        {"exact other", "5", 6.0, false},
        {"decimal", "10.5", 10.5, true},
        {"decimal other", "10.5", 10.0, false},
        {"spaces", " 1 - 10 ", 10.0, true},
    };
    for (const auto &[label, range, number, contained] : rows) {
        currentCase() = label;
        const auto parsed = VolumeRange::parse(range);
        CHECK(parsed);
        EQUAL(contains(*parsed, number), contained);
    }
}

// SAC 3
TEST(rejectsInvalid)
{
    const struct {
        const char *label;
        std::string range;
    } rows[] = {
        {"empty", std::string()},
        {"blank", "  "},
        {"reversed", "3-1"},
        {"letters", "a-b"},
        {"double dash", "1--2"},
        {"negative", "-2"},
        {"empty item", "1,,2"},
        {"trailing comma", "1,"},
    };
    for (const auto &[label, range] : rows) {
        currentCase() = label;
        CHECK(!VolumeRange::parse(range));
    }
}

TEST(normalizes)
{
    EQUAL(VolumeRange::parse("10- , 7, 1-3")->toString(), "1-3,7,10-");
    EQUAL(VolumeRange::parse("2.50")->toString(), "2.5");
    EQUAL(VolumeRange::parse("4-4")->toString(), "4");
}

TEST_MAIN
