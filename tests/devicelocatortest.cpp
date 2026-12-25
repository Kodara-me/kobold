// SPDX-License-Identifier: MIT

#include "devicelocator.h"
#include "base/containers.h"
#include "base/files.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>

using namespace Kobold;
using namespace Kobold::Testing;

static std::string makeKobo(const Files::TemporaryFolder &dir, const std::string &name)
{
    const std::string root = dir.filePath(name);
    Files::createFolders(root + "/.kobo");
    writeFile(root + "/.kobo/KoboReader.sqlite");
    return root;
}

TEST(recognizesKoboRoot)
{
    Files::TemporaryFolder dir;
    const std::string kobo = makeKobo(dir, "KOBOeReader");
    Files::createFolders(dir.filePath("usbstick/.kobo"));
    CHECK(DeviceLocator::isKoboRoot(kobo));
    CHECK(!DeviceLocator::isKoboRoot(dir.filePath("usbstick")));
    CHECK(!DeviceLocator::isKoboRoot(dir.filePath("missing")));
    CHECK(!DeviceLocator::isKoboRoot(std::string()));
}

TEST(explicitPath)
{
    Files::TemporaryFolder dir;
    const std::string kobo = makeKobo(dir, "KOBOeReader");

    const DeviceLocator::Result found = DeviceLocator::fromPath(kobo + '/');
    CHECK(found.found());
    EQUAL(found.mountPoint, Files::canonical(kobo));

    const DeviceLocator::Result invalid = DeviceLocator::fromPath(dir.path());
    EQUAL(invalid.status, DeviceLocator::Result::Status::NotFound);
    CHECK(contains(invalid.errorString, "not a Kobo"));
}

TEST(singleCandidateIsFound)
{
    Files::TemporaryFolder dir;
    const std::string kobo = makeKobo(dir, "KOBOeReader");
    Files::createFolders(dir.filePath("usbstick"));

    const DeviceLocator::Result result = DeviceLocator::fromCandidates(DeviceLocator::directoryCandidates(dir.path()));
    CHECK(result.found());
    EQUAL(result.mountPoint, Files::canonical(kobo));
}

TEST(duplicatesAreMerged)
{
    Files::TemporaryFolder dir;
    const std::string kobo = makeKobo(dir, "KOBOeReader");
    std::filesystem::create_directory_symlink(kobo, dir.filePath("alias"));

    const DeviceLocator::Result result = DeviceLocator::fromCandidates({kobo, kobo + '/', dir.filePath("alias")});
    CHECK(result.found());
    EQUAL(result.candidates.size(), 1);
}

TEST(noCandidateIsNotFound)
{
    Files::TemporaryFolder dir;
    Files::createFolders(dir.filePath("usbstick"));
    const DeviceLocator::Result result = DeviceLocator::fromCandidates(DeviceLocator::directoryCandidates(dir.path()));
    EQUAL(result.status, DeviceLocator::Result::Status::NotFound);
    CHECK(contains(result.errorString, "--device"));
}

TEST(severalCandidatesAreAmbiguous)
{
    Files::TemporaryFolder dir;
    makeKobo(dir, "KOBOeReader");
    makeKobo(dir, "KOBOeReader1");

    const DeviceLocator::Result result = DeviceLocator::fromCandidates(DeviceLocator::directoryCandidates(dir.path()));
    EQUAL(result.status, DeviceLocator::Result::Status::Ambiguous);
    EQUAL(result.candidates.size(), 2);
    CHECK(result.mountPoint.empty());
    CHECK(contains(result.errorString, "--device"));
}

TEST(missingMediaRootHasNoCandidates)
{
    CHECK(DeviceLocator::directoryCandidates("/nonexistent/kobold-test").empty());
}

TEST_MAIN
