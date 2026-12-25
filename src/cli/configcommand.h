// SPDX-License-Identifier: MIT

#pragma once

#include "base/eventloop.h"
#include "base/text.h"

#include <memory>
#include <string>


namespace Kobold
{
class ApiKeyStore;
class HttpClient;
class KomgaClient;
class Settings;
}

namespace Kobold::Cli
{

// `kobold config set-url|set-api-key|show` (SPEC.md §3, §12).
class ConfigCommand
{
public:
    struct Options {
        // set-api-key: store the key without checking it against Komga.
        bool noCheck = false;
        // set-profile: remove the override instead of setting one.
        bool clear = false;
        // set-profile: Kobo mount point; empty to detect it.
        std::string devicePath;
        // set-profile: --kobo, name or serial of a connected Kobo.
        std::string kobo;
    };

    ConfigCommand(Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient);

    ~ConfigCommand();

    // arguments: the words after "config". Emits finished() exactly once.
    void run(const StringList &arguments, const Options &options);

    // Signals.
    Signal<int> finished;

private:
    void setUrl(const StringList &arguments);
    void setApiKey(const Options &options);
    void storeApiKey(const std::string &apiKey, const std::string &userEmail);
    void show();
    void setProfile(const StringList &arguments, const Options &options);

    Settings *m_settings;
    ApiKeyStore *m_apiKeyStore;
    HttpClient *m_httpClient;
    std::unique_ptr<KomgaClient> m_client;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold::Cli
