// SPDX-License-Identifier: MIT

#include "deviceidentity.h"
#include "base/containers.h"
#include "base/files.h"
#include "support/check.h"

#include <string>
#include "selectionstore.h"
#include "settings.h"

using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
DeviceIdentity identity(const std::string &serial, int productId)
{
    DeviceIdentity result;
    result.ok = true;
    result.serial = serial;
    result.productId = productId;
    return result;
}
}

Files::TemporaryFolder m_dir;

Settings settings()
{
    return Settings(m_dir.filePath("koboldrc"));
}

SETUP
{
    Files::remove(m_dir.filePath("koboldrc"));
}

// DAC 1
TEST(registersWithModelNames)
{
    Settings config = settings();
    const KnownKobo clara = config.registerKobo(identity("N00000A000386", 386));
    const KnownKobo elipsa = config.registerKobo(identity("N00000A000389", 389));
    const KnownKobo unknown = config.registerKobo(identity("N999", 999));
    EQUAL(clara.name, "Clara 2E");
    EQUAL(elipsa.name, "Elipsa 2E");
    EQUAL(unknown.name, "Kobo N999");
    EQUAL(elipsa.productId, 389);
    CHECK(elipsa.lastSeen.isValid());

    EQUAL(config.knownKobos().size(), 3);
    EQUAL(config.knownKobos().front().name, "Clara 2E");
}

TEST(sameModelGetsASuffix)
{
    Settings config = settings();
    config.registerKobo(identity("A", 386));
    EQUAL(config.registerKobo(identity("B", 386)).name, "Clara 2E (2)");
    EQUAL(config.registerKobo(identity("C", 386)).name, "Clara 2E (3)");
}

TEST(registeringAgainKeepsTheName)
{
    Settings config = settings();
    config.registerKobo(identity("A", 386));
    std::string error;
    CHECK(config.renameKobo("A", "Bedside", &error));
    const DateTime later = DateTime::now().plusDays(1);
    const KnownKobo again = config.registerKobo(identity("A", 386), later);
    EQUAL(again.name, "Bedside");
    EQUAL(again.lastSeen.toIso(), later.toIso());
}

// DAC 2
TEST(renameRules)
{
    Settings config = settings();
    config.registerKobo(identity("CLARA", 386));
    config.registerKobo(identity("ELIPSA", 389));
    std::string error;
    CHECK(config.renameKobo("ELIPSA", "Liseuse", &error));
    EQUAL(config.findKobo("liseuse")->serial, "ELIPSA");
    EQUAL(config.findKobo("CLARA")->name, "Clara 2E");

    CHECK(!config.renameKobo("CLARA", "LISEUSE", &error));
    CHECK(contains(error, "already used"));
    CHECK(!config.renameKobo("CLARA", "  ", &error));
    CHECK(!config.renameKobo("CLARA", "a/b", &error));
    CHECK(!config.renameKobo("NOPE", "x", &error));
    CHECK(config.renameKobo("ELIPSA", "liseuse", &error));
    CHECK(!config.findKobo("unknown"));
}

TEST(comicOverrideAloneIsNotAKnownKobo)
{
    Settings config = settings();
    config.setComicProfileOverride("X", "KoL");
    CHECK(config.knownKobos().empty());
}

// DAC 5
TEST(sharedSelectionSeedsNewKobos)
{
    const std::string data = (Files::dataFolder() + "/kobold");
    Files::removeAll(data);
    CHECK(Files::createFolders(data));
    {
        SelectionStore shared(SelectionStore::defaultFilePath());
        CHECK(shared.load());
        shared.add("BOOK");
        CHECK(shared.save());
    }

    const std::string clara = SelectionStore::koboFilePath("CLARA");
    SelectionStore claraSelection(clara);
    CHECK(claraSelection.load());
    EQUAL(claraSelection.bookIds(), StringList({"BOOK"}));
    claraSelection.add("OTHER");
    CHECK(claraSelection.save());

    // Later changes are per Kobo; the shared file stays as it was.
    SelectionStore elipsa(SelectionStore::koboFilePath("ELIPSA"));
    CHECK(elipsa.load());
    EQUAL(elipsa.bookIds(), StringList({"BOOK"}));
    SelectionStore shared(SelectionStore::defaultFilePath());
    CHECK(shared.load());
    EQUAL(shared.bookIds(), StringList({"BOOK"}));
    SelectionStore claraAgain(SelectionStore::koboFilePath("CLARA"));
    CHECK(claraAgain.load());
    EQUAL(claraAgain.bookIds().size(), 2);

    Files::removeAll(data);
}

TEST_MAIN
