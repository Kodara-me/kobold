// SPDX-License-Identifier: MIT

#pragma once

#include "base/eventloop.h"
#include "base/text.h"

#include <string>
#include <chrono>
#include <functional>

namespace Kobold
{

// Runs kepubify to convert EPUB to KEPUB (SPEC.md §10). The process runs asynchronously
// and never blocks the event loop.
class Converter
{
public:
    static inline const std::string MinimumVersion = "4.0";
    static constexpr std::size_t MaxErrorOutputBytes = 4096;

    struct Result {
        bool ok = false;
        std::string errorString;
    };

    struct VersionResult {
        // False when kepubify cannot be started.
        bool found = false;
        std::string version;
        // True when version >= MinimumVersion.
        bool supported = false;
        std::string errorString;
    };

    explicit Converter();

    // Path of kepubify in PATH, or empty.
    static std::string findExecutable();

    // Defaults to findExecutable().
    std::string executable() const;
    void setExecutable(const std::string &executable);

    void setTimeout(std::chrono::milliseconds timeout);

    // Converts inputPath to outputPath. An existing outputPath is replaced; on failure
    // outputPath does not exist.
    void convert(const std::string &inputPath, const std::string &outputPath, std::function<void(const Result &)> callback);

    // Runs "kepubify --version".
    void probeVersion(std::function<void(const VersionResult &)> callback);

private:
    std::string m_executable;
    std::chrono::milliseconds m_timeout{std::chrono::seconds(300)};
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
