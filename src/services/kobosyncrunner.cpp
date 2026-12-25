// SPDX-License-Identifier: MIT

#include "kobosyncrunner.h"

#include <boost/asio/ip/address.hpp>

#include "base/containers.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>

#include "apikeystore.h"
#include "exitcode.h"
#include "koboconf.h"
#include "komgasession.h"
#include "settings.h"


namespace Kobold
{

namespace
{
constexpr std::string_view KoboPath = "/kobo/";
// Attempts at a free comment when Komga reports the comment as taken (§4.2).
constexpr int MaxCommentAttempts = 10;

const StringList RequiredRoles{"KOBO_SYNC", "FILE_DOWNLOAD"};

bool isLocalHost(const std::string &host)
{
    if (host == "localhost" || host.ends_with(".local") || host.ends_with(".localhost")) {
        return true;
    }
    boost::system::error_code error;
    const auto address = boost::asio::ip::make_address(host, error);
    if (error) {
        return false;
    }
    if (address.is_v6()) {
        const auto v6 = address.to_v6();
        return v6.is_loopback() || v6.is_link_local() || (v6.to_bytes()[0] & 0xFE) == 0xFC;
    }
    const auto bytes = address.to_v4().to_bytes();
    return bytes[0] == 127 || bytes[0] == 10 || (bytes[0] == 172 && (bytes[1] & 0xF0) == 16) || (bytes[0] == 192 && bytes[1] == 168)
        || (bytes[0] == 169 && bytes[1] == 254);
}
}

bool KoboSyncStatus::needsAction() const
{
    return state == KoboSyncState::Missing || state == KoboSyncState::Different || state == KoboSyncState::NoKey || state == KoboSyncState::KeyRefused;
}

bool KoboSyncStatus::reinstallFixes() const
{
    return state == KoboSyncState::Missing || state == KoboSyncState::Different;
}

std::string koboSyncEndpoint(const Url &komgaUrl, const std::string &key)
{
    std::string base = komgaUrl.toString();
    while (base.ends_with('/')) {
        base.pop_back();
    }
    return base + std::string(KoboPath) + key;
}

std::string maskKoboSyncEndpoint(const std::string &endpoint)
{
    const std::size_t index = endpoint.find(KoboPath);
    if (index == std::string::npos) {
        return endpoint;
    }
    return endpoint.substr(0, index + KoboPath.size()) + "****";
}

KoboSyncState koboSyncFileState(const std::optional<std::string> &current, const std::string &expected)
{
    if (!current || current->empty() || *current == KoboConf::KoboStoreEndpoint) {
        return KoboSyncState::Missing;
    }
    return *current == expected ? KoboSyncState::Ok : KoboSyncState::Different;
}

KoboSyncRunner::KoboSyncRunner(Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient)
    : m_settings(settings)
    , m_apiKeyStore(apiKeyStore)
    , m_httpClient(httpClient)
    , m_keyStoreFactory([](const std::string &serial) {
        return std::make_unique<ApiKeyStore>(ApiKeyStore::DefaultService, ApiKeyStore::koboSyncKey(serial));
    })
{
}

void KoboSyncRunner::setKeyStoreFactory(KeyStoreFactory factory)
{
    m_keyStoreFactory = std::move(factory);
}

KoboSyncRunner::~KoboSyncRunner() = default;

KoboSyncStatus KoboSyncRunner::status() const
{
    return m_status;
}

KnownKobo KoboSyncRunner::kobo() const
{
    return m_target.kobo;
}

void KoboSyncRunner::run(const Options &options)
{
    m_options = options;
    m_finished = false;
    m_status = KoboSyncStatus();
    m_koboKeyStore.reset();

    // Status and reset do not need the device; the others write to it.
    const bool needsDevice = options.action != Action::Status && options.action != Action::Reset && options.action != Action::SetKey;
    m_target = needsDevice ? resolveConnectedTarget(m_settings, options.kobo, options.devicePath)
                           : resolveSelectionTarget(m_settings, options.kobo, options.devicePath);
    if (!m_target.ok) {
        fail(m_target.exitCode, m_target.errorString);
        return;
    }
    m_status.keyId = m_settings->koboSyncKeyId(m_target.kobo.serial);

    switch (options.action) {
    case Action::Status:
        runStatus();
        break;
    case Action::Install:
        runInstall();
        break;
    case Action::Uninstall:
        runUninstall();
        break;
    case Action::Reinstall:
        runReinstall();
        break;
    case Action::SetKey:
        runSetKey();
        break;
    case Action::Reset:
        runReset();
        break;
    case Action::SideloadOn:
        runSideload(true);
        break;
    case Action::SideloadOff:
        runSideload(false);
        break;
    }
}

// --- Status (§6) -------------------------------------------------------------------------

void KoboSyncRunner::runStatus()
{
    const std::string name = m_target.kobo.name;
    const bool installed = m_settings->koboSyncInstalled(m_target.kobo.serial);

    if (m_target.mountPoint.empty()) {
        m_status.state = installed ? KoboSyncState::NotConnected : KoboSyncState::NotInstalled;
        emitLine(installed ? i18n("Komga sync on %1: installed; connect the Kobo to check it.", name) : i18n("Komga sync on %1: not installed.", name));
        finish(Success);
        return;
    }
    if (!readConf()) {
        return;
    }
    const std::optional<std::string> current = KoboConf::apiEndpoint(m_conf);
    m_status.endpoint = current ? maskKoboSyncEndpoint(*current) : std::string();

    if (!installed) {
        m_status.state = KoboSyncState::NotInstalled;
        emitLine(i18n("Komga sync on %1: not installed.", name));
        if (current && contains(*current, KoboPath)) {
            emitLine(i18n("The Kobo points to %1, set up outside Kobold.", m_status.endpoint));
        }
        finish(Success);
        return;
    }

    readKoboKey([this, current, name](const std::optional<std::string> &key) {
        if (!key) {
            m_status.state = KoboSyncState::NoKey;
            m_status.message = i18n("The Komga sync key of %1 is missing.", name);
            emitWarning(m_status.message);
            finish(PartialFailure);
            return;
        }
        const std::string expected = koboSyncEndpoint(m_settings->komgaUrl(), *key);
        m_status.state = koboSyncFileState(current, expected);
        if (m_status.state == KoboSyncState::Missing) {
            m_status.message = i18n("The Komga sync endpoint is missing on %1.", name);
        } else if (m_status.state == KoboSyncState::Different) {
            m_status.message = i18n("The Komga sync endpoint on %1 does not match Kobold's settings.", name);
        }
        if (m_status.state != KoboSyncState::Ok) {
            emitLine(i18n("Endpoint: %1", m_status.endpoint.empty() ? i18nc("@info no endpoint", "none") : m_status.endpoint));
            emitWarning(m_status.message);
            finish(PartialFailure);
            return;
        }

        // The file is right: does Komga still accept the key?
        KomgaClient *client = newClient();
        client->setApiKey(*key);
        client->fetchCurrentUser([this, client, name](const KomgaResult<KomgaUser> &result) {
            release(client);
            emitLine(i18n("Endpoint: %1", m_status.endpoint));
            if (result.error.kind == KomgaError::Kind::Unauthorized) {
                m_status.state = KoboSyncState::KeyRefused;
                m_status.message = i18n("Komga refused the sync key of %1.", name);
                emitWarning(m_status.message);
                finish(PartialFailure);
            } else if (!result.ok()) {
                m_status.state = KoboSyncState::Unknown;
                emitLine(i18n("Komga sync on %1: installed; the key could not be checked (%2).", name, result.error.message));
                finish(Success);
            } else {
                m_status.state = KoboSyncState::Ok;
                emitLine(i18n("Komga sync on %1: installed and working.", name));
                finish(Success);
            }
        });
    });
}

// --- Install, uninstall, reinstall (§5) ---------------------------------------------------

void KoboSyncRunner::runInstall()
{
    if (!readConf()) {
        return;
    }
    const auto install = [this](const std::string &key) {
        const std::optional<std::string> current = KoboConf::apiEndpoint(m_conf);
        const std::string serial = m_target.kobo.serial;
        if (!m_options.dryRun && m_settings->koboSyncOriginalEndpoint(serial).empty() && current
            && !contains(*current, KoboPath)) {
            m_settings->setKoboSyncOriginalEndpoint(serial, *current);
        }
        if (!writeEndpoint(koboSyncEndpoint(m_settings->komgaUrl(), key))) {
            return;
        }
        const Url url = m_settings->komgaUrl();
        if (url.scheme == "http" && !isLocalHost(url.host)) {
            emitWarning(i18n("%1 uses plain http: the sync key travels in clear over the network.", url.toString()));
        }
        if (m_options.dryRun) {
            finish(Success);
            return;
        }
        m_settings->setKoboSyncInstalled(serial, true);
        m_settings->sync();
        emitLine(i18n("Komga sync installed on %1. Eject the Kobo so that it uses it.", m_target.kobo.name));
        finish(Success);
    };

    if (!m_options.pastedKey.empty()) {
        if (m_options.dryRun) {
            install(m_options.pastedKey);
            return;
        }
        obtainNewKey(install);
        return;
    }
    readKoboKey([this, install](const std::optional<std::string> &key) {
        if (key) {
            install(*key);
        } else if (m_options.dryRun) {
            emitLine(i18n("A Komga API key would be created for %1.", m_target.kobo.name));
            install("****");
        } else {
            obtainNewKey(install);
        }
    });
}

void KoboSyncRunner::runUninstall()
{
    if (!readConf()) {
        return;
    }
    const std::string serial = m_target.kobo.serial;
    const std::string original = m_settings->koboSyncOriginalEndpoint(serial);
    if (!writeEndpoint(original.empty() ? KoboConf::KoboStoreEndpoint : original)) {
        return;
    }
    if (m_options.dryRun) {
        finish(Success);
        return;
    }
    m_settings->setKoboSyncInstalled(serial, false);
    m_settings->sync();
    emitLine(i18n("Komga sync removed from %1. Eject the Kobo so that it uses the Kobo Store again.", m_target.kobo.name));

    const std::string keyId = m_settings->koboSyncKeyId(serial);
    if (!m_options.deleteKey) {
        if (!keyId.empty()) {
            emitLine(i18n("The sync key is kept for a later install; delete it with: kobold kobo-sync uninstall --delete-key"));
        }
        finish(Success);
        return;
    }
    withMainClient([this, serial, keyId](KomgaClient *client) {
        const auto forget = [this, serial]() {
            m_settings->setKoboSyncKeyId(serial, std::string());
            m_settings->sync();
            koboKeyStore()->remove([this](const ApiKeyStore::Result &) {
                emitLine(i18n("The sync key of %1 was deleted.", m_target.kobo.name));
                finish(Success);
            });
        };
        if (keyId.empty()) {
            emitWarning(i18n("The id of the sync key is unknown; delete it in Komga under My Account, API Keys."));
            forget();
            return;
        }
        client->deleteApiKey(keyId, [this, forget](const KomgaError &error) {
            if (error.isError() && error.kind != KomgaError::Kind::NotFound) {
                fail(KomgaFailure, i18n("cannot delete the sync key in Komga: %1", error.message));
                return;
            }
            forget();
        });
    });
}

void KoboSyncRunner::runReinstall()
{
    if (!readConf()) {
        return;
    }
    readKoboKey([this](const std::optional<std::string> &key) {
        if (!key) {
            fail(UsageError, i18n("no sync key for %1; run: kobold kobo-sync set-key --create", m_target.kobo.name));
            return;
        }
        if (!writeEndpoint(koboSyncEndpoint(m_settings->komgaUrl(), *key))) {
            return;
        }
        if (m_options.dryRun) {
            finish(Success);
            return;
        }
        m_settings->setKoboSyncInstalled(m_target.kobo.serial, true);
        m_settings->sync();
        emitLine(i18n("Komga sync installed again on %1. Eject the Kobo so that it uses it.", m_target.kobo.name));
        finish(Success);
    });
}

// --- Sideload mode -------------------------------------------------------------------------

void KoboSyncRunner::runSideload(bool enabled)
{
    if (!readConf()) {
        return;
    }
    const std::string serial = m_target.kobo.serial;
    const std::string name = m_target.kobo.name;
    std::string content = m_conf;
    const bool removesSync = enabled && m_settings->koboSyncInstalled(serial);
    if (removesSync) {
        const std::string original = m_settings->koboSyncOriginalEndpoint(serial);
        content = KoboConf::withApiEndpoint(content, original.empty() ? KoboConf::KoboStoreEndpoint : original);
    }
    content = KoboConf::withSideloadedMode(content, enabled);

    if (m_options.dryRun) {
        if (removesSync) {
            emitLine(i18n("The Komga sync would be removed from %1.", name));
        }
        emitLine(i18n("New:     SideloadedMode=%1", enabled ? "true" : "false"));
        emitLine(i18n("Dry run: %1 was not changed.", KoboConf::filePath(m_target.mountPoint)));
        finish(Success);
        return;
    }
    std::string error;
    if (content != m_conf && !KoboConf::write(m_target.mountPoint, content, &error)) {
        fail(DeviceError, error);
        return;
    }
    m_conf = content;
    if (removesSync) {
        m_settings->setKoboSyncInstalled(serial, false);
    }
    m_settings->setKoboSideloaded(serial, enabled);
    m_settings->sync();
    if (enabled) {
        if (removesSync) {
            emitLine(i18n("Komga sync removed from %1.", name));
        }
        emitLine(i18n("Sideload mode is on for %1. Eject the Kobo: it then reads its own books without an account, and Home becomes My Books.", name));
    } else {
        emitLine(i18n("Sideload mode is off for %1. Eject the Kobo so that it uses it.", name));
    }
    finish(Success);
}

// --- Keys (§4) ---------------------------------------------------------------------------

void KoboSyncRunner::runSetKey()
{
    if (m_options.pastedKey.empty() && !m_options.createKey) {
        fail(UsageError, i18n("give the new key on standard input, or pass --create"));
        return;
    }
    const std::string serial = m_target.kobo.serial;
    const std::string oldKeyId = m_settings->koboSyncKeyId(serial);
    if (m_options.dryRun) {
        emitLine(m_options.createKey ? i18n("A new Komga API key would be created for %1.", m_target.kobo.name)
                                     : i18n("The given key would be stored for %1.", m_target.kobo.name));
        finish(Success);
        return;
    }

    obtainNewKey([this, serial, oldKeyId](const std::string &key) {
        emitLine(i18n("New sync key stored for %1.", m_target.kobo.name));
        if (m_settings->koboSyncInstalled(serial)) {
            if (m_target.mountPoint.empty()) {
                emitWarning(i18n("%1 is not connected: reinstall the endpoint once it is.", m_target.kobo.name));
            } else if (!readConf() || !writeEndpoint(koboSyncEndpoint(m_settings->komgaUrl(), key))) {
                return;
            }
        }
        const std::string newKeyId = m_settings->koboSyncKeyId(serial);
        if (oldKeyId.empty() || oldKeyId == newKeyId) {
            finish(Success);
            return;
        }
        if (!m_options.deleteOldKey) {
            emitLine(i18n("The former key still exists in Komga; delete it under My Account, API Keys, or pass --delete-old."));
            finish(Success);
            return;
        }
        withMainClient([this, oldKeyId](KomgaClient *client) {
            client->deleteApiKey(oldKeyId, [this](const KomgaError &error) {
                if (error.isError() && error.kind != KomgaError::Kind::NotFound) {
                    fail(KomgaFailure, i18n("cannot delete the former key in Komga: %1", error.message));
                    return;
                }
                emitLine(i18n("The former key was deleted in Komga."));
                finish(Success);
            });
        });
    });
}

void KoboSyncRunner::runReset()
{
    const std::string keyId = m_settings->koboSyncKeyId(m_target.kobo.serial);
    if (keyId.empty()) {
        fail(UsageError, i18n("the id of the sync key of %1 is unknown; force a full sync in Komga under My Account, API Keys", m_target.kobo.name));
        return;
    }
    if (m_options.dryRun) {
        emitLine(i18n("The sync points of %1 would be deleted.", m_target.kobo.name));
        finish(Success);
        return;
    }
    withMainClient([this, keyId](KomgaClient *client) {
        client->deleteSyncPoints(keyId, [this](const KomgaError &error) {
            if (error.isError()) {
                fail(KomgaFailure, i18n("cannot reset the sync of %1: %2", m_target.kobo.name, error.message));
                return;
            }
            emitLine(i18n("%1 will download every book again at its next sync.", m_target.kobo.name));
            finish(Success);
        });
    });
}

void KoboSyncRunner::obtainNewKey(std::function<void(const std::string &key)> callback)
{
    if (!m_options.pastedKey.empty()) {
        verifyPastedKey(std::move(callback));
    } else {
        createKey(std::move(callback));
    }
}

void KoboSyncRunner::verifyPastedKey(std::function<void(const std::string &key)> callback)
{
    const std::string key = Text::trimmed(m_options.pastedKey);
    KomgaClient *client = newClient();
    client->setApiKey(key);
    client->fetchCurrentUser([this, client, key, callback = std::move(callback)](const KomgaResult<KomgaUser> &result) {
        release(client);
        if (result.error.kind == KomgaError::Kind::Unauthorized) {
            fail(KomgaFailure, i18n("Komga refused this key; it was not stored"));
            return;
        }
        if (!result.ok()) {
            fail(KomgaFailure, result.error.message);
            return;
        }
        // The id of a pasted key cannot be found from its value (§4.3).
        storeKey(key, std::string(), [key, callback]() {
            callback(key);
        });
    });
}

void KoboSyncRunner::createKey(std::function<void(const std::string &key)> callback)
{
    m_keyCallback = std::move(callback);
    m_keyComment = i18nc("@info API key comment: Kobo name, serial number", "Kobold – %1 (%2)", m_target.kobo.name, m_target.kobo.serial);
    withMainClient([this](KomgaClient *client) {
        client->fetchCurrentUser([this, client](const KomgaResult<KomgaUser> &result) {
            if (!result.ok()) {
                fail(KomgaFailure, result.error.message);
                return;
            }
            StringList missing;
            for (const std::string &role : RequiredRoles) {
                if (!contains(result.value.roles, role)) {
                    missing.push_back(role);
                }
            }
            if (!missing.empty()) {
                fail(KomgaFailure,
                     i18n("the Komga user %1 lacks the role %2 needed for Kobo sync; an administrator can grant it in Komga",
                          result.value.email,
                          Text::join(missing, ", ")));
                return;
            }
            requestKey(client, 1, false);
        });
    });
}

void KoboSyncRunner::requestKey(KomgaClient *client, int attempt, bool withCredentials)
{
    const std::string comment = attempt == 1 ? m_keyComment : formatted("%1 (%2)", m_keyComment, std::to_string(attempt));
    client->createApiKey(comment, [this, client, attempt, withCredentials](const KomgaResult<KomgaApiKey> &result) {
        if (result.error.kind == KomgaError::Kind::Unauthorized) {
            if (withCredentials) {
                release(client);
                fail(KomgaFailure, i18n("Komga refused the email and password"));
                return;
            }
            credentialsNeeded();
            return;
        }
        if (result.error.kind == KomgaError::Kind::Http && result.error.httpStatus == 400 && attempt < MaxCommentAttempts) {
            requestKey(client, attempt + 1, withCredentials);
            return;
        }
        if (withCredentials) {
            release(client);
        }
        if (!result.ok()) {
            fail(KomgaFailure, i18n("cannot create a Komga API key: %1", result.error.message));
            return;
        }
        emitLine(i18n("Komga API key \"%1\" created.", result.value.comment.empty() ? m_keyComment : result.value.comment));
        const std::string key = result.value.key;
        storeKey(key, result.value.id, [this, key]() {
            auto callback = std::move(m_keyCallback);
            m_keyCallback = nullptr;
            callback(key);
        });
    });
}

void KoboSyncRunner::provideCredentials(const std::string &email, const std::string &password)
{
    if (!m_keyCallback || m_finished) {
        return;
    }
    KomgaClient *client = newClient();
    client->setBasicCredentials(email, password);
    requestKey(client, 1, true);
}

void KoboSyncRunner::cancelCredentials()
{
    if (m_keyCallback && !m_finished) {
        m_keyCallback = nullptr;
        fail(KomgaFailure, i18n("no Komga API key was created"));
    }
}

void KoboSyncRunner::storeKey(const std::string &key, const std::string &keyId, std::function<void()> callback)
{
    koboKeyStore()->write(key, [this, keyId, callback = std::move(callback)](const ApiKeyStore::Result &result) {
        if (result.status != ApiKeyStore::Result::Status::Ok) {
            fail(UsageError, i18n("cannot store the sync key: %1", result.errorString));
            return;
        }
        m_settings->setKoboSyncKeyId(m_target.kobo.serial, keyId);
        m_settings->sync();
        m_status.keyId = keyId;
        callback();
    });
}

void KoboSyncRunner::readKoboKey(std::function<void(const std::optional<std::string> &key)> callback)
{
    koboKeyStore()->read([this, callback = std::move(callback)](const ApiKeyStore::Result &result) {
        switch (result.status) {
        case ApiKeyStore::Result::Status::Ok:
            callback(result.apiKey);
            break;
        case ApiKeyStore::Result::Status::NotFound:
            callback(std::nullopt);
            break;
        case ApiKeyStore::Result::Status::Error:
            fail(UsageError, result.errorString);
            break;
        }
    });
}

// --- Helpers -----------------------------------------------------------------------------

bool KoboSyncRunner::readConf()
{
    const KoboConf::ReadResult result = KoboConf::read(m_target.mountPoint);
    if (!result.ok) {
        fail(DeviceError, result.errorString);
        return false;
    }
    m_conf = result.content;
    return true;
}

bool KoboSyncRunner::writeEndpoint(const std::string &value)
{
    const std::optional<std::string> current = KoboConf::apiEndpoint(m_conf);
    if (m_options.dryRun) {
        emitLine(i18n("Current: api_endpoint=%1", current ? maskKoboSyncEndpoint(*current) : i18nc("@info no endpoint", "none")));
        emitLine(i18n("New:     api_endpoint=%1", maskKoboSyncEndpoint(value)));
        emitLine(i18n("Dry run: %1 was not changed.", KoboConf::filePath(m_target.mountPoint)));
        return true;
    }
    std::string error;
    std::string content = KoboConf::withApiEndpoint(m_conf, value);
    // The Komga sync and the sideload mode exclude each other: a Kobo that syncs with Komga is
    // not in sideload mode.
    if (contains(value, KoboPath) && KoboConf::sideloadedMode(content)) {
        content = KoboConf::withSideloadedMode(content, false);
        m_settings->setKoboSideloaded(m_target.kobo.serial, false);
        emitLine(i18n("Sideload mode turned off on %1: it cannot be used with the Komga sync.", m_target.kobo.name));
    }
    if (content != m_conf && !KoboConf::write(m_target.mountPoint, content, &error)) {
        fail(DeviceError, error);
        return false;
    }
    m_conf = content;
    return true;
}

void KoboSyncRunner::withMainClient(std::function<void(KomgaClient *client)> callback)
{
    openKomgaSession(
        m_lifetime,
        m_settings,
        m_apiKeyStore,
        m_httpClient,
        [this, callback = std::move(callback)](const std::shared_ptr<KomgaClient> &client) {
            m_clients.push_back(client);
            callback(client.get());
        },
        [this](int exitCode, const std::string &message) {
            fail(exitCode, message);
        });
}

KomgaClient *KoboSyncRunner::newClient()
{
    const auto client = std::make_shared<KomgaClient>(m_httpClient);
    client->setBaseUrl(m_settings->komgaUrl());
    m_clients.push_back(client);
    return client.get();
}

void KoboSyncRunner::release(KomgaClient *client)
{
    // Called from the client's own answers: it is destroyed after they return.
    m_lifetime.later([this, client]() {
        std::erase_if(m_clients, [client](const std::shared_ptr<KomgaClient> &item) {
            return item.get() == client;
        });
    });
}

ApiKeyStore *KoboSyncRunner::koboKeyStore()
{
    if (!m_koboKeyStore) {
        m_koboKeyStore = m_keyStoreFactory(m_target.kobo.serial);
    }
    return m_koboKeyStore.get();
}

void KoboSyncRunner::finish(int exitCode)
{
    if (m_finished) {
        return;
    }
    m_finished = true;
    finished(exitCode);
}

void KoboSyncRunner::fail(int exitCode, const std::string &message)
{
    if (m_finished) {
        return;
    }
    emitError(message);
    finish(exitCode);
}

} // namespace Kobold
