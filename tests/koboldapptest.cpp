// SPDX-License-Identifier: MIT

// The C interface of the application (issue #12: R14, R15, R18), as the interface uses it.

#include "kobold-app.h"
#include "support/check.h"
#include "support/fakelibrary.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
std::unique_ptr<FakeLibrary> library;
KoboldApp *app = nullptr;

struct Event {
    guint kind;
    bool ok;
    std::string message;
};
std::vector<Event> events;

// What an action answered; an owner that ends does not hear from it.
struct Reply {
    GObject *owner = G_OBJECT(g_object_new(G_TYPE_OBJECT, nullptr));
    static inline std::vector<std::string> all;

    ~Reply()
    {
        g_object_unref(owner);
    }
    static void received(gpointer, const char *error)
    {
        all.push_back(error ? error : "");
    }
};

struct List {
    explicit List(KoboldTopic topic)
        : rows(kobold_app_get(app, topic))
    {
    }
    ~List()
    {
        kobold_list_unref(rows);
    }
    List(const List &) = delete;
    List &operator=(const List &) = delete;
    const KoboldItem *find(const char *name, const std::string &value) const
    {
        for (guint i = 0; i < kobold_list_size(rows); ++i) {
            const KoboldItem *const item = kobold_list_get(rows, i);
            if (kobold_item_text(item, name) == value) {
                return item;
            }
        }
        return nullptr;
    }
    KoboldList *rows;
};

const KoboldItem *state(KoboldTopic topic)
{
    return kobold_app_get_state(app, topic);
}

std::string komgaState()
{
    return kobold_item_text(state(KOBOLD_TOPIC_KOMGA), "state");
}

bool shown(KoboldTopic topic, const char *name, const std::string &value)
{
    return List(topic).find(name, value) != nullptr;
}

guint size(KoboldTopic topic)
{
    return kobold_list_size(List(topic).rows);
}

void onEvent(KoboldApp *, guint kind, gboolean ok, const char *message, gpointer)
{
    events.push_back({kind, ok != FALSE, message});
}

void startApp()
{
    app = kobold_app_new("/icons");
    g_signal_connect(app, "event", G_CALLBACK(onEvent), nullptr);
    kobold_app_start(app);
}

void connectToKomga()
{
    Reply reply;
    const std::size_t before = Reply::all.size();
    kobold_app_set_komga_url(app, library->server.url().toString().c_str(), reply.owner, &Reply::received);
    INTERFACE_WAIT_FOR(Reply::all.size() == before + 1);
    EQUAL(Reply::all.back(), std::string());
    kobold_app_save_api_key(app, FakeLibrary::Key.c_str());
    INTERFACE_WAIT_FOR(!events.empty() && events.back().kind == KOBOLD_EVENT_API_KEY);
    INTERFACE_WAIT_FOR(komgaState() == "ready");
    INTERFACE_WAIT_FOR(shown(KOBOLD_TOPIC_SIDEBAR, "id", "NARUTO"));
}
}

SETUP_ONCE
{
    // A name a row does not have, or a wrong use of GObject, ends the test.
    g_log_set_always_fatal(GLogLevelFlags(G_LOG_LEVEL_CRITICAL | G_LOG_LEVEL_WARNING));
}

SETUP
{
    library = std::make_unique<FakeLibrary>();
    library->connectKobo();
    events.clear();
    Reply::all.clear();
    startApp();
}

CLEANUP
{
    g_clear_object(&app);
    library.reset();
}

TEST(formatsTexts)
{
    char *text = kobold_format("%2 of %1, %2", "10", "%1", NULL);
    EQUAL(std::string(text), std::string("%1 of 10, %1"));
    g_free(text);
    CHECK(kobold_check_volumes("1-3,7") == nullptr);
    CHECK(kobold_check_volumes("") == nullptr);
    text = kobold_check_volumes("x");
    CHECK(text != nullptr);
    g_free(text);
}

TEST(topicsAreReadableFromTheStart)
{
    // Before any turn of the main context, each state has its row and every name of it.
    g_clear_object(&app);
    app = kobold_app_new("/icons");
    EQUAL(komgaState(), std::string("connecting"));
    CHECK(!kobold_item_flag(state(KOBOLD_TOPIC_OPERATION), "busy"));
    for (int i = 0; i < KOBOLD_N_TOPICS; ++i) {
        CHECK(kobold_topic_name(KoboldTopic(i)) != nullptr);
        if (i <= KOBOLD_TOPIC_EDITOR) {
            EQUAL(size(KoboldTopic(i)), 1U);
        }
    }
}

TEST(tellsThatNoKeyIsSet)
{
    INTERFACE_WAIT_FOR(komgaState() == "noKey");
    CHECK(std::string(kobold_item_text(state(KOBOLD_TOPIC_KOMGA), "message")).find("API key") != std::string::npos);
}

