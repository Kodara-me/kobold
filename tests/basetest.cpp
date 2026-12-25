// SPDX-License-Identifier: MIT

#include "base/archive.h"
#include "base/database.h"
#include "base/image.h"
#include "base/logging.h"
#include "base/xml.h"
#include "base/checksum.h"
#include "base/configfile.h"
#include "base/datetime.h"
#include "base/files.h"
#include "base/httpclient.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/processrunner.h"
#include "support/check.h"
#include "support/png.h"
#include "support/testfiles.h"
#include "support/fakehttpserver.h"

#include <sys/stat.h>

#include <thread>

using namespace Kobold;
using namespace Kobold::Testing;
using namespace std::chrono_literals;

TEST(textKeepsWholeCharacters)
{
    EQUAL(Text::trimmed("\u00a0 é b\t\n"), "é b");
    EQUAL(Text::trimmed(" \n "), "");
    EQUAL(Text::simplified("  a \n b\u00a0c "), "a b c");
    EQUAL(Text::left("éàü", 2), "éà");
    EQUAL(Text::length("éàü"), 3);
    EQUAL(Text::padded("é", 3), "é  ");
    EQUAL(Text::fromCharacters(Text::toCharacters("aé漢😀")), "aé漢😀");
    // A name read from a disk can be anything.
    EQUAL(Text::trimmed("a\xff"), "a\uFFFD");
}

TEST(textIgnoresCaseInEveryAlphabet)
{
    CHECK(Text::equalsIgnoringCase("ÉTÉ", "été"));
    CHECK(Text::containsIgnoringCase("Le Château", "CHÂ"));
    CHECK(Text::endsWithIgnoringCase("Tome 1.EPUB", ".epub"));
    CHECK(!Text::endsWithIgnoringCase("b", "epub"));
}

TEST(textSplitsAndJoins)
{
    EQUAL(Text::split("a,,b", ','), (StringList{"a", "", "b"}));
    EQUAL(Text::split("", ','), StringList{""});
    EQUAL(Text::splitNonEmpty(",a,,b,", ','), (StringList{"a", "b"}));
    EQUAL(Text::join({"a", "b"}, ", "), "a, b");
    EQUAL(Text::replaced("aaa", "a", "aa"), "aaaaaa");
}

TEST(numbersAreWholeTexts)
{
    EQUAL(Text::toInteger(" 42 "), std::optional<std::int64_t>(42));
    EQUAL(Text::toInteger("+7"), std::optional<std::int64_t>(7));
    CHECK(!Text::toInteger("4a") && !Text::toInteger("") && !Text::toInteger("+-4"));
    EQUAL(Text::toDouble("2.5"), std::optional<double>(2.5));
    CHECK(!Text::toDouble("2,5"));
    EQUAL(Text::fromDouble(3), "3");
    EQUAL(Text::fromDouble(2.50), "2.5");
    EQUAL(Text::dataSize(12), "12 bytes");
    EQUAL(Text::dataSize(1069), "1.04 KiB");
    EQUAL(Text::dataSize(std::int64_t(5) << 30, 1), "5.0 GiB");
    CHECK(Text::compareVersions("10.2.0", "9.10") > 0);
    CHECK(Text::compareVersions("4.0", "4.0.4") < 0);
}

TEST(encodings)
{
    EQUAL(Text::percentEncoded("../users/é"), "..%2Fusers%2F%C3%A9");
    EQUAL(Text::percentDecoded("a%20b%"), "a b%");
    EQUAL(Text::base64("a:b"), "YTpi");
    EQUAL(Text::fromBase64("YTpi"), std::optional<std::string>("a:b"));
    CHECK(!Text::fromBase64("Y?=="));
}

TEST(argumentsAreNotSearchedForPlaceholders)
{
    EQUAL(i18n("%2 then %1", "%2", 5), "5 then %2");
    EQUAL(i18n("100% of %1", "x"), "100% of x");
    EQUAL(i18np("%1 book of %2", "%1 books of %2", 1, "A"), "1 book of A");
    EQUAL(i18np("%1 book of %2", "%1 books of %2", 3, "A"), "3 books of A");
    EQUAL(i18nc("@label", "Name"), "Name");
}

