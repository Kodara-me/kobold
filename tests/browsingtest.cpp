// SPDX-License-Identifier: MIT

#include "browsing.h"
#include "support/check.h"

#include <string>
#include <vector>

using namespace Kobold;
using namespace Kobold::Testing;
using namespace Kobold::Browsing;

namespace
{
KomgaSeries series(const std::string &id, const std::string &title, const std::string &libraryId = "L1")
{
    return KomgaSeries{id, libraryId, title, 1, std::string(), -1, {}};
}

KomgaBook book(const std::string &id, const std::string &title, double numberSort = 0)
{
    KomgaBook result;
    result.id = id;
    result.title = title;
    result.numberSort = numberSort;
    return result;
}

StringList ids(const auto &items)
{
    StringList result;
    for (const auto &item : items) {
        result.push_back(item.id);
    }
    return result;
}
}

// LAC 2, 3
TEST(resolvesByIdOrNameIgnoringCase)
{
    const std::vector<KomgaSeries> all{series("S1", "Lanterns"), series("S2", "Other")};

    auto byName = resolveSeries(all, "lanterns");
    EQUAL(byName.status, Resolution<KomgaSeries>::Status::Found);
    EQUAL(byName.matches.front().id, "S1");

    auto byId = resolveSeries(all, "S2");
    EQUAL(byId.status, Resolution<KomgaSeries>::Status::Found);
    EQUAL(byId.matches.front().title, "Other");

    EQUAL(resolveSeries(all, "  LANTERNS ").status, Resolution<KomgaSeries>::Status::Found);
}

// LAC 5
TEST(unknownIsNotFound)
{
    const std::vector<KomgaSeries> all{series("S1", "Lanterns")};
    EQUAL(resolveSeries(all, "Lant").status, Resolution<KomgaSeries>::Status::NotFound);
    EQUAL(resolveSeries({}, "x").status, Resolution<KomgaSeries>::Status::NotFound);
}

// LAC 6, 14
TEST(sameNameIsAmbiguous)
{
    const std::vector<KomgaSeries> all{series("S1", "Lanterns", "L1"),
                                 series("S2", "LANTERNS", "L2")};
    const auto result = resolveSeries(all, "lanterns");
    EQUAL(result.status, Resolution<KomgaSeries>::Status::Ambiguous);
    EQUAL(ids(result.matches), StringList({"S1", "S2"}));
}

TEST(idWinsOverName)
{
    const std::vector<KomgaSeries> all{series("S1", "S2"), series("S2", "Other")};
    EQUAL(resolveSeries(all, "S2").matches.front().title, "Other");
}

TEST(otherKinds)
{
    EQUAL(resolveLibrary({KomgaLibrary{"L1", "Mangas"}}, "mangas").status,
             Resolution<KomgaLibrary>::Status::Found);
    EQUAL(resolveCollection({KomgaCollection{"C1", "Best", false, {}}}, "best").status,
             Resolution<KomgaCollection>::Status::Found);
    EQUAL(resolveReadList({KomgaReadList{"R1", "Kobo", false, {}}}, "KOBO").status,
             Resolution<KomgaReadList>::Status::Found);
}

TEST(namesSortIgnoringCase)
{
    const auto sorted = sortedByName(std::vector<KomgaSeries>{series("1", "beta"),
                                                        series("2", "Alpha"),
                                                        series("3", "Gamma")},
                                     &KomgaSeries::title);
    EQUAL(ids(sorted), StringList({"2", "1", "3"}));
}

// LAC 2
TEST(seriesBooksByNumber)
{
    const auto sorted = sortSeriesBooks({book("10", "tome 10", 10),
                                         book("2", "tome 2", 2),
                                         book("1", "tome 1", 1)});
    EQUAL(ids(sorted), StringList({"1", "2", "10"}));
}

// LAC 8
TEST(collectionOrder)
{
    const std::vector<KomgaSeries> all{series("A", "Alpha"),
                                 series("B", "Beta"),
                                 series("C", "Charlie")};
    const KomgaCollection ordered{"C1", "x", true, {"C", "A"}};
    EQUAL(ids(orderCollectionSeries(ordered, all)), StringList({"C", "A", "B"}));

    const KomgaCollection unordered{"C1", "x", false, {"C", "A"}};
    EQUAL(ids(orderCollectionSeries(unordered, all)), StringList({"A", "B", "C"}));
}

// LAC 9
TEST(readListOrder)
{
    const std::vector<KomgaBook> all{book("1", "a"),
                               book("2", "b"),
                               book("3", "c")};
    const KomgaReadList ordered{"R", "x", true, {"3", "1", "2"}};
    EQUAL(ids(orderReadListBooks(ordered, all)), StringList({"3", "1", "2"}));

    const KomgaReadList unordered{"R", "x", false, {"3", "1", "2"}};
    EQUAL(ids(orderReadListBooks(unordered, all)), StringList({"1", "2", "3"}));
}

TEST_MAIN
