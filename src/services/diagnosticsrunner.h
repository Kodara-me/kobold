// SPDX-License-Identifier: MIT

#pragma once

#include "runner.h"
#include "base/eventloop.h"
#include "base/text.h"

#include <memory>
#include <string>

#include "comicsetup.h"


namespace Kobold
{
class ApiKeyStore;
class HttpClient;
class ComicConverter;
class Converter;
class KomgaClient;
class Settings;
class SyncExecutor;
}

namespace Kobold
{

// `kobold doctor` (SPEC-INSTALL.md §7.1) and `kobold status` (SPEC.md §12).
// Both run the same checks; status also reports the selection, the managed books and the
// pending sync plan.
class DiagnosticsRunner : public Runner
{
public:
    enum class Mode {
        Doctor,
        Status,
    };

    DiagnosticsRunner(Mode mode, Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient);

    ~DiagnosticsRunner();

    // Emits finished() exactly once.
    // The parental PIN was given: name adult series (SPEC-PARENTAL.md §4).
    void setUnlocked(bool unlocked)
    {
        m_unlocked = unlocked;
    }

    void run(const std::string &devicePath, const std::string &kobo = std::string());

    // Signals.
    // Each check as it completes; level: 0 ok, 1 warning, 2 error.
    Signal<int, const std::string &, const std::string &> check;

private:
    enum class Level {
        Ok,
        Warning,
        Error,
    };

    void report(Level level, const std::string &message, const std::string &hint = std::string(), int exitCode = 0);
    void checkConverter();
    void checkSqlite();
    void checkKeychain();
    void checkKomga(const std::string &apiKey);
    void checkDevice();
    void checkComics();
    void finishChecks();
    void reportStatus();
    void reportDevicePlan(const StringList &selection);
    void done();

    Mode m_mode;
    Settings *m_settings;
    bool m_unlocked = false;
    ApiKeyStore *m_apiKeyStore;
    HttpClient *m_httpClient;
    std::unique_ptr<Converter> m_converter;
    std::unique_ptr<ComicConverter> m_comicConverter;
    std::unique_ptr<KomgaClient> m_client;
    std::unique_ptr<SyncExecutor> m_executor;
    std::string m_devicePath;
    std::string m_kobo;
    std::string m_deviceRoot;
    ComicSetup m_comics;
    int m_exitCode = 0;
    // Komga refused the key or did not answer: only the local checks go on.
    bool m_komgaFailed = false;
};

} // namespace Kobold
