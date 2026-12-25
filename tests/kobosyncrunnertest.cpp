// SPDX-License-Identifier: MIT

#include "apikeystore.h"
#include "base/containers.h"
#include "base/eventloop.h"
#include "base/files.h"
#include "base/json.h"
#include "base/text.h"
#include "base/httpclient.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <map>
#include <string>
#include "exitcode.h"
#include "support/fakehttpserver.h"
#include "koboconf.h"
#include "kobosyncrunner.h"
#include "memorykeystore.h"
#include "settings.h"


using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
const std::string MainKey = "MAINKEY";
const std::string KoboKey = "KOBOKEY1";
const std::string Conf = "[OneStoreServices]\napi_endpoint=https://storeapi.kobo.com\nimage_host=//cdn.kobo.com/book-images/\n\n[PowerOptions]\nA=1\n";

bool isBasic(const FakeHttpServer::Request &request)
{
    return valueOf(request.headers, "authorization").starts_with("Basic ");
}
}

Files::TemporaryFolder m_dir;
std::string m_kobo;
std::map<std::string, std::string> m_keys;
StringList m_roles{"FILE_DOWNLOAD", "KOBO_SYNC"};
bool m_mainKeyCreates = true;
std::unique_ptr<FakeHttpServer> m_server;
std::unique_ptr<HttpClient> m_httpClient;
std::unique_ptr<Settings> m_settings;
std::unique_ptr<MemoryKeyStore> m_mainStore;
int m_created = 0;

struct Run {
    int exitCode = -1;
    StringList output;
    KoboSyncStatus status;
};

Run run(KoboSyncRunner::Options options, const std::function<void(KoboSyncRunner *)> &onCredentials = {})
{
    KoboSyncRunner runner(m_settings.get(), m_mainStore.get(), m_httpClient.get());
    runner.setKeyStoreFactory([](const std::string &serial) {
        return std::make_unique<MemoryKeyStore>(&m_keys, ApiKeyStore::koboSyncKey(serial));
    });
    Run result;
    runner.output.connect([&result](Runner::OutputKind, const std::string &text) {
        result.output.push_back(text);
    });
    runner.finished.connect([&result](int code) {
        result.exitCode = code;
    });
    runner.credentialsNeeded.connect([&runner, &onCredentials]() {
        if (onCredentials) {
            onCredentials(&runner);
        } else {
            runner.cancelCredentials();
        }
    });
    runner.run(options);
    if (!waitFor([&result]() {
            return result.exitCode >= 0;
        })) {
        std::cout << "      the runner did not finish" << std::endl;
    }
    result.status = runner.status();
    return result;
}

KoboSyncRunner::Options options(KoboSyncRunner::Action action, bool dryRun = false)
{
    KoboSyncRunner::Options o;
    o.action = action;
    o.dryRun = dryRun;
    o.devicePath = m_kobo;
    return o;
}

std::optional<std::string> endpoint()
{
    return KoboConf::apiEndpoint(readFile(KoboConf::filePath(m_kobo)));
}

std::string expected(const std::string &key)
{
    return koboSyncEndpoint(m_server->url(), key);
}

bool isStored(const std::string &key)
{
    return std::any_of(m_keys.begin(), m_keys.end(), [&key](const auto &entry) {
        return entry.second == key;
    });
}

SETUP
{
    m_kobo = m_dir.filePath("KOBOeReader");
    Files::removeAll(m_kobo);
    writeFile(m_kobo + "/.kobo/KoboReader.sqlite", std::string());
    writeFile(m_kobo + "/.kobo/version", "N1,1,2,3,4,00000000-0000-0000-0000-000000000386\n");
    writeFile(KoboConf::filePath(m_kobo), Conf);
    setEnvironment("KOBOLD_MEDIA_ROOT", m_dir.filePath("none"));

    m_keys.clear();
    m_created = 0;
    m_mainKeyCreates = true;
    m_roles = {"FILE_DOWNLOAD", "KOBO_SYNC"};
    m_server = std::make_unique<FakeHttpServer>();
    m_server->setHandler("GET /api/v2/users/me", [](const FakeHttpServer::Request &request) {
        const std::string key = valueOf(request.headers, "x-api-key");
        if (key != MainKey && !isStored(key)) {
            return FakeHttpServer::Response{401, std::string()};
        }
        const std::string roles = toCompactJson(Json(m_roles));
        return FakeHttpServer::Response{200, R"({"id": "U", "email": "reader@example.com", "roles": )" + roles + "}"};
    });
    m_server->setHandler("POST /api/v2/users/me/api-keys", [](const FakeHttpServer::Request &request) {
        if (!m_mainKeyCreates && !isBasic(request)) {
            return FakeHttpServer::Response{403, std::string()};
        }
        ++m_created;
        const std::string n = std::to_string(m_created);
        return FakeHttpServer::Response{200, R"({"id": "ID)" + n + R"(", "comment": "c", "key": "KOBOKEY)" + n + R"("})"};
    });
    m_server->setResponse("DELETE /api/v2/users/me/api-keys/ID1", {204, std::string()});
    m_server->setResponse("DELETE /api/v1/syncpoints/me", {204, std::string()});

    Files::remove(m_dir.filePath("koboldrc"));
    m_settings = std::make_unique<Settings>(m_dir.filePath("koboldrc"));
    std::string error;
    CHECK(m_settings->setKomgaUrl(m_server->url().toString(), &error));
    m_httpClient = std::make_unique<HttpClient>();
    m_mainStore = std::make_unique<MemoryKeyStore>(&m_keys, "main");
    m_keys["main"] = MainKey;
}

