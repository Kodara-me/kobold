// SPDX-License-Identifier: MIT

#include "configcommand.h"
#include "base/containers.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>
#include "commandline.h"
#include "console.h"
#include "exitcode.h"
#include "kobotarget.h"

#include "apikeystore.h"
#include "comicsetup.h"
#include "deviceidentity.h"
#include "devicelocator.h"
#include "komgaclient.h"
#include "settings.h"

namespace Kobold::Cli
{

ConfigCommand::ConfigCommand(Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient)
    : m_settings(settings)
    , m_apiKeyStore(apiKeyStore)
    , m_httpClient(httpClient)
{
}

ConfigCommand::~ConfigCommand() = default;

void ConfigCommand::run(const StringList &arguments, const Options &options)
{
    const std::string action = wordAt(arguments, 0);
    if (action == "set-url") {
        setUrl(arguments);
    } else if (action == "set-api-key") {
        setApiKey(options);
    } else if (action == "show") {
        show();
    } else if (action == "set-profile") {
        setProfile(arguments, options);
    } else {
        printError(action.empty() ? i18n("missing action, expected one of: set-url, set-api-key, show, set-profile")
                                    : i18n("unknown action \"%1\", expected one of: set-url, set-api-key, show, set-profile", action));
        finished(UsageError);
    }
}

void ConfigCommand::setUrl(const StringList &arguments)
{
    if (arguments.size() != 2) {
        printError(i18n("usage: kobold config set-url <url>"));
        finished(UsageError);
        return;
    }

    std::string errorString;
    if (!m_settings->setKomgaUrl(arguments.at(1), &errorString)) {
        printError(errorString);
        finished(UsageError);
        return;
    }
    if (!m_settings->sync()) {
        printError(i18n("cannot write the configuration file"));
        finished(UsageError);
        return;
    }
    printLine(i18n("Komga URL set to %1", m_settings->komgaUrl().toString()));
    finished(Success);
}

void ConfigCommand::setApiKey(const Options &options)
{
    const std::string apiKey = readSecret(i18n("Komga API key: "));
    if (apiKey.empty()) {
        printError(i18n("no API key read from standard input"));
        finished(UsageError);
        return;
    }

    if (options.noCheck) {
        storeApiKey(apiKey, std::string());
        return;
    }

    m_client = std::make_unique<KomgaClient>(m_httpClient);
    m_client->setBaseUrl(m_settings->komgaUrl());
    m_client->setApiKey(apiKey);
    m_client->fetchCurrentUser([this, apiKey](const KomgaResult<KomgaUser> &result) {
        switch (result.error.kind) {
        case KomgaError::Kind::None:
            storeApiKey(apiKey, result.value.email);
            return;
        case KomgaError::Kind::Unauthorized:
            printError(i18n("the API key was refused by %1; it was not stored", m_settings->komgaUrl().toString()));
            finished(KomgaFailure);
            return;
        default:
            printWarning(i18n("could not verify the API key (%1); storing it anyway", result.error.message));
            storeApiKey(apiKey, std::string());
            return;
        }
    });
}

void ConfigCommand::storeApiKey(const std::string &apiKey, const std::string &userEmail)
{
    m_apiKeyStore->write(apiKey, [this, userEmail](const ApiKeyStore::Result &result) {
        if (result.status != ApiKeyStore::Result::Status::Ok) {
            printError(i18n("cannot store the API key: %1", result.errorString));
            finished(UsageError);
            return;
        }
        printLine(i18n("API key stored in the system keychain."));
        if (!userEmail.empty()) {
            printLine(i18n("Connected to %1 as %2.", m_settings->komgaUrl().toString(), userEmail));
        }
        finished(Success);
    });
}

void ConfigCommand::setProfile(const StringList &arguments, const Options &options)
{
    if (options.clear ? arguments.size() != 1 : arguments.size() != 2) {
        printError(i18n("usage: kobold config set-profile <profile> | --clear [--device <path>]"));
        finished(UsageError);
        return;
    }

    std::string profile;
    if (!options.clear) {
        for (const std::string &known : kccKoboProfiles()) {
            if (Text::compareIgnoringCase(known, arguments.at(1)) == 0) {
                profile = known;
            }
        }
        if (profile.empty()) {
            printError(i18n("unknown KCC profile \"%1\"; Kobo profiles: %2", arguments.at(1), Text::join(kccKoboProfiles(), ", ")));
            finished(UsageError);
            return;
        }
    }

    const KoboTarget target = resolveConnectedTarget(m_settings, options.kobo, options.devicePath);
    if (!target.ok) {
        printError(target.errorString);
        finished(target.exitCode);
        return;
    }
    const DeviceIdentity identity = DeviceIdentity::read(target.mountPoint);
    if (!identity.ok) {
        printError(identity.errorString);
        finished(UsageError);
        return;
    }

    if (options.clear) {
        m_settings->clearComicProfileOverride(identity.serial);
    } else {
        m_settings->setComicProfileOverride(identity.serial, profile);
    }
    if (!m_settings->sync()) {
        printError(i18n("cannot write the configuration file"));
        finished(UsageError);
        return;
    }

    const ComicProfileChoice choice = chooseComicProfile(identity, m_settings->comicProfileOverride(identity.serial));
    printLine(i18n("Kobo %1 (%2): comic profile %3",
                   modelDescription(identity),
                   identity.serial,
                   choice.profile.empty() ? i18n("none") : formatted("%1 (%2)", choice.profile, choice.source)));
    finished(Success);
}

void ConfigCommand::show()
{
    printLine(i18n("Komga URL:          %1", m_settings->komgaUrl().toString()));
    printLine(i18n("Books folder:       %1", m_settings->booksFolder()));
    printLine(i18n("Conversion timeout: %1 s", m_settings->conversionTimeout().count()));

    m_apiKeyStore->read([this](const ApiKeyStore::Result &result) {
        switch (result.status) {
        case ApiKeyStore::Result::Status::Ok:
            printLine(i18n("API key:            stored in the system keychain"));
            finished(Success);
            return;
        case ApiKeyStore::Result::Status::NotFound:
            printLine(i18n("API key:            not set (kobold config set-api-key)"));
            finished(Success);
            return;
        case ApiKeyStore::Result::Status::Error:
            printLine(i18n("API key:            unknown (%1)", result.errorString));
            finished(UsageError);
            return;
        }
    });
}

} // namespace Kobold::Cli
