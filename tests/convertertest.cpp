// SPDX-License-Identifier: MIT

#include "converter.h"
#include "base/containers.h"
#include "base/files.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>

using namespace Kobold;
using namespace Kobold::Testing;
using namespace std::chrono_literals;

namespace
{
// Stub standing in for kepubify; its behaviour is chosen by KOBOLD_STUB_MODE.
// Arguments as passed by Converter::convert: --output <output> <input>.
const std::string StubScript = R"(#!/bin/sh
case "$KOBOLD_STUB_MODE" in
    version) echo "kepubify v4.0.4"; exit 0 ;;
    oldversion) echo "kepubify 3.1.0"; exit 0 ;;
    success) cp "$3" "$2"; exit 0 ;;
    fail) echo "boom: invalid epub" >&2; exit 3 ;;
    partial) echo partial > "$2"; exit 1 ;;
    nooutput) exit 0 ;;
    hang) exec sleep 30 ;;
esac
exit 99
)";
}

Files::TemporaryFolder m_dir;
std::string m_stub;
std::string m_input;

Converter::Result convertWith(const std::string &mode, const std::string &output, std::chrono::milliseconds timeout = 10s)
{
    setEnvironment("KOBOLD_STUB_MODE", mode);
    Converter converter;
    converter.setExecutable(m_stub);
    converter.setTimeout(timeout);
    std::optional<Converter::Result> result;
    converter.convert(m_input, output, [&result](const Converter::Result &r) {
        result = r;
    });
    [&]() {
        WAIT_FOR(result);
    }();
    return result.value_or(Converter::Result{false, "no result"});
}

Converter::VersionResult probeWith(const std::string &executable, const std::string &mode)
{
    setEnvironment("KOBOLD_STUB_MODE", mode);
    Converter converter;
    converter.setExecutable(executable);
    std::optional<Converter::VersionResult> result;
    converter.probeVersion([&result](const Converter::VersionResult &r) {
        result = r;
    });
    [&]() {
        WAIT_FOR(result);
    }();
    return result.value_or(Converter::VersionResult{});
}

SETUP_ONCE
{
    CHECK(m_dir.isValid());
    m_stub = m_dir.filePath("kepubify-stub");
    writeProgram(m_stub, StubScript);

    m_input = m_dir.filePath("input.epub");
    writeFile(m_input, "PK fake epub");
}

TEST(successProducesOutput)
{
    const std::string output = m_dir.filePath("success.kepub.epub");
    const Converter::Result result = convertWith("success", output);
    CHECK_WITH(result.ok, result.errorString);
    CHECK(Files::exists(output));
}

TEST(existingOutputIsReplaced)
{
    const std::string output = m_dir.filePath("existing.kepub.epub");
    {
        writeFile(output, "old content that is longer than the new one");
    }
    const Converter::Result result = convertWith("success", output);
    CHECK_WITH(result.ok, result.errorString);
    EQUAL(readFile(output), std::string("PK fake epub"));
}

TEST(failureReportsExitCodeAndStderr)
{
    const std::string output = m_dir.filePath("fail.kepub.epub");
    const Converter::Result result = convertWith("fail", output);
    CHECK(!result.ok);
    CHECK_WITH(contains(result.errorString, "exit code 3"), result.errorString);
    CHECK_WITH(contains(result.errorString, "boom: invalid epub"), result.errorString);
    CHECK(!Files::exists(output));
}

TEST(partialOutputIsRemovedOnFailure)
{
    const std::string output = m_dir.filePath("partial.kepub.epub");
    const Converter::Result result = convertWith("partial", output);
    CHECK(!result.ok);
    CHECK(!Files::exists(output));
}

TEST(missingOutputIsAnError)
{
    const std::string output = m_dir.filePath("nooutput.kepub.epub");
    const Converter::Result result = convertWith("nooutput", output);
    CHECK(!result.ok);
    CHECK_WITH(contains(result.errorString, "did not produce"), result.errorString);
}

TEST(timeoutKillsProcess)
{
    const std::string output = m_dir.filePath("hang.kepub.epub");
    const auto start = std::chrono::steady_clock::now();
    const Converter::Result result = convertWith("hang", output, 300ms);
    CHECK(!result.ok);
    CHECK_WITH(contains(result.errorString, "timed out"), result.errorString);
    CHECK(std::chrono::steady_clock::now() - start < 5s);
}

TEST(missingExecutable)
{
    Converter converter;
    converter.setExecutable(m_dir.filePath("does-not-exist"));
    std::optional<Converter::Result> result;
    converter.convert(m_input, m_dir.filePath("x.kepub.epub"), [&result](const Converter::Result &r) {
        result = r;
    });
    WAIT_FOR(result);
    CHECK(!result->ok);
    CHECK_WITH(contains(result->errorString, "cannot start"), result->errorString);

    converter.setExecutable(std::string());
    result.reset();
    converter.convert(m_input, m_dir.filePath("x.kepub.epub"), [&result](const Converter::Result &r) {
        result = r;
    });
    CHECK(result);
    CHECK(contains(result->errorString, "not found"));
}

TEST(versionProbe)
{
    const Converter::VersionResult current = probeWith(m_stub, "version");
    CHECK(current.found);
    EQUAL(current.version, "4.0.4");
    CHECK(current.supported);

    const Converter::VersionResult old = probeWith(m_stub, "oldversion");
    CHECK(old.found);
    CHECK(!old.supported);
    CHECK(contains(old.errorString, "too old"));

    const Converter::VersionResult missing = probeWith(m_dir.filePath("does-not-exist"), "version");
    CHECK(!missing.found);
}

TEST(realKepubifyConvertsFixture)
{
    const std::string kepubify = std::string(KOBOLD_KEPUBIFY_EXECUTABLE);
    if (kepubify.empty()) {
        std::cout << "      skipped: kepubify not installed" << std::endl;
        return;
    }

    Converter converter;
    converter.setExecutable(kepubify);
    const std::string output = m_dir.filePath("real.kepub.epub");
    std::optional<Converter::Result> result;
    converter.convert(std::string(KOBOLD_TEST_DATA_DIR "/minimal.epub"), output, [&result](const Converter::Result &r) {
        result = r;
    });
    WAIT_FOR(result);
    CHECK_WITH(result->ok, result->errorString);

    CHECK(readFile(output).substr(0, 2) == "PK");
}

TEST_MAIN
