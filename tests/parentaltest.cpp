// SPDX-License-Identifier: MIT

#include "parental.h"
#include "base/containers.h"
#include "base/files.h"
#include "support/check.h"

#include <string>
#include "settings.h"

using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
KomgaSeries series(int ageRating, const StringList &genres)
{
    KomgaSeries s;
    s.id = "S";
    s.ageRating = ageRating;
    s.genres = genres;
    return s;
}

ParentalRules defaultRules()
{
    ParentalRules rules;
    rules.enabled = true;
    rules.keywords = ParentalRules::defaultKeywords();
    return rules;
}
}

// PAC 1.
TEST(ageRule)
{
    const ParentalRules rules = defaultRules();
    CHECK(rules.isAdult(series(18, {})));
    CHECK(rules.isAdult(series(21, {})));
    CHECK(!rules.isAdult(series(16, {})));
    CHECK(!rules.isAdult(series(-1, {})));

    ParentalRules noAge = rules;
    noAge.ageLimit = 0;
    CHECK(!noAge.isAdult(series(18, {})));
}

// PAC 2.
TEST(genreRule)
{
    const ParentalRules rules = defaultRules();
    CHECK(rules.isAdult(series(-1, {"Erotica & Hentai"})));
    CHECK(rules.isAdult(series(-1, {"Action", "ÉROTIQUE"})));
    CHECK(rules.isAdult(series(-1, {"erotique"})));
    CHECK(!rules.isAdult(series(-1, {"Comedy", "Romance"})));

    ParentalRules noGenre = rules;
    noGenre.keywords.clear();
    CHECK(!noGenre.isAdult(series(-1, {"hentai"})));
}

TEST(disabledHidesNothing)
{
    ParentalRules rules = defaultRules();
    rules.enabled = false;
    CHECK(!rules.isAdult(series(18, {"hentai"})));
}

// PAC 6: only a salted hash is kept; it checks the right PIN only.
TEST(pinHash)
{
    CHECK(ParentalPin::isValid("1234"));
    CHECK(ParentalPin::isValid("12345678"));
    CHECK(!ParentalPin::isValid("123"));
    CHECK(!ParentalPin::isValid("123456789"));
    CHECK(!ParentalPin::isValid("12a4"));

    const std::string stored = ParentalPin::hash("2468", std::string(), 1000);
    CHECK(stored.starts_with("pbkdf2-sha256$1000$"));
    CHECK(!contains(stored, "2468"));
    CHECK(ParentalPin::verify("2468", stored));
    CHECK(!ParentalPin::verify("2469", stored));
    CHECK(!ParentalPin::verify("2468", "garbage"));
    // A random salt: the same PIN gives another hash.
    CHECK(ParentalPin::hash("2468", std::string(), 1000) != stored);
}

TEST(settingsRoundTrip)
{
    Files::TemporaryFolder dir;
    Settings settings(dir.filePath("koboldrc"));
    EQUAL(settings.parentalRules().keywords, ParentalRules::defaultKeywords());
    CHECK(!settings.parentalRules().enabled);

    ParentalRules rules = defaultRules();
    rules.ageLimit = 16;
    rules.keywords = {"hentai"};
    settings.setParentalRules(rules);
    EQUAL(settings.parentalRules().ageLimit, 16);
    EQUAL(settings.parentalRules().keywords, StringList{"hentai"});

    // An empty list stays empty: the genre rule is off.
    rules.keywords.clear();
    settings.setParentalRules(rules);
    CHECK(settings.parentalRules().keywords.empty());
}

TEST_MAIN