TEST(datesKeepMilliseconds)
{
    const DateTime time = DateTime::fromIso("2026-09-01T10:00:00.250Z");
    CHECK(time.isValid());
    EQUAL(time.toIsoWithMilliseconds(), "2026-09-01T10:00:00.250Z");
    EQUAL(time.toIso(), "2026-09-01T10:00:00Z");
    EQUAL(time.toStamp(), "20260901-100000250");
    EQUAL(DateTime::fromStamp("20260901-100000250"), time);
    EQUAL(DateTime::fromIso("2026-09-01T12:00:00.250+02:00"), time);
    EQUAL(DateTime::fromIso("2026-09-01T10:00:00").toIso(), "2026-09-01T10:00:00Z");
    CHECK(!DateTime::fromIso("2026-02-30T10:00:00Z").isValid());
    CHECK(!DateTime::fromIso("soon").isValid() && !DateTime::fromIso("").isValid());
    EQUAL(time.plusDays(-1).secondsTo(time), 86400);
    EQUAL(DateTime::fromMilliseconds(-1).toIsoWithMilliseconds(), "1969-12-31T23:59:59.999Z");
    EQUAL(Date::fromIso("2026-09-01").toIso(), "2026-09-01");
    CHECK(!Date::fromIso("2026-13-01").isValid() && !Date().isValid());
}

TEST(pathsAreText)
{
    EQUAL(Files::joined("/a/", "b"), "/a/b");
    EQUAL(Files::joined("/a", "/b"), "/b");
    EQUAL(Files::parentOf("a/b.epub"), "a");
    EQUAL(Files::parentOf("b.epub"), ".");
    EQUAL(Files::baseNameOf("a.b/Book.kepub.epub"), "Book.kepub");
    EQUAL(Files::extensionOf("a.b/Book"), "");
    EQUAL(Files::cleaned("OEBPS/../a/./b/"), "a/b");
}

TEST(writesReplaceTheWholeFile)
{
    const Files::TemporaryFolder folder;
    const std::string path = folder.filePath("a.json");
    CHECK(Files::writeAtomically(path, "first"));
    CHECK(Files::writeAtomically(path, "second"));
    EQUAL(Files::read(path), std::optional<std::string>("second"));
    EQUAL(Files::readStart(path, 3), std::optional<std::string>("sec"));
    EQUAL(Files::entries(folder.path(), {.files = true, .folders = true, .hidden = true}), StringList{"a.json"});
    CHECK(!Files::writeAtomically(folder.filePath("missing/a"), "x"));
    CHECK(!Files::lastError().empty());

    // Neither a copy nor a rename replaces a file.
    CHECK(Files::copy(path, folder.filePath("b")));
    CHECK(!Files::copy(path, folder.filePath("b")));
    CHECK(!Files::rename(path, folder.filePath("b")));
    CHECK(Files::rename(path, folder.filePath("c")));
    CHECK(Files::remove(path));
    EQUAL(Files::entries(folder.path()), (StringList{"b", "c"}));
}

TEST(temporaryFoldersAreRemoved)
{
    std::string path;
    {
        const Files::TemporaryFolder folder("kobold-test-");
        path = folder.path();
        CHECK(Files::createFolders(folder.filePath("a/b")));
        CHECK(Files::writeAtomically(folder.filePath("a/b/c"), "x"));
    }
    CHECK(!path.empty() && !Files::exists(path));
}

TEST(jsonOfAnotherTypeIsTheDefault)
{
    const JsonParsed parsed = parseJson(R"({"a": 1, "b": "x", "c": [1, "y"], "d": 2.5, "e": null, "f": 3.0})");
    CHECK(parsed.value);
    const Json &object = *parsed.value;
    EQUAL(JsonValue::text(object, "a", "none"), "none");
    EQUAL(JsonValue::text(object, "b"), "x");
    EQUAL(JsonValue::integer(object, "f"), 3);
    EQUAL(JsonValue::integer(object, "d", 7), 7);
    EQUAL(JsonValue::texts(object, "c"), StringList{"y"});
    EQUAL(JsonValue::text(JsonValue::object(object, "b"), "z"), "");
    CHECK(JsonValue::array(object, "missing").empty());
    EQUAL(toCompactJson(JsonValue::fromNumber(2)), "2");
    CHECK(!parseJson("not json").value && !parseJson("not json").error.empty());
    CHECK(!parseJson("").value);
}

