// SPDX-License-Identifier: MIT

#include "comicconverter.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"

#include <regex>
#include <string>
#include "deviceidentity.h"
#include "base/logging.h"
#include "base/processrunner.h"


#include <memory>

namespace Kobold
{

ComicConverter::ComicConverter()
    : m_executable(findExecutable())
{
}

std::string ComicConverter::findExecutable()
{
    return Files::findProgram("kcc-c2e");
}

std::string ComicConverter::executable() const
{
    return m_executable;
}

void ComicConverter::setExecutable(const std::string &executable)
{
    m_executable = executable;
}

void ComicConverter::setTimeout(std::chrono::milliseconds timeout)
{
    m_timeout = timeout;
}

void ComicConverter::convert(const std::string &archivePath,
                             const std::string &outputPath,
                             const std::string &profile,
                             const std::string &title,
                             const std::string &author,
                             bool rightToLeft,
                             std::function<void(const Result &)> callback)
{
    if (m_executable.empty()) {
        callback(Result{false, i18n("kcc-c2e not found in PATH")});
        return;
    }
    if (Files::exists(outputPath) && !Files::remove(outputPath)) {
        callback(Result{false, i18n("cannot replace %1", outputPath)});
        return;
    }

    // KCC names its output after the archive; a private directory makes it easy to find.
    auto workDir = std::make_shared<Files::TemporaryFolder>("kobold-kcc-");
    if (!workDir->isValid()) {
        callback(Result{false, i18n("cannot create a work directory: %1", Files::lastError())});
        return;
    }

    StringList arguments{
        "--profile",
        profile,
        "--format",
        "EPUB",
        "--title",
        title,
        "--output",
        workDir->path(),
    };
    if (!author.empty()) {
        arguments.insert(arguments.end(), {"--author", author});
    }
    if (rightToLeft) {
        arguments.push_back("--manga-style");
    }
    // KCC converts to grayscale unless told otherwise, also for a color screen.
    if (isColorComicProfile(profile)) {
        arguments.push_back("--forcecolor");
    }
    arguments.push_back(archivePath);
    Log::debug(Log::Category::Convert, "running %1 %2", m_executable, Text::join(arguments, " "));

    const auto timeout = m_timeout;
    ProcessRunner::run(m_lifetime,
                       m_executable,
                       arguments,
                       timeout,
                       [workDir, outputPath, timeout, callback = std::move(callback)](const ProcessRunner::Result &process) {
                           Result result;
                           if (!process.started) {
                               result.errorString = i18n("cannot start kcc-c2e: %1", process.error);
                           } else if (process.timedOut) {
                               result.errorString =
                                   i18n("kcc-c2e timed out after %1 s", std::chrono::duration_cast<std::chrono::seconds>(timeout).count());
                           } else if (!process.exited) {
                               result.errorString = i18n("kcc-c2e crashed");
                           } else if (process.exitCode != 0) {
                               const std::string output =
                                   ProcessRunner::tail(process.output + process.errorOutput, MaxErrorOutputBytes);
                               result.errorString = i18n("kcc-c2e failed (exit code %1)", process.exitCode);
                               if (!output.empty()) {
                                   result.errorString += ": " + output;
                               }
                           } else {
                               StringList outputs = Files::entries(workDir->path());
                               std::erase_if(outputs, [](const std::string &name) {
                                   return !name.ends_with(".kepub.epub");
                               });
                               if (outputs.size() != 1) {
                                   result.errorString = i18n("kcc-c2e produced %1 KEPUB files instead of one", outputs.size());
                               } else if (!Files::copy(Files::joined(workDir->path(), outputs.front()), outputPath)) {
                                   result.errorString = i18n("cannot write %1", outputPath);
                               } else {
                                   result.ok = true;
                               }
                           }

                           if (!result.ok) {
                               Files::remove(outputPath);
                               Log::warning(Log::Category::Convert, "comic conversion failed: %1", result.errorString);
                           }
                           callback(result);
                       });
}

void ComicConverter::probe(std::function<void(const ProbeResult &)> callback)
{
    if (m_executable.empty()) {
        callback(ProbeResult{false, {}, false, {}, i18n("kcc-c2e not found in PATH")});
        return;
    }

    ProcessRunner::run(m_lifetime,
                       m_executable,
                       {"--help"},
                       std::chrono::seconds(60),
                       [callback = std::move(callback)](const ProcessRunner::Result &process) {
                           ProbeResult result;
                           if (!process.started) {
                               result.errorString = i18n("cannot start kcc-c2e: %1", process.error);
                               callback(result);
                               return;
                           }
                           result.found = true;
                           const std::string output = process.output + process.errorOutput;
                           if (!process.succeeded()) {
                               result.errorString = i18n("kcc-c2e --help failed: %1", ProcessRunner::tail(output, 512));
                               callback(result);
                               return;
                           }

                           static const std::regex versionPattern("comic2ebook v(\\d+(?:\\.\\d+)+)");
                           std::smatch version;
                           if (!std::regex_search(output, version, versionPattern)) {
                               result.errorString = i18n("cannot read the kcc-c2e version");
                               callback(result);
                               return;
                           }
                           result.version = version[1].str();
                           result.supported = Text::compareVersions(result.version, MinimumVersion) >= 0;
                           if (!result.supported) {
                               result.errorString = i18n("kcc-c2e %1 is too old, %2 or later is required", result.version, MinimumVersion);
                           }

                           static const std::regex profilePattern("\\b(Ko[A-Z][A-Za-z0-9]*)\\b");
                           for (std::sregex_iterator it(output.begin(), output.end(), profilePattern), end; it != end; ++it) {
                               const std::string profile = (*it)[1].str();
                               if (!contains(result.profiles, profile)) {
                                   result.profiles.push_back(profile);
                               }
                           }
                           callback(result);
                       });
}

} // namespace Kobold
