// SPDX-License-Identifier: MIT

#include "settings.h"
#include "base/containers.h"
#include "base/files.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>

using namespace Kobold;
using namespace Kobold::Testing;
using namespace std::chrono_literals;

static std::string openConfig(const Files::TemporaryFolder &dir)
{
    return dir.filePath("koboldrc");
}

TEST(defaults)
{
    Files::TemporaryFolder dir;
    Settings settings(openConfig(dir));
    EQUAL(settings.komgaUrl(), Url::parse("http://localhost:25600"));
    EQUAL(settings.booksFolder(), "kobold");
    EQUAL(settings.conversionTimeout(), 300s);
}

TEST(validUrls)
{
    const struct {
        const char *label;
        std::string input;
        std::string stored;
    } rows[] = {
        {"https", "https://comics.example", "https://comics.example"},
        {"trailing slash", "https://comics.example/", "https://comics.example"},
        {"case", "HTTPS://Comics.Example", "https://comics.example"},
        {"port and path", "http://nas.local:25600/komga/", "http://nas.local:25600/komga"},
        {"whitespace", "  https://comics.example  ", "https://comics.example"},
    };
    for (const auto &[label, input, stored] : rows) {
        currentCase() = label;
        Files::TemporaryFolder dir;
        Settings settings(openConfig(dir));
        std::string errorString;
        CHECK_WITH(settings.setKomgaUrl(input, &errorString), errorString);
        EQUAL(settings.komgaUrl().toString(), stored);
    }
}

TEST(invalidUrls)
{
    const struct {
        const char *label;
        std::string input;
    } rows[] = {
        {"empty", std::string()},
        {"no scheme", "comics.example"},
        {"ftp", "ftp://comics.example"},
        {"no host", "https://"},
        {"credentials", "https://user:pass@comics.example"},
        {"query", "https://comics.example/?a=b"},
        {"fragment", "https://comics.example/#x"},
    };
    for (const auto &[label, input] : rows) {
        currentCase() = label;
        Files::TemporaryFolder dir;
        Settings settings(openConfig(dir));
        std::string errorString;
        CHECK(!settings.setKomgaUrl(input, &errorString));
        CHECK(!errorString.empty());
        EQUAL(settings.komgaUrl(), Url::parse(Settings::DefaultKomgaUrl));
    }
}

TEST(urlIsPersisted)
{
    Files::TemporaryFolder dir;
    {
        Settings settings(openConfig(dir));
        std::string errorString;
        CHECK(settings.setKomgaUrl("https://books.example", &errorString));
        CHECK(settings.sync());
    }

    const std::string content = readFile(dir.filePath("koboldrc"));
    CHECK(contains(content, "[Komga]"));
    CHECK(contains(content, "Url=https://books.example"));
    CHECK(!contains(content, "ApiKey"));

    Settings reloaded(dir.filePath("koboldrc"));
    EQUAL(reloaded.komgaUrl(), Url::parse("https://books.example"));
}

TEST(invalidTimeoutFallsBackToDefault)
{
    Files::TemporaryFolder dir;
    writeFile(dir.filePath("koboldrc"), "[Conversion]\nTimeoutSeconds=-5\n");
    Settings settings(openConfig(dir));
    EQUAL(settings.conversionTimeout(), 300s);
}

TEST_MAIN