TEST(urlsAreCheckedAndNormalized)
{
    const Url url = Url::parse(" HTTPS://Nas.Example:25600/komga/ ");
    CHECK(url.isValid());
    EQUAL(url.toString(), "https://nas.example:25600/komga/");
    EQUAL(url.withPath("/api").toString(), "https://nas.example:25600/komga/api");
    EQUAL(Url::parse("http://a").toString(), "http://a");
    EQUAL(Url::parse("http://user:pass@a").userInfo, "user:pass");
    CHECK(!Url::parse("comics.example").isValid() && !Url::parse("https://").isValid() && !Url::parse("").isValid());
    CHECK(Url::parse("https://a/x").hasSameOrigin(Url::parse("https://a:443/y")));
    CHECK(!Url::parse("https://a/x").hasSameOrigin(Url::parse("http://a/x")));
    EQUAL(UrlQuery().add("q", "a b&c").add("n", "1").toString(), "q=a%20b%26c&n=1");
}

// The vectors of RFC 7914, section 11, and of FIPS 180.
TEST(checksumsMatchTheirStandards)
{
    EQUAL(Checksum::sha1("abc"), "a9993e364706816aba3e25717850c26c9cd0d89d");
    EQUAL(Text::toHex(Checksum::pbkdf2Sha256("passwd", "salt", 1, 64)),
          "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc"
          "49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783");
    EQUAL(Checksum::randomBytes(16).size(), 16);
    CHECK(Checksum::randomBytes(16) != Checksum::randomBytes(16));
}

// R4: a file written by KConfig is read, and what Kobold does not know stays as it is.
TEST(settingsKeepWhatTheyDoNotKnow)
{
    const Files::TemporaryFolder folder;
    const std::string path = folder.filePath("koboldrc");
    const std::string original =
        "# A comment\n"
        "[Application]\n"
        "CollapsedSections=a\\\\,b,c\n"
        "Unknown[$e]=$HOME\n"
        "\n"
        "[Device N1]\n"
        "Name=\\sClara\\tB\\\\W\\s\n"
        "\n"
        "[Future]\n"
        "Key=1\n";
    CHECK(Files::writeAtomically(path, original));
    ConfigFile config(path);
    EQUAL(config.groups(), (StringList{"Application", "Device N1", "Future"}));
    EQUAL(config.list("Application", "CollapsedSections"), (StringList{"a,b", "c"}));
    EQUAL(config.text("Device N1", "Name"), " Clara\tB\\W ");

    config.setText("Device N1", "Name", " x\n");
    config.setBoolean("Komga", "On", true);
    config.setList("Application", "Icons", {"a,b", "c\\d"});
    CHECK(config.save());
    EQUAL(Files::read(path).value_or(""),
          "# A comment\n"
          "[Application]\n"
          "CollapsedSections=a\\\\,b,c\n"
          "Unknown[$e]=$HOME\n"
          "Icons=a\\\\,b,c\\\\\\\\d\n"
          "\n"
          "[Device N1]\n"
          "Name=\\sx\\n\n"
          "\n"
          "[Future]\n"
          "Key=1\n"
          "\n"
          "[Komga]\n"
          "On=true\n");
    const ConfigFile reloaded(path);
    EQUAL(reloaded.list("Application", "Icons"), (StringList{"a,b", "c\\d"}));
    EQUAL(reloaded.text("Device N1", "Name"), " x\n");
    CHECK(reloaded.boolean("Komga", "On", false));
}

TEST(settingsMergeWithAnotherProgram)
{
    const Files::TemporaryFolder folder;
    const std::string path = folder.filePath("koboldrc");
    ConfigFile first(path);
    ConfigFile second(path);
    first.setText("A", "x", "1");
    CHECK(first.save());
    struct stat status{};
    CHECK(::stat(path.c_str(), &status) == 0);
    EQUAL(status.st_mode & 0777, 0600);
    second.setInteger("A", "y", 2);
    CHECK(second.save());
    EQUAL(ConfigFile(path).text("A", "x"), "1");
    EQUAL(second.text("A", "x"), "1");
    second.remove("A", "x");
    CHECK(second.save());
    CHECK(!ConfigFile(path).has("A", "x"));
    EQUAL(ConfigFile(path).integer("A", "y", 0), 2);
    EQUAL(ConfigFile(path).integer("A", "z", 9), 9);
}

