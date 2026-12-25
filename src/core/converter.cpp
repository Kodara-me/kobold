// SPDX-License-Identifier: MIT

#include "converter.h"
#include "base/files.h"
#include "base/i18n.h"

#include <regex>
#include <string>
#include "base/logging.h"
#include "base/processrunner.h"


namespace Kobold
{

Converter::Converter()
    : m_executable(findExecutable())
{
}

std::string Converter::findExecutable()
{
    return Files::findProgram("kepubify");
}

std::string Converter::executable() const
{
    return m_executable;
}

void Converter::setExecutable(const std::string &executable)
{
    m_executable = executable;
}

void Converter::setTimeout(std::chrono::milliseconds timeout)
{
    m_timeout = timeout;
}

void Converter::convert(const std::string &inputPath, const std::string &outputPath, std::function<void(const Result &)> callback)
{
    if (m_executable.empty()) {
        callback(Result{false, i18n("kepubify not found in PATH")});
        return;
    }
    if (Files::exists(outputPath) && !Files::remove(outputPath)) {
        callback(Result{false, i18n("cannot replace %1", outputPath)});
        return;
    }

    // With a single file input and a nonexistent output, -o is the output file name.
    const StringList arguments{"--output", outputPath, inputPath};
    Log::debug(Log::Category::Convert, "running %1 %2", m_executable, Text::join(arguments, " "));

    const auto timeout = m_timeout;
    ProcessRunner::run(m_lifetime, m_executable, arguments, timeout, [outputPath, timeout, callback = std::move(callback)](const ProcessRunner::Result &process) {
        Result result;
        if (!process.started) {
            result.errorString = i18n("cannot start kepubify: %1", process.error);
        } else if (process.timedOut) {
            result.errorString = i18n("kepubify timed out after %1 s", std::chrono::duration_cast<std::chrono::seconds>(timeout).count());
        } else if (!process.exited) {
            result.errorString = i18n("kepubify crashed");
        } else if (process.exitCode != 0) {
            const std::string output = ProcessRunner::tail(process.errorOutput + process.output, MaxErrorOutputBytes);
            result.errorString = i18n("kepubify failed (exit code %1)", process.exitCode);
            if (!output.empty()) {
                result.errorString += ": " + output;
            }
        } else if (!Files::isFile(outputPath) || Files::size(outputPath) == 0) {
            result.errorString = i18n("kepubify did not produce %1", outputPath);
        } else {
            result.ok = true;
        }

        if (!result.ok) {
            Files::remove(outputPath);
            Log::warning(Log::Category::Convert, "conversion failed: %1", result.errorString);
        }
        callback(result);
    });
}

void Converter::probeVersion(std::function<void(const VersionResult &)> callback)
{
    if (m_executable.empty()) {
        callback(VersionResult{false, {}, false, i18n("kepubify not found in PATH")});
        return;
    }

    ProcessRunner::run(m_lifetime,
                       m_executable,
                       {"--version"},
                       std::chrono::seconds(10),
                       [callback = std::move(callback)](const ProcessRunner::Result &process) {
                           VersionResult result;
                           if (!process.started) {
                               result.errorString = i18n("cannot start kepubify: %1", process.error);
                               callback(result);
                               return;
                           }
                           result.found = true;
                           if (!process.succeeded()) {
                               result.errorString = i18n("kepubify --version failed");
                               callback(result);
                               return;
                           }

                           static const std::regex versionPattern("(\\d+(?:\\.\\d+)+)");
                           std::smatch match;
                           if (!std::regex_search(process.output, match, versionPattern)) {
                               result.errorString = i18n("cannot read the kepubify version");
                               callback(result);
                               return;
                           }
                           result.version = match[1].str();
                           result.supported = Text::compareVersions(result.version, MinimumVersion) >= 0;
                           if (!result.supported) {
                               result.errorString = i18n("kepubify %1 is too old, %2 or later is required", result.version, MinimumVersion);
                           }
                           callback(result);
                       });
}

} // namespace Kobold
