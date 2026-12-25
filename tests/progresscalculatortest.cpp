// SPDX-License-Identifier: MIT

#include "progresscalculator.h"
#include "support/check.h"

#include "testbooks.h"

using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
const DateTime KoboRead = DateTime::fromIso("2026-10-16T12:00:00Z");

KoboReadingState koboState(int readStatus, int percent, const DateTime &lastRead = KoboRead)
{
    KoboReadingState state;
    state.path = "kobold/A - T.kepub.epub";
    state.readStatus = readStatus;
    state.percentRead = percent;
    state.lastRead = lastRead;
    return state;
}

KomgaBook komgaBook(int pages, std::optional<KomgaReadProgress> progress = std::nullopt)
{
    KomgaBook book = makeBook("A", "A", "T");
    book.pagesCount = pages;
    book.readProgress = progress;
    return book;
}

KomgaReadProgress komgaProgress(int page, bool completed, const DateTime &readDate)
{
    return KomgaReadProgress{page, completed, readDate, readDate};
}
}

// AC 15
TEST(finishedMarksCompleted)
{
    const auto update = computeProgressUpdate(koboState(2, 100), komgaBook(200));
    EQUAL(update, ReadProgressUpdate({std::nullopt, true}));
}

// AC 16
TEST(halfOfTwoHundredIsPageOneHundred)
{
    const auto update = computeProgressUpdate(koboState(1, 50), komgaBook(200));
    EQUAL(update, ReadProgressUpdate({100, std::nullopt}));
}

TEST(pageIsClampedToValidRange)
{
    EQUAL(computeProgressUpdate(koboState(1, 0), komgaBook(200))->page, 1);
    EQUAL(computeProgressUpdate(koboState(1, 150), komgaBook(200))->page, 200);
}

TEST(unreadSendsNothing)
{
    CHECK(!computeProgressUpdate(koboState(0, 0), komgaBook(200)));
}

TEST(unknownPageCountSendsNothing)
{
    CHECK(!computeProgressUpdate(koboState(1, 50), komgaBook(0)));
}

// AC 17
TEST(komgaFurtherAlongSendsNothing)
{
    const auto progress = komgaProgress(150, false, KoboRead.plusDays(-1));
    CHECK(!computeProgressUpdate(koboState(1, 50), komgaBook(200, progress)));
}

// AC 17
TEST(komgaMoreRecentSendsNothing)
{
    const auto progress = komgaProgress(10, false, DateTime::fromMilliseconds(KoboRead.milliseconds() + 60000));
    CHECK(!computeProgressUpdate(koboState(1, 50), komgaBook(200, progress)));
    CHECK(!computeProgressUpdate(koboState(2, 100), komgaBook(200, progress)));
}

TEST(komgaCompletedSendsNothing)
{
    const auto progress = komgaProgress(200, true, KoboRead.plusDays(-1));
    CHECK(!computeProgressUpdate(koboState(2, 100), komgaBook(200, progress)));
    CHECK(!computeProgressUpdate(koboState(1, 10), komgaBook(200, progress)));
}

TEST(olderKomgaProgressIsAdvanced)
{
    const auto progress = komgaProgress(40, false, KoboRead.plusDays(-1));
    EQUAL(computeProgressUpdate(koboState(1, 50), komgaBook(200, progress)), ReadProgressUpdate({100, std::nullopt}));
    EQUAL(computeProgressUpdate(koboState(2, 100), komgaBook(200, progress)), ReadProgressUpdate({std::nullopt, true}));
}

TEST(missingKoboDateDefersToKomga)
{
    const auto progress = komgaProgress(10, false, KoboRead);
    CHECK(!computeProgressUpdate(koboState(1, 50, DateTime()), komgaBook(200, progress)));
    CHECK(computeProgressUpdate(koboState(1, 50, DateTime()), komgaBook(200)));
}

TEST_MAIN