TEST(callbacksStopWithTheirOwner)
{
    int calls = 0;
    auto owner = std::make_unique<Lifetime>();
    owner->later([&calls]() {
        ++calls;
    });
    WAIT_FOR(calls == 1);
    owner->later([&calls]() {
        ++calls;
    });
    owner.reset();
    bool last = false;
    EventLoop::current().post([&last]() {
        last = true;
    });
    WAIT_FOR(last);
    EQUAL(calls, 1);
}

TEST(timersStop)
{
    int once = 0;
    int often = 0;
    int never = 0;
    Timer first;
    Timer second;
    Timer third;
    first.start(1ms, [&once]() {
        ++once;
    });
    third.start(1ms, [&never]() {
        ++never;
    });
    third.stop();
    second.startRepeating(1ms, [&]() {
        if (++often == 3) {
            second.stop();
        }
    });
    WAIT_FOR(often == 3);
    EventLoop::current().runFor(20ms);
    EQUAL(often, 3);
    EQUAL(once, 1);
    EQUAL(never, 0);
    CHECK(!first.isActive() && !second.isActive());
}

TEST(backgroundWorkAnswersOnTheLoop)
{
    const Lifetime owner;
    const auto here = std::this_thread::get_id();
    std::optional<bool> elsewhere;
    bool sameThread = false;
    runInBackground(
        owner,
        [here]() {
            return std::this_thread::get_id() != here;
        },
        [&](bool result) {
            elsewhere = result;
            sameThread = std::this_thread::get_id() == here;
        });
    WAIT_FOR(elsewhere);
    CHECK(*elsewhere && sameThread);
}

TEST(processesReportTheirEnd)
{
    const Lifetime owner;
    std::optional<ProcessRunner::Result> result;
    const auto keep = [&result](const ProcessRunner::Result &ended) {
        result = ended;
    };
    ProcessRunner::run(owner, "sh", {"-c", "echo out; echo err >&2; exit 3"}, 10s, keep);
    WAIT_FOR(result);
    CHECK(result->started && result->exited && !result->succeeded());
    EQUAL(result->exitCode, 3);
    EQUAL(result->output, "out\n");
    EQUAL(result->errorOutput, "err\n");

    result.reset();
    ProcessRunner::run(owner, "kobold-no-such-program", {}, 10s, keep);
    WAIT_FOR(result);
    CHECK(!result->started && !result->error.empty());
    CHECK(ProcessRunner::runAndWait("true", {}, 10s).succeeded());
}

TEST(aTimeoutKillsTheWholeGroup)
{
    const Files::TemporaryFolder folder;
    const Lifetime owner;
    std::optional<ProcessRunner::Result> result;
    // The child would write the file if it outlived the program.
    ProcessRunner::run(owner, "sh", {"-c", "(sleep 1; touch \"$0\") & wait", folder.filePath("late")}, 100ms, [&result](const ProcessRunner::Result &ended) {
        result = ended;
    });
    WAIT_FOR(result);
    CHECK(result->timedOut && !result->succeeded());
    std::this_thread::sleep_for(1200ms);
    CHECK(!Files::exists(folder.filePath("late")));
}

TEST(tailKeepsTheEnd)
{
    EQUAL(ProcessRunner::tail(" abc\n", 10), "abc");
    EQUAL(ProcessRunner::tail("abcdef", 3), "…def");
    EQUAL(ProcessRunner::tail("aéé", 3), "…é");
}

namespace
{
HttpResponse fetch(HttpClient &client, HttpRequest request)
{
    std::optional<HttpResponse> response;
    client.send(std::move(request), [&response](HttpResponse received) {
        response = std::move(received);
    });
    WAIT_FOR(response);
    return *response;
}
}

TEST(httpSendsAndReceives)
{
    FakeHttpServer server;
    HttpClient client;
    server.setResponse("POST /a", {200, "answer"});
    HttpRequest request;
    request.method = "POST";
    request.url = server.url().withPath("/a");
    request.url.query = "x=1";
    request.headers = {{"X-Key", "k"}, {"Content-Type", "application/json"}};
    request.body = "{}";
    const HttpResponse response = fetch(client, request);
    CHECK_WITH(response.succeeded(), response.error);
    EQUAL(response.body, "answer");
    EQUAL(server.requests().size(), 1);
    EQUAL(server.requests().front().target, "/a?x=1");
    EQUAL(server.requests().front().body, "{}");
    EQUAL(server.requests().front().header("x-key"), "k");
}

