// SPDX-License-Identifier: MIT

#include "comicconverter.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/processrunner.h"
#include "base/text.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>

using namespace Kobold;
using namespace Kobold::Testing;
using namespace std::chrono_literals;

namespace
{
// Stub standing in for kcc-c2e; KOBOLD_STUB_MODE selects the behaviour and the arguments are
// written to $KOBOLD_STUB_ARGS. Arguments: --profile P --format EPUB --title T --output DIR
// [--manga-style] ARCHIVE.
const std::string StubScript = R"(#!/bin/sh
printf '%s\n' "$@" > "$KOBOLD_STUB_ARGS"
prev=""
for arg in "$@"; do
    [ "$prev" = "--output" ] && out="$arg"
    prev="$arg"
    archive="$arg"
done
case "$KOBOLD_STUB_MODE" in
    help) echo "comic2ebook v10.3.0 - Written by someone."; echo "  -p PROFILE  Device profile (Available options: K1, KV, KoMT, KoC, KoE) Kobo devices"; exit 0 ;;
    oldhelp) echo "comic2ebook v9.1.0"; exit 0 ;;
    success) cp "$archive" "$out/converted.kepub.epub"; exit 0 ;;
    two) touch "$out/a.kepub.epub" "$out/b.kepub.epub"; exit 0 ;;
    none) exit 0 ;;
    fail) echo "ERROR: 7z is missing!"; exit 1 ;;
    hang) sleep 30 & wait ;;
esac
exit 99
)";
}

Files::TemporaryFolder m_dir;
std::string m_stub;
std::string m_archive;
std::string m_argsFile;

ComicConverter::Result convertWith(const std::string &mode, const std::string &output, std::chrono::milliseconds timeout = 10s, bool rightToLeft = false)
{
    setEnvironment("KOBOLD_STUB_MODE", mode);
    ComicConverter converter;
    converter.setExecutable(m_stub);
    converter.setTimeout(timeout);
    std::optional<ComicConverter::Result> result;
    converter
        .convert(m_archive, output, "KoC", "Naruto - Tome 01", "Masashi Kishimoto", rightToLeft, [&result](const ComicConverter::Result &r) {
            result = r;
        });
    [&]() {
        WAIT_FOR(result);
    }();
    return result.value_or(ComicConverter::Result{false, "no result"});
}

StringList passedArguments()
{
    return Text::splitNonEmpty(readFile(m_argsFile), '\n');
}

SETUP_ONCE
{
    m_stub = m_dir.filePath("kcc-stub");
    writeProgram(m_stub, StubScript);

    m_archive = m_dir.filePath("Naruto 01.cbz");
    writeFile(m_archive, "PK comic");

    m_argsFile = m_dir.filePath("args.txt");
    setEnvironment("KOBOLD_STUB_ARGS", m_argsFile);
}

TEST(successCopiesTheSingleOutput)
{
    const std::string output = m_dir.filePath("out.kepub.epub");
    const ComicConverter::Result result = convertWith("success", output);
    CHECK_WITH(result.ok, result.errorString);
    EQUAL(readFile(output), std::string("PK comic"));

    const StringList arguments = passedArguments();
    EQUAL(StringList(arguments.begin(), arguments.begin() + 6),
             StringList({"--profile",
                          "KoC",
                          "--format",
                          "EPUB",
                          "--title",
                          "Naruto - Tome 01"}));
    EQUAL(arguments.at(6), "--output");
    EQUAL(arguments.back(), m_archive);
    CHECK(!contains(arguments, "--manga-style"));
    EQUAL(*std::next(std::find(arguments.begin(), arguments.end(), "--author")), "Masashi Kishimoto");
    CHECK_WITH(!Files::exists(arguments.at(7)), "the work directory is removed");
}

// CAC 13
TEST(rightToLeftUsesMangaStyle)
{
    const std::string output = m_dir.filePath("rtl.kepub.epub");
    const ComicConverter::Result result = convertWith("success", output, 10s, true);
    CHECK_WITH(result.ok, result.errorString);
    const StringList arguments = passedArguments();
    EQUAL(arguments.at(arguments.size() - 2), "--manga-style");
    EQUAL(arguments.back(), m_archive);
}

