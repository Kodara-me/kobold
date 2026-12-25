// SPDX-License-Identifier: MIT

#include "manifest.h"
#include "base/files.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>

using namespace Kobold;
using namespace Kobold::Testing;

static void writeManifest(const std::string &root, const std::string &content)
{
    writeFile(Files::joined(root, Manifest::relativeFilePath()), content);
}

static ManifestEntry sampleEntry(const std::string &id, const std::string &path)
{
    ManifestEntry entry;
    entry.komgaBookId = id;
    entry.path = path;
    entry.sourceMediaType = "application/epub+zip";
    entry.komgaFileHash = "hash-" + id;
    entry.komgaFileLastModified = DateTime::fromIso("2026-09-01T10:00:00.123Z");
    entry.komgaSizeBytes = 1234567;
    entry.outputSizeBytes = 1300000;
    entry.syncedAt = DateTime::fromIso("2026-10-16T14:00:00Z");
    return entry;
}

// A Kobo unplugged while the manifest was written can leave an empty file: it loads as an
// empty manifest, marked so that the sync takes the books back.
TEST(emptyFileIsALostManifest)
{
    Files::TemporaryFolder dir;
    Files::createFolders(dir.filePath(".kobold"));
    writeFile(dir.filePath(Manifest::relativeFilePath()));
    Manifest manifest(dir.path());
    CHECK(manifest.load());
    CHECK(manifest.wasEmpty());
    CHECK(manifest.entries().empty());
    CHECK(manifest.save());
    Manifest saved(dir.path());
    CHECK(saved.load());
    CHECK(!saved.wasEmpty());
}

TEST(missingFileIsEmptyManifest)
{
    Files::TemporaryFolder dir;
    Manifest manifest(dir.path());
    CHECK(manifest.load());
    CHECK(manifest.entries().empty());
    CHECK(manifest.komgaUrl().empty());
}

TEST(roundTrip)
{
    Files::TemporaryFolder dir;
    Manifest manifest(dir.path());
    CHECK(manifest.load());
    manifest.setKomgaUrl("https://comics.example");
    manifest.upsert(sampleEntry("A", "kobold/A - A.kepub.epub"));
    manifest.upsert(sampleEntry("B", "kobold/B - B.pdf"));
    CHECK_WITH(manifest.save(), manifest.errorString());
    CHECK(Files::exists(dir.filePath(".kobold/manifest.json")));

    Manifest reloaded(dir.path());
    CHECK_WITH(reloaded.load(), reloaded.errorString());
    EQUAL(reloaded.komgaUrl(), "https://comics.example");
    EQUAL(reloaded.entries(), manifest.entries());
}

TEST(upsertReplacesAndRemoveDeletes)
{
    Files::TemporaryFolder dir;
    Manifest manifest(dir.path());
    CHECK(manifest.load());
    manifest.upsert(sampleEntry("A", "kobold/a.pdf"));
    manifest.upsert(sampleEntry("A", "kobold/b.pdf"));
    EQUAL(manifest.entries().size(), 1);
    EQUAL(manifest.findByBookId("A")->path, "kobold/b.pdf");
    CHECK(manifest.remove("A"));
    CHECK(!manifest.remove("A"));
    EQUAL(manifest.findByBookId("A"), nullptr);
}

TEST(invalidFileIsAnErrorAndNotOverwritten)
{
    const struct {
        const char *label;
        std::string content;
    } rows[] = {
        {"not json", std::string("garbage")},
        {"wrong version", std::string(R"({"version": 9, "books": []})")},
        {"books missing", std::string(R"({"version": 1})")},
        {"missing id", std::string(R"({"version": 1, "books": [{"path": "kobold/a.pdf"}]})")},
        {"absolute path", std::string(R"({"version": 1, "books": [{"komgaBookId": "A", "path": "/etc/passwd"}]})")},
        {"parent path", std::string(R"({"version": 1, "books": [{"komgaBookId": "A", "path": "kobold/../../x"}]})")},
        {"duplicate id", std::string(
        R"({"version": 1, "books": [{"komgaBookId": "A", "path": "kobold/a.pdf"}, {"komgaBookId": "A", "path": "kobold/b.pdf"}]})")},
        {"duplicate path", std::string(
        R"({"version": 1, "books": [{"komgaBookId": "A", "path": "kobold/a.pdf"}, {"komgaBookId": "B", "path": "kobold/A.pdf"}]})")},
    };
    for (const auto &[label, content] : rows) {
        currentCase() = label;
        Files::TemporaryFolder dir;
        writeManifest(dir.path(), content);

        Manifest manifest(dir.path());
        CHECK(!manifest.load());
        CHECK(!manifest.errorString().empty());
        CHECK(!manifest.save());

        EQUAL(readFile(manifest.filePath()), content);
    }
}

TEST(komgaUrlComparison)
{
    const struct {
        const char *label;
        std::string a;
        std::string b;
        bool same;
    } rows[] = {
        {"identical", "https://comics.example", "https://comics.example", true},
        {"trailing slash", "https://comics.example/", "https://comics.example", true},
        {"host case", "https://Comics.Example", "https://comics.example", true},
        {"other host", "https://books.example", "https://comics.example", false},
        {"other scheme", "http://comics.example", "https://comics.example", false},
        {"sub path", "https://example/komga", "https://example", false},
    };
    for (const auto &[label, a, b, same] : rows) {
        currentCase() = label;
        EQUAL(isSameKomgaUrl(a, b), same);
    }
}

TEST_MAIN
