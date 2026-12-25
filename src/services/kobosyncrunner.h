// SPDX-License-Identifier: MIT

#pragma once

#include "kobotarget.h"
#include "base/eventloop.h"
#include "base/text.h"
#include "base/url.h"

#include <string>
#include <vector>
#include "komgaclient.h"
#include "runner.h"

#include <functional>
#include <memory>
#include <optional>


namespace Kobold
{
class ApiKeyStore;
class HttpClient;
class Settings;

// State of the Komga Kobo sync endpoint on a Kobo (SPEC-KOBO-SYNC.md §6).
enum class KoboSyncState {
    NotInstalled,
    // Installed, but the Kobo is not connected: nothing can be checked.
    NotConnected,
    Ok,
    Missing,
    Different,
    NoKey,
    KeyRefused,
    // Komga could not be reached; the file part was checked and is fine.
    Unknown,
};

struct KoboSyncStatus {
    KoboSyncState state = KoboSyncState::NotInstalled;
    // api_endpoint on the Kobo with the key masked, empty when unknown or absent.
    std::string endpoint;
    // The message of SPEC-KOBO-SYNC.md §6, empty when there is nothing to report.
    std::string message;
    std::string keyId;

    // A problem the user should fix (Reinstall or Change Key).
    bool needsAction() const;
    // Reinstall fixes it; otherwise the key must be changed first.
    bool reinstallFixes() const;
};

// <Komga URL>/kobo/<key> (SPEC-KOBO-SYNC.md §5.1).
std::string koboSyncEndpoint(const Url &komgaUrl, const std::string &key);
// The endpoint with its key replaced by ****.
std::string maskKoboSyncEndpoint(const std::string &endpoint);
// State from the file alone: Ok, Missing or Different.
KoboSyncState koboSyncFileState(const std::optional<std::string> &current, const std::string &expected);

// `kobold kobo-sync status|install|uninstall|reinstall|set-key|reset` and the same actions
// in the application (SPEC-KOBO-SYNC.md §4–§7).
class KoboSyncRunner : public Runner
{
public:
    enum class Action {
        Status,
        Install,
        Uninstall,
        Reinstall,
        SetKey,
        Reset,
        // Sideload mode: the Kobo reads its own books without an account and does not sync.
        // Exclusive with the Komga sync: turning it on removes the sync, installing the sync
        // turns it off.
        SideloadOn,
        SideloadOff,
    };

    struct Options {
        Action action = Action::Status;
        bool dryRun = false;
        // Empty: detect the Kobo.
        std::string devicePath;
        // --kobo: name or serial number.
        std::string kobo;
        // A key given by the user (install --key-from-stdin, set-key).
        std::string pastedKey;
        // set-key --create
        bool createKey = false;
        // set-key --delete-old
        bool deleteOldKey = false;
        // uninstall --delete-key
        bool deleteKey = false;
    };

    // Creates the keychain store of a Kobo's sync key; tests replace it.
    using KeyStoreFactory = std::function<std::unique_ptr<ApiKeyStore>(const std::string &serial)>;

    KoboSyncRunner(Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient);

    ~KoboSyncRunner();
    void setKeyStoreFactory(KeyStoreFactory factory);

    // Emits finished() exactly once, possibly after credentialsNeeded().
    void run(const Options &options);

    // After credentialsNeeded(): creates the key with HTTP basic authentication. The
    // password is used for that one request and not kept.
    void provideCredentials(const std::string &email, const std::string &password);
    void cancelCredentials();

    // The status found by the last Status run.
    KoboSyncStatus status() const;
    // The Kobo the last run worked on.
    KnownKobo kobo() const;

    // Signals.
    // Komga refused to create a key with the API key: ask for the email and password.
    Signal<> credentialsNeeded;

private:
    void runStatus();
    void runInstall();
    void runUninstall();
    void runReinstall();
    void runSetKey();
    void runReset();
    void runSideload(bool enabled);

    // Reads the conf of the connected Kobo into m_conf; fails the run when it cannot.
    bool readConf();
    // Writes api_endpoint=value (or prints it in a dry run).
    bool writeEndpoint(const std::string &value);
    // The Kobo's key from the keychain; std::nullopt (and the run failed) on keychain error.
    void readKoboKey(std::function<void(const std::optional<std::string> &key)> callback);
    // A new key: the pasted one (checked) or a created one. Stores it with its id.
    void obtainNewKey(std::function<void(const std::string &key)> callback);
    void verifyPastedKey(std::function<void(const std::string &key)> callback);
    void createKey(std::function<void(const std::string &key)> callback);
    void requestKey(KomgaClient *client, int attempt, bool withCredentials);
    void storeKey(const std::string &key, const std::string &keyId, std::function<void()> callback);
    void withMainClient(std::function<void(KomgaClient *client)> callback);
    // Lives as long as the runner, or until release().
    KomgaClient *newClient();
    // Destroys a client, and the credentials it holds, on the next turn of the loop.
    void release(KomgaClient *client);
    ApiKeyStore *koboKeyStore();

    void finish(int exitCode);
    void fail(int exitCode, const std::string &message);

    Settings *m_settings;
    ApiKeyStore *m_apiKeyStore;
    HttpClient *m_httpClient;
    KeyStoreFactory m_keyStoreFactory;
    // Store of the current Kobo's key, created on first use in a run.
    std::unique_ptr<ApiKeyStore> m_koboKeyStore;
    std::vector<std::shared_ptr<KomgaClient>> m_clients;
    Options m_options;
    KoboTarget m_target;
    std::string m_conf;
    KoboSyncStatus m_status;
    bool m_finished = false;

    // Pending key creation, while credentials are asked.
    std::function<void(const std::string &key)> m_keyCallback;
    std::string m_keyComment;
};

} // namespace Kobold