// CAC 10
TEST(severalOutputsFail)
{
    const std::string output = m_dir.filePath("two.kepub.epub");
    const ComicConverter::Result result = convertWith("two", output);
    CHECK(!result.ok);
    CHECK_WITH(contains(result.errorString, "2 KEPUB files"), result.errorString);
    CHECK(!Files::exists(output));
}

// CAC 10
TEST(noOutputFails)
{
    const ComicConverter::Result result = convertWith("none", m_dir.filePath("none.kepub.epub"));
    CHECK(!result.ok);
    CHECK(contains(result.errorString, "0 KEPUB files"));
}

// CAC 9
TEST(failureReportsOutput)
{
    const std::string output = m_dir.filePath("fail.kepub.epub");
    const ComicConverter::Result result = convertWith("fail", output);
    CHECK(!result.ok);
    CHECK_WITH(contains(result.errorString, "exit code 1"), result.errorString);
    CHECK_WITH(contains(result.errorString, "7z is missing"), result.errorString);
    CHECK(!Files::exists(output));
}

// CAC 11
TEST(timeoutStopsTheProcessGroup)
{
    const auto start = std::chrono::steady_clock::now();
    const ComicConverter::Result result = convertWith("hang", m_dir.filePath("hang.kepub.epub"), 300ms);
    CHECK(!result.ok);
    CHECK_WITH(contains(result.errorString, "timed out"), result.errorString);
    CHECK(std::chrono::steady_clock::now() - start < 5s);
}

TEST(probeReadsVersionAndProfiles)
{
    setEnvironment("KOBOLD_STUB_MODE", "help");
    ComicConverter converter;
    converter.setExecutable(m_stub);
    std::optional<ComicConverter::ProbeResult> result;
    converter.probe([&result](const ComicConverter::ProbeResult &r) {
        result = r;
    });
    WAIT_FOR(result);
    CHECK(result->found);
    CHECK(result->supported);
    EQUAL(result->version, "10.3.0");
    EQUAL(result->profiles, StringList({"KoMT", "KoC", "KoE"}));

    setEnvironment("KOBOLD_STUB_MODE", "oldhelp");
    result.reset();
    converter.probe([&result](const ComicConverter::ProbeResult &r) {
        result = r;
    });
    WAIT_FOR(result);
    CHECK(!result->supported);

    converter.setExecutable(std::string());
    result.reset();
    converter.probe([&result](const ComicConverter::ProbeResult &r) {
        result = r;
    });
    CHECK(result && !result->found);
}

TEST(realKccConvertsAGeneratedArchive)
{
    const std::string kcc = ComicConverter::findExecutable();
    if (kcc.empty() || Files::findProgram("7z").empty()) {
        std::cout << "      skipped: kcc-c2e or 7z not installed" << std::endl;
        return;
    }

    // A one-page CBZ: KCC accepts any image, so a minimal valid PNG is enough.
    const std::string archive = m_dir.filePath("real.cbz");
    const std::string png = Text::fromBase64("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAAAAAA6fptVAAAACklEQVR4nGP4DwABAQEAG7buVgAAAABJRU5ErkJggg==").value_or(std::string());
    writeArchive(archive, {{"001.png", png}});

    ComicConverter converter;
    converter.setExecutable(kcc);
    converter.setTimeout(120s);
    const std::string output = m_dir.filePath("real.kepub.epub");
    std::optional<ComicConverter::Result> result;
    converter.convert(archive, output, "KoC", "Real", std::string(), true, [&result](const ComicConverter::Result &r) {
        result = r;
    });
    WAIT_FOR(result);
    CHECK_WITH(result->ok, result->errorString);
    CHECK(readFile(output).substr(0, 2) == "PK");

    // Manga mode marks the book right to left (CAC 13).
    const ZipReader book(output);
    for (const std::string &file : book.files()) {
        if (file.ends_with(".opf")) {
            CHECK(contains(book.read(file).value_or(std::string()), "page-progression-direction=\"rtl\""));
        }
    }
}

TEST_MAIN