TEST(connectsAndSelects)
{
    connectToKomga();
    EQUAL(events.back().kind, guint(KOBOLD_EVENT_API_KEY));
    CHECK(events.back().ok);
    EQUAL(std::string(kobold_item_text(state(KOBOLD_TOPIC_KOMGA), "email")), std::string("reader@example.com"));
    INTERFACE_WAIT_FOR(kobold_item_flag(state(KOBOLD_TOPIC_KOBO), "connected"));

    kobold_app_open_item(app, "series", "NARUTO");
    INTERFACE_WAIT_FOR(size(KOBOLD_TOPIC_BOOKS) == 3);
    EQUAL(std::string(kobold_item_text(state(KOBOLD_TOPIC_CONTENT), "title")), std::string("Naruto"));

    Reply reply;
    Reply::all.clear();
    kobold_app_select_book(app, "N2", TRUE, reply.owner, &Reply::received);
    INTERFACE_WAIT_FOR(Reply::all.size() == 1);
    EQUAL(Reply::all.back(), std::string());
    // The answer comes after what the action changed.
    const List books(KOBOLD_TOPIC_BOOKS);
    EQUAL(std::string(kobold_item_text(books.find("id", "N2"), "selection")), std::string("direct"));
    EQUAL(std::string(kobold_item_text(books.find("id", "N1"), "selection")), std::string("none"));

    kobold_app_follow_current(app, TRUE, "not a range", reply.owner, &Reply::received);
    INTERFACE_WAIT_FOR(Reply::all.size() == 2);
    CHECK(!Reply::all.back().empty());
    CHECK(!kobold_item_flag(state(KOBOLD_TOPIC_CONTENT), "followed"));
    kobold_app_follow_current(app, TRUE, "1-2", reply.owner, &Reply::received);
    INTERFACE_WAIT_FOR(shown(KOBOLD_TOPIC_SELECTION_GROUPS, "volumes", "1-2"));
}

TEST(keepsTheRowsThatDidNotChange)
{
    connectToKomga();
    INTERFACE_WAIT_FOR(kobold_item_flag(state(KOBOLD_TOPIC_KOBO), "connected"));
    kobold_app_open_item(app, "series", "NARUTO");
    INTERFACE_WAIT_FOR(size(KOBOLD_TOPIC_BOOKS) == 3);
    const List before(KOBOLD_TOPIC_BOOKS);
    Reply reply;
    kobold_app_select_book(app, "N2", TRUE, reply.owner, &Reply::received);
    INTERFACE_WAIT_FOR(std::string(kobold_item_text(List(KOBOLD_TOPIC_BOOKS).find("id", "N2"), "selection")) == "direct");
    const List after(KOBOLD_TOPIC_BOOKS);
    CHECK(kobold_list_get(before.rows, 0) == kobold_list_get(after.rows, 0));
    CHECK(kobold_list_get(before.rows, 1) != kobold_list_get(after.rows, 1));
    CHECK(kobold_list_get(before.rows, 2) == kobold_list_get(after.rows, 2));
    // The former list still says what it said.
    EQUAL(std::string(kobold_item_text(before.find("id", "N2"), "selection")), std::string("none"));
}

namespace
{
struct Cover {
    bool answered = false;
    int width = 0;
    int height = 0;
    std::vector<guint8> pixels;
};
Cover cover;

void onCover(gpointer, GBytes *pixels, int width, int height)
{
    cover.answered = true;
    cover.width = width;
    cover.height = height;
    cover.pixels.clear();
    if (pixels) {
        gsize length = 0;
        const auto *const data = static_cast<const guint8 *>(g_bytes_get_data(pixels, &length));
        cover.pixels.assign(data, data + length);
    }
}
}

TEST(loadsCovers)
{
    connectToKomga();
    Reply owner;
    const auto load = [&owner](const std::string &address) {
        cover = {};
        kobold_app_load_cover(app, address.c_str(), 30, nullptr, owner.owner, &onCover);
        INTERFACE_WAIT_FOR(cover.answered);
    };
    load("series/NARUTO");
    EQUAL(cover.height, 30);
    EQUAL(cover.width, 20);
    EQUAL(cover.pixels.size(), std::size_t(20 * 30 * 3));
    CHECK(cover.pixels[0] > 240 && cover.pixels[1] < 15);

    const std::string file = library->folder.filePath("cover.png");
    writeFile(file, png(Green, 10, 15));
    load("file:" + file);
    EQUAL(cover.height, 15);
    load("series/NOTHING");
    CHECK(cover.pixels.empty());
    load("elsewhere");
    CHECK(cover.pixels.empty());
}

TEST(forgetsCancelledCoversAndGoneOwners)
{
    connectToKomga();
    cover = {};
    GCancellable *const cancellable = g_cancellable_new();
    Reply owner;
    kobold_app_load_cover(app, "series/NARUTO", 30, cancellable, owner.owner, &onCover);
    g_cancellable_cancel(cancellable);
    g_object_unref(cancellable);
    {
        const Reply gone;
        kobold_app_load_cover(app, "series/NIGHT", 30, nullptr, gone.owner, &onCover);
        kobold_app_select_book(app, "N1", TRUE, gone.owner, &Reply::received);
    }
    const std::size_t replies = Reply::all.size();
    waitWithInterface([]() { return false; }, std::chrono::milliseconds(400));
    CHECK(!cover.answered);
    EQUAL(Reply::all.size(), replies);
}