CLEANUP
{
    m_mainStore.reset();
    m_httpClient.reset();
    m_settings.reset();
    m_server.reset();
}

// KAC 1.
TEST(dryRunChangesNothing)
{
    const Run result = run(options(KoboSyncRunner::Action::Install, true));
    EQUAL(result.exitCode, int(Success));
    EQUAL(readFile(KoboConf::filePath(m_kobo)), Conf);
    EQUAL(m_created, 0);
    CHECK(!Files::exists(KoboConf::originalCopyPath(m_kobo)));
    CHECK(contains(Text::join(result.output, "\n"), "api_endpoint=https://storeapi.kobo.com"));
    CHECK(!m_settings->koboSyncInstalled("N1"));
}

// KAC 4.
TEST(installCreatesAndStoresTheKey)
{
    const Run result = run(options(KoboSyncRunner::Action::Install));
    EQUAL(result.exitCode, int(Success));
    EQUAL(m_created, 1);
    EQUAL(valueOf(m_keys, ApiKeyStore::koboSyncKey("N1")), KoboKey);
    EQUAL(m_settings->koboSyncKeyId("N1"), "ID1");
    CHECK(m_settings->koboSyncInstalled("N1"));
    EQUAL(m_settings->koboSyncOriginalEndpoint("N1"), "https://storeapi.kobo.com");
    EQUAL(endpoint(), expected(KoboKey));
    for (const std::string &line : result.output) {
        CHECK_WITH(!contains(line, KoboKey), line);
    }
    const Json body = parseJson(m_server->requests().back().body).value.value_or(Json());
    EQUAL(JsonValue::text(body, "comment"), "Kobold – Clara 2E (N1)");
}

// KAC 5: basic authentication when the API key cannot create keys; no password kept.
TEST(asksForCredentials)
{
    m_mainKeyCreates = false;
    const Run result = run(options(KoboSyncRunner::Action::Install), [](KoboSyncRunner *runner) {
        runner->provideCredentials("reader@example.com", "hunter2");
    });
    EQUAL(result.exitCode, int(Success));
    CHECK(isBasic(m_server->requests().back()));
    EQUAL(endpoint(), expected(KoboKey));
    m_settings->sync();
    CHECK(!contains(readFile(m_dir.filePath("koboldrc")), "hunter2"));
    CHECK(!isStored("hunter2"));
}

TEST(cancelledCredentialsCreateNothing)
{
    m_mainKeyCreates = false;
    const Run result = run(options(KoboSyncRunner::Action::Install));
    EQUAL(result.exitCode, int(KomgaFailure));
    EQUAL(readFile(KoboConf::filePath(m_kobo)), Conf);
}

// KAC 6.
TEST(missingRoleStops)
{
    m_roles = {"FILE_DOWNLOAD"};
    const Run result = run(options(KoboSyncRunner::Action::Install));
    EQUAL(result.exitCode, int(KomgaFailure));
    EQUAL(m_created, 0);
    CHECK(contains(Text::join(result.output, "\n"), "KOBO_SYNC"));
    EQUAL(readFile(KoboConf::filePath(m_kobo)), Conf);
}

// KAC 7.
TEST(uninstallRestoresTheOriginal)
{
    writeFile(KoboConf::filePath(m_kobo), "[OneStoreServices]\napi_endpoint=https://other.example\n");
    EQUAL(run(options(KoboSyncRunner::Action::Install)).exitCode, int(Success));
    EQUAL(run(options(KoboSyncRunner::Action::Uninstall)).exitCode, int(Success));
    EQUAL(endpoint(), "https://other.example");
    CHECK(!m_settings->koboSyncInstalled("N1"));
    CHECK(contains(m_keys, ApiKeyStore::koboSyncKey("N1")));

    // Without a saved value (the file had no api_endpoint line): the Kobo Store.
    m_settings->setKoboSyncOriginalEndpoint("N1", std::string());
    writeFile(KoboConf::filePath(m_kobo), "[PowerOptions]\nA=1\n");
    EQUAL(run(options(KoboSyncRunner::Action::Install)).exitCode, int(Success));
    KoboSyncRunner::Options uninstall = options(KoboSyncRunner::Action::Uninstall);
    uninstall.deleteKey = true;
    EQUAL(run(uninstall).exitCode, int(Success));
    EQUAL(endpoint(), "https://storeapi.kobo.com");
    CHECK(!contains(m_keys, ApiKeyStore::koboSyncKey("N1")));
    EQUAL(m_server->requests().back().method, std::string("DELETE"));
}

