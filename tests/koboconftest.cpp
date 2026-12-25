// SPDX-License-Identifier: MIT

#include "koboconf.h"
#include "base/containers.h"
#include "base/files.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>

using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
// Shape of a real file: several sections, CRLF line endings, a blank line between sections.
const std::string RealConf = "[ApplicationPreferences]\r\n"
                            "AutoColorMode=false\r\n"
                            "\r\n"
                            "[OneStoreServices]\r\n"
                            "account_page=https://secure.kobobooks.com/profile\r\n"
                            "api_endpoint=https://storeapi.kobo.com\r\n"
                            "image_host=//cdn.kobo.com/book-images/\r\n"
                            "\r\n"
                            "[PowerOptions]\r\n"
                            "AutoOffMinutes=60\r\n";

}

TEST(readsTheEndpoint)
{
    EQUAL(KoboConf::apiEndpoint(RealConf), "https://storeapi.kobo.com");
    EQUAL(KoboConf::apiEndpoint("[Other]\napi_endpoint=x\n"), std::nullopt);
    EQUAL(KoboConf::apiEndpoint(std::string()), std::nullopt);
    EQUAL(KoboConf::apiEndpoint("[OneStoreServices]\n  api_endpoint = http://a/kobo/k \n"), "http://a/kobo/k");
}

// KAC 2: only the api_endpoint line changes.
TEST(changesOnlyTheLine)
{
    const std::string changed = KoboConf::withApiEndpoint(RealConf, "https://komga.test/kobo/KEY");
    std::string expected = RealConf;
    expected = Text::replaced(expected, "api_endpoint=https://storeapi.kobo.com", "api_endpoint=https://komga.test/kobo/KEY");
    EQUAL(changed, expected);
    EQUAL(KoboConf::apiEndpoint(changed), "https://komga.test/kobo/KEY");
}

// KAC 3: no section.
TEST(appendsTheSection)
{
    EQUAL(KoboConf::withApiEndpoint("[PowerOptions]\nAutoOffMinutes=60\n", "u"),
             std::string("[PowerOptions]\nAutoOffMinutes=60\n[OneStoreServices]\napi_endpoint=u\n"));
    EQUAL(KoboConf::withApiEndpoint("[PowerOptions]\r\nA=1", "u"),
             std::string("[PowerOptions]\r\nA=1\r\n[OneStoreServices]\r\napi_endpoint=u\r\n"));
}

TEST(addsTheLineToTheSection)
{
    EQUAL(KoboConf::withApiEndpoint("[OneStoreServices]\nimage_host=h\n\n[PowerOptions]\nA=1\n", "u"),
             std::string("[OneStoreServices]\nimage_host=h\napi_endpoint=u\n\n[PowerOptions]\nA=1\n"));
    EQUAL(KoboConf::withApiEndpoint("[OneStoreServices]", "u"), std::string("[OneStoreServices]\napi_endpoint=u\n"));
}

TEST(ignoresSimilarKeys)
{
    const std::string content = "[OneStoreServices]\napi_endpoint_v2=x\n";
    EQUAL(KoboConf::apiEndpoint(content), std::nullopt);
    EQUAL(KoboConf::withApiEndpoint(content, "u"), std::string("[OneStoreServices]\napi_endpoint_v2=x\napi_endpoint=u\n"));
}

// KAC 2: the original copy is made once and never overwritten.
TEST(writesAndKeepsTheOriginal)
{
    Files::TemporaryFolder root;
    writeFile(KoboConf::filePath(root.path()), RealConf);

    const KoboConf::ReadResult first = KoboConf::read(root.path());
    CHECK(first.ok);
    std::string error;
    CHECK(KoboConf::write(root.path(), KoboConf::withApiEndpoint(first.content, "a"), &error));
    CHECK(KoboConf::write(root.path(), KoboConf::withApiEndpoint(first.content, "b"), &error));

    EQUAL(readFile(KoboConf::originalCopyPath(root.path())), RealConf);
    EQUAL(KoboConf::apiEndpoint(readFile(KoboConf::filePath(root.path()))), "b");
}

TEST(sideloadedModeIsOffWhenAbsent)
{
    CHECK(!KoboConf::sideloadedMode(RealConf));
    CHECK(!KoboConf::sideloadedMode(std::string()));
}

TEST(turnsSideloadedModeOnInItsSection)
{
    const std::string on = KoboConf::withSideloadedMode(RealConf, true);
    CHECK(KoboConf::sideloadedMode(on));
    EQUAL(on, std::string("[ApplicationPreferences]\r\n"
                            "AutoColorMode=false\r\n"
                            "SideloadedMode=true\r\n"
                            "\r\n"
                            "[OneStoreServices]\r\n"
                            "account_page=https://secure.kobobooks.com/profile\r\n"
                            "api_endpoint=https://storeapi.kobo.com\r\n"
                            "image_host=//cdn.kobo.com/book-images/\r\n"
                            "\r\n"
                            "[PowerOptions]\r\n"
                            "AutoOffMinutes=60\r\n"));
    // The endpoint is untouched.
    EQUAL(KoboConf::apiEndpoint(on), "https://storeapi.kobo.com");
}

TEST(turnsSideloadedModeOffAndKeepsEverythingElse)
{
    const std::string on = KoboConf::withSideloadedMode(RealConf, true);
    const std::string off = KoboConf::withSideloadedMode(on, false);
    CHECK(!KoboConf::sideloadedMode(off));
    EQUAL(off, Text::replaced(on, "SideloadedMode=true", "SideloadedMode=false"));
}

TEST(createsThePreferencesSectionForSideloadedMode)
{
    const std::string on = KoboConf::withSideloadedMode("[OneStoreServices]\r\napi_endpoint=x\r\n", true);
    CHECK(KoboConf::sideloadedMode(on));
    EQUAL(KoboConf::apiEndpoint(on), "x");
}

TEST(missingFileIsAnError)
{
    Files::TemporaryFolder root;
    const KoboConf::ReadResult result = KoboConf::read(root.path());
    CHECK(!result.ok);
    CHECK(contains(result.errorString, "not found"));
}

TEST_MAIN
