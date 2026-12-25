// SPDX-License-Identifier: MIT

#pragma once

#include "base/eventloop.h"
#include "base/text.h"

#include <string>
#include <chrono>
#include <functional>

namespace Kobold
{

// Runs Kindle Comic Converter (kcc-c2e) to turn CBZ/CBR archives into fixed-layout KEPUB
// (SPEC-COMICS.md §5). Left-to-right reading only.
class ComicConverter
{
public:
    static inline const std::string MinimumVersion = "10.0";
    static constexpr std::size_t MaxErrorOutputBytes = 4096;

    struct Result {
        bool ok = false;
        std::string errorString;
    };

    struct ProbeResult {
        // False when kcc-c2e cannot be started.
        bool found = false;
        std::string version;
        // True when version >= MinimumVersion.
        bool supported = false;
        // Profiles listed by `kcc-c2e --help`.
        StringList profiles;
        std::string errorString;
    };

    explicit ComicConverter();

    // Path of kcc-c2e in PATH, or empty.
    static std::string findExecutable();

    // Defaults to findExecutable().
    std::string executable() const;
    void setExecutable(const std::string &executable);
    void setTimeout(std::chrono::milliseconds timeout);

    // Converts archivePath with the KCC profile and writes the KEPUB to outputPath; rightToLeft
    // selects KCC's manga mode. An existing outputPath is replaced; on failure outputPath does
    // not exist.
    void convert(const std::string &archivePath,
                 const std::string &outputPath,
                 const std::string &profile,
                 const std::string &title,
                 const std::string &author,
                 bool rightToLeft,
                 std::function<void(const Result &)> callback);

    // Runs "kcc-c2e --help" and reads the version banner and the profile list.
    void probe(std::function<void(const ProbeResult &)> callback);

private:
    std::string m_executable;
    std::chrono::milliseconds m_timeout{std::chrono::seconds(1800)};
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