TEST(httpDownloadsOnlyWhatSucceeds)
{
    FakeHttpServer server;
    HttpClient client;
    const Files::TemporaryFolder folder;
    server.setResponse("GET /file", {200, std::string(300000, 'x')});
    HttpRequest request;
    request.url = server.url().withPath("/file");
    request.outputPath = folder.filePath("book");
    CHECK(fetch(client, request).succeeded());
    EQUAL(Files::size(request.outputPath), 300000);

    request.url = server.url().withPath("/missing");
    request.outputPath = folder.filePath("other");
    EQUAL(fetch(client, request).status, 404);
    CHECK(!Files::exists(request.outputPath));

    request.outputPath = folder.filePath("no/such/folder");
    CHECK(fetch(client, request).fileFailed);
}

// The key in the headers never leaves for another server.
TEST(httpStaysOnTheSameServer)
{
    FakeHttpServer server;
    FakeHttpServer other;
    HttpClient client;
    server.setResponse("GET /here", {302, "", "text/plain", {"Location: /there"}});
    server.setResponse("GET /there", {200, "found"});
    server.setResponse("GET /away", {302, "", "text/plain", {"Location: " + other.url().withPath("/there").toString()}});
    server.setResponse("GET /file", {302, "", "text/plain", {"Location: file:///etc/hostname"}});
    server.setResponse("GET /loop", {302, "", "text/plain", {"Location: /loop"}});
    other.setResponse("GET /there", {200, "elsewhere"});

    HttpRequest request;
    request.url = server.url().withPath("/here");
    EQUAL(fetch(client, request).body, "found");
    request.url = server.url().withPath("/away");
    EQUAL(fetch(client, request).status, 302);
    EQUAL(other.requests().size(), 0);
    request.sameOriginOnly = false;
    EQUAL(fetch(client, request).body, "elsewhere");
    request.url = server.url().withPath("/file");
    EQUAL(fetch(client, request).status, 302);
    request.url = server.url().withPath("/loop");
    EQUAL(fetch(client, request).status, 302);
}

TEST(httpGivesASilentServerUp)
{
    FakeHttpServer server;
    HttpClient client;
    server.setResponse("GET /", {.silent = true});
    HttpRequest request;
    request.url = server.url().withPath("/");
    request.timeout = 200ms;
    const HttpResponse response = fetch(client, request);
    CHECK(response.timedOut);
    EQUAL(response.status, 0);

    // A client that disappears does not wait for the answer.
    bool called = false;
    {
        HttpClient abandoned;
        request.timeout = 60s;
        abandoned.send(request, [&called](const HttpResponse &) {
            called = true;
        });
        WAIT_FOR(server.requests().size() == 2);
    }
    CHECK(!called);
}

TEST(httpReportsAnUnreachableServer)
{
    HttpClient client;
    HttpRequest request;
    {
        const FakeHttpServer gone;
        request.url = gone.url();
    }
    const HttpResponse response = fetch(client, request);
    EQUAL(response.status, 0);
    EQUAL(response.error, "Connection refused");
}

TEST(numbersSortByTheirValue)
{
    CHECK(Text::compareNaturally("Tome 2", "tome 10") < 0);
    CHECK(Text::compareNaturally("Tome 10", "Tome 9") > 0);
    EQUAL(Text::compareNaturally("page 003", "PAGE 003"), 0);
}

TEST(databaseKeepsTypes)
{
    const Files::TemporaryFolder folder;
    const std::string path = folder.filePath("a.sqlite");
    Database database;
    CHECK(!database.open(path, Database::Mode::ReadWrite));
    CHECK_WITH(database.open(path, Database::Mode::Create), database.lastError());
    CHECK(database.execute("CREATE TABLE t (id INTEGER PRIMARY KEY, v); CREATE TABLE u (v)"));
    const std::vector<SqlValue> values{std::monostate(), std::int64_t(1) << 40, 1.5, std::string("it's"), SqlBlob{std::string("a\0b", 3)}};
    Query insert(database, "INSERT INTO t (v) VALUES (?)");
    for (const SqlValue &value : values) {
        CHECK(insert.bind(value).run());
        insert.reset();
    }
    EQUAL(database.lastInsertedId(), 5);

    Query query(database, "SELECT v FROM t ORDER BY id");
    for (const SqlValue &value : values) {
        CHECK(query.next());
        CHECK(query.value(0) == value);
    }
    CHECK(!query.next());
    CHECK(!query.failed());

    Query wrong(database, "SELECT nothing FROM t");
    CHECK(!wrong.next());
    CHECK(wrong.failed());
    CHECK(!database.lastError().empty());
}