// The whole way of a book, with a removal asked for and refused (R14).
TEST(syncsAndAsksBeforeRemoving)
{
    connectToKomga();
    INTERFACE_WAIT_FOR(kobold_item_flag(state(KOBOLD_TOPIC_KOBO), "connected"));
    kobold_app_set_eject_after_sync(app, FALSE);
    Reply reply;
    kobold_app_select_book(app, "N1", TRUE, reply.owner, &Reply::received);
    kobold_app_sync(app, FALSE);
    INTERFACE_WAIT_FOR(kobold_item_flag(state(KOBOLD_TOPIC_OPERATION), "busy"));
    INTERFACE_WAIT_FOR(!kobold_item_flag(state(KOBOLD_TOPIC_OPERATION), "busy"));
    EQUAL(std::string(kobold_item_text(state(KOBOLD_TOPIC_OPERATION), "failures")), std::string());
    CHECK(kobold_item_flag(state(KOBOLD_TOPIC_OPERATION), "wrote"));
    CHECK(size(KOBOLD_TOPIC_LOG) > 0);

    kobold_app_remove_selected(app, "book", "N1", reply.owner, &Reply::received);
    events.clear();
    kobold_app_sync(app, FALSE);
    INTERFACE_WAIT_FOR(!events.empty());
    EQUAL(events.back().kind, guint(KOBOLD_EVENT_REMOVALS));
    // The questions are there when the event comes.
    CHECK(shown(KOBOLD_TOPIC_REMOVAL_QUESTIONS, "bookId", "N1"));
    const char *const removed[] = {nullptr};
    kobold_app_answer_removals(app, removed);
    INTERFACE_WAIT_FOR(!kobold_item_flag(state(KOBOLD_TOPIC_OPERATION), "busy"));
    INTERFACE_WAIT_FOR(shown(KOBOLD_TOPIC_KEPT_BOOKS, "bookId", "N1"));
}

// R18: what is hidden never reaches the interface.
TEST(parentalControlHidesAdultSeries)
{
    connectToKomga();
    CHECK(shown(KOBOLD_TOPIC_SIDEBAR, "id", "NIGHT"));
    events.clear();
    kobold_app_enable_parental(app, "2468");
    INTERFACE_WAIT_FOR(!events.empty());
    EQUAL(events.back().kind, guint(KOBOLD_EVENT_PARENTAL));
    CHECK(events.back().ok);
    CHECK(kobold_item_flag(state(KOBOLD_TOPIC_PARENTAL), "locked"));
    CHECK(!shown(KOBOLD_TOPIC_SIDEBAR, "id", "NIGHT"));

    Reply reply;
    Reply::all.clear();
    kobold_app_set_parental_rules(app, 0, "", reply.owner, &Reply::received);
    INTERFACE_WAIT_FOR(Reply::all.size() == 1);
    CHECK(!Reply::all.back().empty());

    kobold_app_unlock_parental(app, "1111");
    INTERFACE_WAIT_FOR(events.size() == 2);
    CHECK(!events.back().ok);
    kobold_app_unlock_parental(app, "2468");
    INTERFACE_WAIT_FOR(events.size() == 3);
    CHECK(shown(KOBOLD_TOPIC_SIDEBAR, "id", "NIGHT"));
    kobold_app_set_parental_rules(app, 21, "night , , gore", reply.owner, &Reply::received);
    INTERFACE_WAIT_FOR(Reply::all.size() == 2);
    EQUAL(std::string(kobold_item_text(state(KOBOLD_TOPIC_PARENTAL), "keywords")), std::string("night, gore"));
}

// R15: the last reference ends everything, whatever is running.
TEST(endsDuringAnOperation)
{
    connectToKomga();
    INTERFACE_WAIT_FOR(kobold_item_flag(state(KOBOLD_TOPIC_KOBO), "connected"));
    FakeHttpServer::Response silent;
    silent.silent = true;
    library->server.setResponse("GET /api/v1/books/N1/file", silent);
    Reply reply;
    kobold_app_select_book(app, "N1", TRUE, reply.owner, &Reply::received);
    kobold_app_sync(app, FALSE);
    INTERFACE_WAIT_FOR(kobold_item_flag(state(KOBOLD_TOPIC_OPERATION), "busy"));
    kobold_app_load_cover(app, "series/NARUTO", 30, nullptr, reply.owner, &onCover);
    const auto start = std::chrono::steady_clock::now();
    g_clear_object(&app);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
    waitWithInterface([]() { return false; }, std::chrono::milliseconds(100));
}

TEST_MAIN