// KAC 8: a firmware update puts the Kobo Store back.
TEST(statusFindsAMissingEndpoint)
{
    EQUAL(run(options(KoboSyncRunner::Action::Install)).exitCode, int(Success));
    EQUAL(run(options(KoboSyncRunner::Action::Status)).status.state, KoboSyncState::Ok);

    writeFile(KoboConf::filePath(m_kobo), Conf);
    const Run missing = run(options(KoboSyncRunner::Action::Status));
    EQUAL(missing.exitCode, int(PartialFailure));
    EQUAL(missing.status.state, KoboSyncState::Missing);
    CHECK(missing.status.reinstallFixes());

    EQUAL(run(options(KoboSyncRunner::Action::Reinstall)).exitCode, int(Success));
    EQUAL(run(options(KoboSyncRunner::Action::Status)).status.state, KoboSyncState::Ok);
    EQUAL(m_created, 1);
}

TEST(statusFindsAnotherEndpoint)
{
    EQUAL(run(options(KoboSyncRunner::Action::Install)).exitCode, int(Success));
    writeFile(KoboConf::filePath(m_kobo), "[OneStoreServices]\napi_endpoint=https://elsewhere/kobo/X\n");
    EQUAL(run(options(KoboSyncRunner::Action::Status)).status.state, KoboSyncState::Different);
}

// KAC 9.
TEST(statusFindsARefusedKey)
{
    EQUAL(run(options(KoboSyncRunner::Action::Install)).exitCode, int(Success));
    m_server->setHandler("GET /api/v2/users/me", [](const FakeHttpServer::Request &) {
        return FakeHttpServer::Response{401, std::string()};
    });
    const Run result = run(options(KoboSyncRunner::Action::Status));
    EQUAL(result.status.state, KoboSyncState::KeyRefused);
    CHECK(!result.status.reinstallFixes());
}

TEST(statusFindsAMissingKey)
{
    EQUAL(run(options(KoboSyncRunner::Action::Install)).exitCode, int(Success));
    m_keys.erase(ApiKeyStore::koboSyncKey("N1"));
    EQUAL(run(options(KoboSyncRunner::Action::Status)).status.state, KoboSyncState::NoKey);
}

TEST(notInstalledIsFine)
{
    const Run result = run(options(KoboSyncRunner::Action::Status));
    EQUAL(result.exitCode, int(Success));
    EQUAL(result.status.state, KoboSyncState::NotInstalled);
}

// KAC 12.
TEST(setKeyRewritesAndDeletesTheFormerKey)
{
    EQUAL(run(options(KoboSyncRunner::Action::Install)).exitCode, int(Success));
    KoboSyncRunner::Options setKey = options(KoboSyncRunner::Action::SetKey);
    setKey.createKey = true;
    setKey.deleteOldKey = true;
    EQUAL(run(setKey).exitCode, int(Success));
    EQUAL(endpoint(), expected("KOBOKEY2"));
    EQUAL(m_settings->koboSyncKeyId("N1"), "ID2");
    const FakeHttpServer::Request &last = m_server->requests().back();
    EQUAL(last.method, std::string("DELETE"));
    EQUAL(last.target, std::string("/api/v2/users/me/api-keys/ID1"));
}

TEST(pastedKeyIsChecked)
{
    KoboSyncRunner::Options install = options(KoboSyncRunner::Action::Install);
    install.pastedKey = "WRONG";
    EQUAL(run(install).exitCode, int(KomgaFailure));
    EQUAL(readFile(KoboConf::filePath(m_kobo)), Conf);
}

// KAC 13.
TEST(resetDeletesTheSyncPoints)
{
    EQUAL(run(options(KoboSyncRunner::Action::Install)).exitCode, int(Success));
    EQUAL(run(options(KoboSyncRunner::Action::Reset)).exitCode, int(Success));
    EQUAL(m_server->requests().back().target, std::string("/api/v1/syncpoints/me?key_id=ID1"));
}

TEST(endpointHelpers)
{
    EQUAL(koboSyncEndpoint(Url::parse("https://komga.test/"), "K"), "https://komga.test/kobo/K");
    EQUAL(maskKoboSyncEndpoint("https://komga.test/kobo/K"), "https://komga.test/kobo/****");
    EQUAL(koboSyncFileState(std::nullopt, "x"), KoboSyncState::Missing);
    EQUAL(koboSyncFileState("https://storeapi.kobo.com", "x"), KoboSyncState::Missing);
    EQUAL(koboSyncFileState("y", "x"), KoboSyncState::Different);
    EQUAL(koboSyncFileState("x", "x"), KoboSyncState::Ok);
}

TEST_MAIN
