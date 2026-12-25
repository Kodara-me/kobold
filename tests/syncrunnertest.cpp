// SPDX-License-Identifier: MIT

#include "exitcode.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/json.h"
#include "base/text.h"
#include "base/httpclient.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <map>
#include <string>
#include "support/fakehttpserver.h"
#include "kobobooks.h"
#include "kobotarget.h"
#include "memorykeystore.h"
#include "selectionstore.h"
#include "settings.h"
#include "syncrunner.h"


using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
std::string pdfJson(const std::string &id, const std::string &title)
{
    const Json book = Json::object({
        {"id", id},
        {"name", title},
        {"seriesId", "SER"},
        {"seriesTitle", "Series"},
        {"fileHash", "h"},
        {"sizeBytes", 10},
        {"media", Json::object({{"mediaType", "application/pdf"}, {"status", "READY"}})},
        {"metadata",
         Json::object({{"title", title},
                     {"authors", Json{Json::object({{"name", "Author"}, {"role", "writer"}})}}})},
    });
    return toCompactJson(book);
}

}

// The sync runner and removal confirmations on the command line (SPEC-UNSYNC.md §5).
Files::TemporaryFolder m_dir;
std::string m_kobo;
std::map<std::string, std::string> m_keys;
std::unique_ptr<FakeHttpServer> m_server;
std::unique_ptr<HttpClient> m_httpClient;
std::unique_ptr<Settings> m_settings;
std::unique_ptr<MemoryKeyStore> m_keyStore;

struct Run {
    int exitCode = -1;
    StringList output;
};

Run run(SyncRunner::Options options)
{
    SyncRunner runner(m_settings.get(), m_keyStore.get(), m_httpClient.get());
    Run result;
    runner.output.connect([&result](Runner::OutputKind, const std::string &text) {
        result.output.push_back(text);
    });
    runner.finished.connect([&result](int code) {
        result.exitCode = code;
    });
    options.devicePath = m_kobo;
    runner.run(options);
    if (!waitFor([&result]() {
            return result.exitCode >= 0;
        })) {
        std::cout << "      the sync did not finish" << std::endl;
    }
    return result;
}

void select(const StringList &bookIds)
{
    const KoboTarget target = resolveSelectionTarget(m_settings.get(), std::string(), m_kobo);
    CHECK_WITH(target.ok, target.errorString);
    Files::remove(target.selectionPath());
    SelectionStore store(target.selectionPath());
    CHECK(store.load());
    for (const std::string &id : bookIds) {
        store.add(id);
    }
    CHECK(store.save());
}

SETUP_ONCE
{
    // The runner checks kepubify before anything else; these tests only sync PDF books, so a
    // stand-in that reports its version is enough (CI has no kepubify).
    const std::string bin = m_dir.filePath("bin");
    Files::createFolders(bin);
    writeProgram(bin + "/kepubify", "#!/bin/sh\necho kepubify v4.0.4\n");
    setEnvironment("PATH", std::string(bin + ':' + Files::environment("PATH")));
}

SETUP
{
    Files::removeAll((Files::dataFolder() + "/kobold"));
    m_kobo = m_dir.filePath("KOBOeReader");
    Files::removeAll(m_kobo);
    writeFile(m_kobo + "/.kobo/KoboReader.sqlite", std::string());
    writeFile(m_kobo + "/.kobo/version", "N1,1,2,3,4,00000000-0000-0000-0000-000000000386\n");
    setEnvironment("KOBOLD_MEDIA_ROOT", m_dir.filePath("none"));

    m_server = std::make_unique<FakeHttpServer>();
    m_server->setResponse("GET /api/v2/users/me", {200, R"({"id": "U", "email": "reader@example.com"})"});
    for (const char *id : {"P1", "P2"}) {
        const std::string bookId = id;
        m_server->setResponse("GET /api/v1/books/" + std::string(id), {200, pdfJson(bookId, "Paper " + bookId)});
        m_server->setResponse("GET /api/v1/books/" + std::string(id) + "/file", {200, "%PDF-1.7", "application/pdf"});
    }

    Files::remove(m_dir.filePath("koboldrc"));
    m_settings = std::make_unique<Settings>(m_dir.filePath("koboldrc"));
    std::string error;
    CHECK(m_settings->setKomgaUrl(m_server->url().toString(), &error));
    m_httpClient = std::make_unique<HttpClient>();
    m_keys = {{"main", "KEY"}};
    m_keyStore = std::make_unique<MemoryKeyStore>(&m_keys, "main");

    select({"P1", "P2"});
    SyncRunner::Options options;
    options.removeDeselected = true;
    EQUAL(run(options).exitCode, int(Success));
    CHECK(Files::exists(m_kobo + "/kobold/Author - Paper P1.pdf"));
}

CLEANUP
{
    m_keyStore.reset();
    m_httpClient.reset();
    m_settings.reset();
    m_server.reset();
}

// UAC 7: the dry run lists each question with its default answer.
TEST(dryRunListsQuestions)
{
    select({"P2"});
    SyncRunner::Options options;
    options.dryRun = true;
    const Run result = run(options);
    EQUAL(result.exitCode, int(Success));
    const std::string output = Text::join(result.output, "\n");
    CHECK_WITH(contains(output, "Removals to confirm"), output);
    CHECK(contains(output, "Paper P1: left the selection; Komga still has it (Remove)"));
}

// UAC 6: without answers given in advance, nothing is removed and the book is listed.
TEST(nothingRemovedWithoutAnswers)
{
    select({"P2"});
    SyncRunner::Options options;
    options.removeDeselected = false;
    const Run result = run(options);
    EQUAL(result.exitCode, int(Success));
    CHECK(Files::exists(m_kobo + "/kobold/Author - Paper P1.pdf"));
    CHECK(contains(Text::join(result.output, "\n"), "Left on the Kobo for now"));

    options.removeDeselected = true;
    EQUAL(run(options).exitCode, int(Success));
    CHECK(!Files::exists(m_kobo + "/kobold/Author - Paper P1.pdf"));
}

// KBAC 6: with Back up before each sync on, a sync starts with a backup.
TEST(backsUpBeforeSync)
{
    const KoboBooks books(m_kobo, "N1");
    CHECK(books.backups().empty());
    SyncRunner::Options options;
    options.dryRun = true;
    m_settings->setBackupBeforeSync("N1", true);
    EQUAL(run(options).exitCode, int(Success));
    CHECK(books.backups().empty());

    options.dryRun = false;
    const Run result = run(options);
    EQUAL(result.exitCode, int(Success));
    EQUAL(books.backups().size(), 1);
    CHECK(contains(Text::join(result.output, "\n"), "Database backed up to"));
}

TEST_MAIN
