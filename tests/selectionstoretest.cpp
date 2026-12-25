// SPDX-License-Identifier: MIT

#include "selectionstore.h"
#include "base/containers.h"
#include "base/files.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>
#include <vector>

using namespace Kobold;
using namespace Kobold::Testing;

TEST(missingFileIsEmptySelection)
{
    Files::TemporaryFolder dir;
    SelectionStore store(dir.filePath("selection.json"));
    CHECK(store.load());
    CHECK(store.bookIds().empty());
}

TEST(roundTrip)
{
    Files::TemporaryFolder dir;
    const std::string path = dir.filePath("nested/selection.json");

    SelectionStore store(path);
    CHECK(store.load());
    CHECK(store.add("B2"));
    CHECK(store.add("A1"));
    CHECK(store.save());

    SelectionStore reloaded(path);
    CHECK(reloaded.load());
    EQUAL(reloaded.bookIds(), StringList({"A1", "B2"}));
    CHECK(contains(reloaded, "A1"));
}

TEST(addAndRemoveReportChanges)
{
    Files::TemporaryFolder dir;
    SelectionStore store(dir.filePath("selection.json"));
    CHECK(store.load());
    CHECK(store.add("A1"));
    CHECK(!store.add("A1"));
    CHECK(!store.add(std::string()));
    CHECK(store.remove("A1"));
    CHECK(!store.remove("A1"));
    CHECK(store.bookIds().empty());
}

TEST(duplicatesInFileAreIgnored)
{
    Files::TemporaryFolder dir;
    const std::string path = dir.filePath("selection.json");
    writeFile(path, R"({"version": 1, "books": ["B", "A", "B"]})");

    SelectionStore store(path);
    CHECK(store.load());
    EQUAL(store.bookIds(), StringList({"A", "B"}));
}

// SPEC-SELECTION SAC 11
TEST(versionOneIsReadAndRewrittenAsVersionTwo)
{
    Files::TemporaryFolder dir;
    const std::string path = dir.filePath("selection.json");
    writeFile(path, R"({"version": 1, "books": ["A"]})");

    SelectionStore store(path);
    CHECK(store.load());
    EQUAL(store.bookIds(), StringList({"A"}));
    CHECK(!store.hasFollowedGroups());
    CHECK(store.followSeries("S1", std::string()));
    CHECK(store.save());
    CHECK(contains(readFile(path), R"("version": 2)"));
}

TEST(followedGroupsRoundTrip)
{
    Files::TemporaryFolder dir;
    const std::string path = dir.filePath("selection.json");
    SelectionStore store(path);
    CHECK(store.load());
    CHECK(store.followSeries("S2", std::string()));
    CHECK(store.followSeries("S1", "1-10"));
    CHECK(!store.followSeries("S1", "1-10"));
    CHECK(store.followSeries("S1", "5"));
    CHECK(store.followCollection("C1"));
    CHECK(!store.followCollection("C1"));
    CHECK(store.followReadList("R1"));
    CHECK(store.save());

    SelectionStore reloaded(path);
    CHECK(reloaded.load());
    EQUAL(reloaded.followedSeries(), std::vector<FollowedSeries>({{"S1", "5"}, {"S2", std::string()}}));
    EQUAL(reloaded.followedCollections(), StringList({"C1"}));
    EQUAL(reloaded.followedReadLists(), StringList({"R1"}));
    CHECK(reloaded.hasFollowedGroups());

    CHECK(reloaded.unfollowSeries("S1"));
    CHECK(!reloaded.unfollowSeries("S1"));
    CHECK(reloaded.unfollowCollection("C1"));
    CHECK(reloaded.unfollowReadList("R1"));
    EQUAL(reloaded.followedSeries().size(), 1);
    CHECK(!contains(readFile(path), R"("volumes": "")"));
}

TEST(invalidFileIsAnErrorAndNotOverwritten)
{
    const struct {
        const char *label;
        std::string content;
    } rows[] = {
        {"not json", std::string("{oops")},
        {"array", std::string("[]")},
        {"wrong version", std::string(R"({"version": 3, "books": []})")},
        {"books not array", std::string(R"({"version": 1, "books": "A"})")},
        {"non-string id", std::string(R"({"version": 1, "books": [1]})")},
        {"empty id", std::string(R"({"version": 1, "books": [""]})")},
        {"series without id", std::string(R"({"version": 2, "books": [], "series": [{"volumes": "1"}]})")},
        {"bad volumes", std::string(R"({"version": 2, "books": [], "series": [{"id": "S", "volumes": "3-1"}]})")},
        {"collections not array", std::string(R"({"version": 2, "books": [], "collections": "C"})")},
        {"readlist without id", std::string(R"({"version": 2, "books": [], "readlists": [{}]})")},
    };
    for (const auto &[label, content] : rows) {
        currentCase() = label;
        Files::TemporaryFolder dir;
        const std::string path = dir.filePath("selection.json");
        writeFile(path, content);

        SelectionStore store(path);
        CHECK(!store.load());
        CHECK(!store.errorString().empty());
        store.add("A1");
        CHECK(!store.save());
        EQUAL(readFile(path), content);
    }
}

TEST_MAIN