TEST(databaseRollsBack)
{
    const Files::TemporaryFolder folder;
    const std::string path = folder.filePath("a.sqlite");
    Database database;
    CHECK(database.open(path, Database::Mode::Create));
    CHECK(database.execute("CREATE TABLE t (v)"));
    CHECK(database.begin());
    CHECK(database.execute("INSERT INTO t VALUES (1)"));
    CHECK(database.rollback());
    CHECK(database.begin());
    CHECK(database.execute("INSERT INTO t VALUES (2)"));
    CHECK(database.commit());
    database.close();
    EQUAL(selected(path, "SELECT group_concat(v) FROM t"), "2");

    Database reader;
    CHECK(reader.open(path, Database::Mode::ReadOnly));
    CHECK(!reader.execute("DELETE FROM t"));
}

TEST(archivesKeepTheirFiles)
{
    const Files::TemporaryFolder folder;
    const std::string path = folder.filePath("a.zip");
    const std::string large(300000, 'x');
    ZipWriter writer(path);
    writer.add("mimetype", "application/epub+zip", false);
    writer.add("dossier/\u00e9t\u00e9.txt", large);
    CHECK(writer.close());
    // The media type of an EPUB is read at a fixed place, without unpacking.
    EQUAL(readFile(path).substr(30, 28), "mimetypeapplication/epub+zip");
    CHECK(Files::size(path) < 5000);

    const ZipReader reader(path);
    CHECK(reader.isValid());
    EQUAL(reader.files(), StringList({"mimetype", "dossier/\u00e9t\u00e9.txt"}));
    CHECK(reader.read("dossier/\u00e9t\u00e9.txt") == large);
    CHECK(!reader.read("missing"));

    writeFile(path, "not an archive");
    CHECK(!ZipReader(path).isValid());
}

TEST(xmlIsReadWithoutItsSurroundings)
{
    const std::vector<XmlElement> elements = readXml("<a xmlns:o=\"urn:o\"><o:b o:c=\"1 &amp; 2\">x<i>y</i></o:b></a>");
    EQUAL(elements.size(), 3);
    EQUAL(elements.at(1).name, "b");
    EQUAL(elements.at(1).attribute("o:c"), "1 & 2");
    EQUAL(elements.at(1).text, "xy");
    EQUAL(elements.at(1).attribute("none"), std::string());

    // Neither files of the machine nor entities that grow without end.
    const Files::TemporaryFolder folder;
    writeFile(folder.filePath("secret"), "SECRET");
    for (const XmlElement &element :
         readXml("<!DOCTYPE a [<!ENTITY e SYSTEM \"file://" + folder.filePath("secret") + "\">]><a>&e;</a>")) {
        CHECK(!Text::contains(element.text, "SECRET"));
    }

    CHECK(!readXml("<a><b>one</b><c").empty());
    EQUAL(escapedXml("<\"&\">"), "&lt;&quot;&amp;&quot;&gt;");
    EQUAL(textOfHtml("<p>One  <b>two</b></p><p>three &amp; four</p>"), "One two\nthree & four");
}

TEST(imagesAreDecodedAndScaled)
{
    const Image image = Image::decode(png(Red, 40, 60));
    EQUAL(image.width, 40);
    EQUAL(image.height, 60);
    CHECK(shows(image, Red));
    const Image small = image.scaledToHeight(30);
    EQUAL(small.width, 20);
    EQUAL(small.height, 30);
    CHECK(shows(small, Red));
    EQUAL(small.scaledToHeight(100).height, 30);
    const std::string jpeg = small.toJpeg(90);
    CHECK(jpeg.starts_with("\xff\xd8"));
    CHECK(shows(Image::decode(jpeg), Red));

    CHECK(Image::decode("not a picture").isEmpty());
    CHECK(Image::decode(png(Red).substr(0, 40)).isEmpty());
    CHECK(Image::decode(std::string()).isEmpty());
}

TEST_MAIN
