// SPDX-License-Identifier: MIT

#include "deviceidentity.h"
#include "base/containers.h"
#include "base/files.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>
#include "settings.h"

using namespace Kobold;
using namespace Kobold::Testing;
using namespace std::chrono_literals;

// CAC 1: the two devices of the reference setup.
TEST(parsesRealVersionLines)
{
    const struct {
        const char *label;
        std::string line;
        std::string serial;
        int productId;
        std::string model;
        std::string profile;
    } rows[] = {
        {"Clara 2E", "N00000A000386,4.1.15,4.38.23828,4.1.15,4.1.15,00000000-0000-0000-0000-000000000386\n", "N00000A000386", 386, "Clara 2E", "KoC"},
        {"Elipsa 2E", "N00000A000389,4.9.77,4.38.23828,4.9.77,4.9.77,00000000-0000-0000-0000-000000000389", "N00000A000389", 389, "Elipsa 2E", "KoE"},
    };
    for (const auto &[label, line, serial, productId, model, profile] : rows) {
        currentCase() = label;
        const DeviceIdentity identity = DeviceIdentity::parse(line);
        CHECK(identity.ok);
        EQUAL(identity.serial, serial);
        EQUAL(identity.productId, productId);
        EQUAL(koboModel(productId)->name, model);

        const ComicProfileChoice choice = chooseComicProfile(identity, std::string());
        EQUAL(choice.profile, profile);
        EQUAL(choice.source, "model");
    }
}

TEST(readsVersionFile)
{
    Files::TemporaryFolder dir;
    CHECK(Files::createFolders(dir.filePath(".kobo")));
    writeFile(dir.filePath(".kobo/version"), "N1,1,2,3,4,00000000-0000-0000-0000-000000000386\n");
    EQUAL(DeviceIdentity::read(dir.path()).productId, 386);

    CHECK(!DeviceIdentity::read(dir.filePath("missing")).ok);
}

TEST(malformedLines)
{
    CHECK(!DeviceIdentity::parse(std::string()).ok);
    CHECK(!DeviceIdentity::parse("N1,1,2").ok);
    const DeviceIdentity noId = DeviceIdentity::parse("N1,1,2,3,4,garbage");
    CHECK(noId.ok);
    EQUAL(noId.productId, 0);
}

// CAC 4, 5
TEST(unknownModelNeedsOverride)
{
    const DeviceIdentity identity = DeviceIdentity::parse("N9,1,2,3,4,00000000-0000-0000-0000-000000000999");
    CHECK(!koboModel(999));
    CHECK(chooseComicProfile(identity, std::string()).profile.empty());

    const ComicProfileChoice overridden = chooseComicProfile(identity, "KoL");
    EQUAL(overridden.profile, "KoL");
    EQUAL(overridden.source, "override");
}

TEST(everyModelProfileIsAKnownKccProfile)
{
    for (int id = 300; id < 1000; ++id) {
        if (const auto model = koboModel(id)) {
            CHECK_WITH(contains(kccKoboProfiles(), model->kccProfile), model->name);
        }
    }
}

TEST(overrideIsStoredPerDevice)
{
    Files::TemporaryFolder dir;
    Settings settings(dir.filePath("koboldrc"));
    CHECK(settings.comicProfileOverride("N1").empty());
    settings.setComicProfileOverride("N1", "KoL");
    EQUAL(settings.comicProfileOverride("N1"), "KoL");
    CHECK(settings.comicProfileOverride("N2").empty());
    settings.clearComicProfileOverride("N1");
    CHECK(settings.comicProfileOverride("N1").empty());
    EQUAL(settings.comicConversionTimeout(), 1800s);
}

TEST_MAIN
