// SPDX-License-Identifier: MIT

// The window of the application (issue #12: R14 to R19) on a virtual display, with a fake Komga
// server, a fake Kobo and the keyring in memory: finds the widgets and uses them.

#include "kobobooksfixture.h"
#include "kobold-content.h"
#include "kobold-cover.h"
#include "kobold-dialogs.h"
#include "kobold-kobo-books.h"
#include "kobold-library.h"
#include "kobold-kobo-page.h"
#include "kobold-settings.h"
#include "kobold-shelf-editor.h"
#include "kobold-window.h"
#include "support/check.h"
#include "support/fakelibrary.h"
#include "support/interface.h"

#include <memory>
#include <string>

using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
std::unique_ptr<FakeLibrary> library;
KoboldApp *app = nullptr;
GtkWidget *window = nullptr;

const KoboldItem *state(KoboldTopic topic)
{
    return kobold_app_get_state(app, topic);
}

std::string stateText(KoboldTopic topic, const char *name)
{
    return kobold_item_text(state(topic), name);
}

GtkWidget *dialog()
{
    AdwDialog *const visible = adw_application_window_get_visible_dialog(ADW_APPLICATION_WINDOW(window));
    return visible ? GTK_WIDGET(visible) : nullptr;
}

GtkWidget *part(GType type)
{
    return findWidget(window, [type](GtkWidget *widget) {
        return G_TYPE_CHECK_INSTANCE_TYPE(widget, type);
    });
}

GtkWidget *firstOf(GtkWidget *root, GType type)
{
    return findWidget(root, [type](GtkWidget *widget) {
        return G_TYPE_CHECK_INSTANCE_TYPE(widget, type);
    });
}

// The last widget of a row that can be clicked: its button.
void clickRow(GtkWidget *root, const std::string &title)
{
    GtkWidget *const row = findListRow(root, title);
    CHECK(row);
    CHECK(click(findWidget(row, [](GtkWidget *widget) {
        return GTK_IS_BUTTON(widget);
    })));
}

// Waits until it is on the screen and can be clicked.
void clickButton(GtkWidget *root, const std::string &name)
{
    CHECK_WITH(waitWithInterface([&]() {
                   return click(findButton(root, name));
               }),
               name);
}

// Types a text and applies it, as Enter does.
void enter(GtkWidget *row, const std::string &text)
{
    CHECK(row);
    gtk_editable_set_text(GTK_EDITABLE(row), text.c_str());
    g_signal_emit_by_name(row, "apply");
}

void closeDialogs()
{
    while (AdwDialog *const visible = adw_application_window_get_visible_dialog(ADW_APPLICATION_WINDOW(window))) {
        adw_dialog_force_close(visible);
        INTERFACE_WAIT_FOR(adw_application_window_get_visible_dialog(ADW_APPLICATION_WINDOW(window)) != visible);
    }
}

void connectToKomga()
{
    kobold_app_save_api_key(app, FakeLibrary::Key.c_str());
    INTERFACE_WAIT_FOR(stateText(KOBOLD_TOPIC_KOMGA, "state") == "ready");
    INTERFACE_WAIT_FOR(findListRow(part(KOBOLD_TYPE_LIBRARY), "Naruto"));
    INTERFACE_WAIT_FOR(kobold_item_flag(state(KOBOLD_TOPIC_KOBO), "connected"));
}

void openSettings(const char *page)
{
    gtk_widget_activate_action(window, "win.settings", "s", page);
    INTERFACE_WAIT_FOR(dialog() && KOBOLD_IS_SETTINGS(dialog()));
}
}

SETUP_ONCE
{
    // A wrong use of GTK ends the test.
    g_log_set_always_fatal(GLogLevelFlags(G_LOG_LEVEL_CRITICAL | G_LOG_LEVEL_WARNING));
    adw_init();
    // Nothing waits for an animation.
    g_object_set(gtk_settings_get_default(), "gtk-enable-animations", FALSE, nullptr);
    kobold_gui_add_style();
}

SETUP
{
    library = std::make_unique<FakeLibrary>();
    library->connectKobo();
    char *const icons = kobold_icons_folder();
    app = kobold_app_new(icons);
    g_free(icons);
    window = kobold_window_new(nullptr, app);
    gtk_window_set_default_size(GTK_WINDOW(window), 1240, 780);
    gtk_window_present(GTK_WINDOW(window));
    kobold_app_start(app);
}

CLEANUP
{
    if (window) {
        // To see where a test stopped.
        if (const std::string picture = Files::environment("KOBOLD_TEST_PICTURE"); !picture.empty()) {
            saveWindow(window, picture);
        }
        gtk_window_destroy(GTK_WINDOW(window));
        window = nullptr;
    }
    g_clear_object(&app);
    library.reset();
}

TEST(tellsThatNoKeyIsSet)
{
    INTERFACE_WAIT_FOR(stateText(KOBOLD_TOPIC_KOMGA, "state") == "noKey");
    GtkWidget *const banner = part(ADW_TYPE_BANNER);
    CHECK(banner);
    INTERFACE_WAIT_FOR(findLabel(window, "No Komga API key is set"));
    clickButton(window, "Open Preferences…");
    INTERFACE_WAIT_FOR(dialog() && KOBOLD_IS_SETTINGS(dialog()));
    enter(findNamed(dialog(), "komga-key"), FakeLibrary::Key);
    INTERFACE_WAIT_FOR(findLabel(dialog(), "Connected as reader@example.com"));
    // The key does not stay on the screen.
    INTERFACE_WAIT_FOR(std::string(gtk_editable_get_text(GTK_EDITABLE(findNamed(dialog(), "komga-key")))).empty());
    INTERFACE_WAIT_FOR(findListRow(part(KOBOLD_TYPE_LIBRARY), "Naruto"));
}

TEST(followsAndChecks)
{
    connectToKomga();
    GtkWidget *const kobo = part(KOBOLD_TYPE_KOBO_PAGE);
    clickRow(part(KOBOLD_TYPE_LIBRARY), "Night Tales");
    INTERFACE_WAIT_FOR(findListRow(kobo, "Night Tales"));
    clickRow(kobo, "Night Tales");
    INTERFACE_WAIT_FOR(!findListRow(kobo, "Night Tales"));
    // With one Kobo there is nothing to choose.
    CHECK(!firstOf(kobo, GTK_TYPE_DROP_DOWN));

    kobold_app_open_item(app, "series", "NARUTO");
    INTERFACE_WAIT_FOR(findListRow(part(KOBOLD_TYPE_CONTENT), "Naruto 2"));
    GtkWidget *const check = firstOf(findListRow(part(KOBOLD_TYPE_CONTENT), "Naruto 2"), GTK_TYPE_CHECK_BUTTON);
    CHECK(check);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(check), TRUE);
    CHECK(!gtk_widget_get_mapped(kobo));
    CHECK(click(findNamed(window, "kobo")));
    INTERFACE_WAIT_FOR(gtk_widget_get_mapped(kobo) && findListRow(kobo, "Naruto — Naruto 2"));
    clickRow(kobo, "Naruto — Naruto 2");
    INTERFACE_WAIT_FOR(!findListRow(kobo, "Naruto — Naruto 2"));
    // The series is still open behind: its row in the library goes back to it.
    g_signal_emit_by_name(firstOf(part(KOBOLD_TYPE_LIBRARY), GTK_TYPE_LIST_VIEW), "activate", 1U);
    INTERFACE_WAIT_FOR(gtk_widget_get_mapped(part(KOBOLD_TYPE_CONTENT)));
    INTERFACE_WAIT_FOR(!gtk_check_button_get_active(GTK_CHECK_BUTTON(firstOf(findListRow(part(KOBOLD_TYPE_CONTENT), "Naruto 2"), GTK_TYPE_CHECK_BUTTON))));
}

// Only then is there one to choose, and more than one to sync.
TEST(choosesAmongSeveralKobos)
{
    connectToKomga();
    GtkWidget *const kobo = part(KOBOLD_TYPE_KOBO_PAGE);
    clickRow(part(KOBOLD_TYPE_LIBRARY), "Naruto");
    INTERFACE_WAIT_FOR(findListRow(kobo, "Naruto"));
    CHECK(!g_action_group_get_action_enabled(G_ACTION_GROUP(window), "sync-all"));

    library->connectKobo("KOBOeReader1", "N418190054321");
    gtk_widget_activate_action(window, "win.reload-kobos", nullptr);
    GtkWidget *chooser = nullptr;
    INTERFACE_WAIT_FOR(chooser = firstOf(kobo, GTK_TYPE_DROP_DOWN));
    INTERFACE_WAIT_FOR(g_action_group_get_action_enabled(G_ACTION_GROUP(window), "sync-all"));
    const std::string first = stateText(KOBOLD_TOPIC_KOBO, "serial");
    gtk_drop_down_set_selected(GTK_DROP_DOWN(chooser), 1 - gtk_drop_down_get_selected(GTK_DROP_DOWN(chooser)));
    INTERFACE_WAIT_FOR(stateText(KOBOLD_TOPIC_KOBO, "serial") != first);
    // Each one has its own selection.
    INTERFACE_WAIT_FOR(!findListRow(kobo, "Naruto"));
}

// The last reference stops the thread of the controllers: a window that is closed keeps none.
TEST(letsEverythingGo)
{
    connectToKomga();
    kobold_app_open_item(app, "series", "NARUTO");
    INTERFACE_WAIT_FOR(findListRow(part(KOBOLD_TYPE_CONTENT), "Naruto 2"));
    openSettings("kobos");
    closeDialogs();
    gtk_window_destroy(GTK_WINDOW(window));
    window = nullptr;
    INTERFACE_WAIT_FOR(G_OBJECT(app)->ref_count == 1);
}

TEST(coversComeOnceKomgaAnswers)
{
    // Asked while the server is not known: asked again by itself.
    GtkWidget *const cover = kobold_cover_new(app, 40, 60);
    g_object_ref_sink(cover);
    kobold_cover_set_address(KOBOLD_COVER(cover), "series/NARUTO");
    connectToKomga();
    INTERFACE_WAIT_FOR(findWidget(cover, [](GtkWidget *widget) {
        return GTK_IS_PICTURE(widget) && gtk_picture_get_paintable(GTK_PICTURE(widget));
    }));
    g_object_unref(cover);
}

TEST(searches)
{
    connectToKomga();
    GtkWidget *const list = part(KOBOLD_TYPE_LIBRARY);
    CHECK(findListRow(list, "Night Tales"));
    gtk_editable_set_text(GTK_EDITABLE(firstOf(list, GTK_TYPE_SEARCH_ENTRY)), "naru");
    INTERFACE_WAIT_FOR(!findListRow(list, "Night Tales"));
    CHECK(findListRow(list, "Naruto"));
    gtk_editable_set_text(GTK_EDITABLE(firstOf(list, GTK_TYPE_SEARCH_ENTRY)), "nothing");
    INTERFACE_WAIT_FOR(findLabel(list, "No Results"));
}

// R14: the preview, the sync, its result, and the removals it asks about.
TEST(syncs)
{
    connectToKomga();
    kobold_app_select_book(app, "N1", TRUE, window, kobold_toast_error);
    INTERFACE_WAIT_FOR(findListRow(part(KOBOLD_TYPE_KOBO_PAGE), "Naruto — Naruto 1"));
    gtk_widget_activate_action(window, "win.preview", nullptr);
    INTERFACE_WAIT_FOR(dialog() && findLabel(dialog(), "Preview finished."));
    clickButton(dialog(), "Close");
    INTERFACE_WAIT_FOR(!dialog());
    clickButton(window, "Sync");
    INTERFACE_WAIT_FOR(dialog() && findLabel(dialog(), "Sync finished."));
    CHECK(Files::exists(library->media + "/KOBOeReader/kobold"));
    clickButton(dialog(), "Close");
    INTERFACE_WAIT_FOR(!dialog());

    clickRow(part(KOBOLD_TYPE_KOBO_PAGE), "Naruto — Naruto 1");
    INTERFACE_WAIT_FOR(!findListRow(part(KOBOLD_TYPE_KOBO_PAGE), "Naruto — Naruto 1"));
    clickButton(window, "Sync");
    INTERFACE_WAIT_FOR(dialog() && findRow(dialog(), "Naruto — Naruto 1"));
    GtkWidget *const check = firstOf(findRow(dialog(), "Naruto — Naruto 1"), GTK_TYPE_CHECK_BUTTON);
    CHECK(check);
    // A book that was deselected is removed unless the user says otherwise.
    CHECK(gtk_check_button_get_active(GTK_CHECK_BUTTON(check)));
    gtk_check_button_set_active(GTK_CHECK_BUTTON(check), FALSE);
    clickButton(dialog(), "Continue");
    INTERFACE_WAIT_FOR(findLabel(part(KOBOLD_TYPE_KOBO_PAGE), "Kept on the Kobo"));
    CHECK(findListRow(part(KOBOLD_TYPE_KOBO_PAGE), "Naruto - Naruto 1"));
}

// An operation that ends at once is shown too.
TEST(tellsThatASyncFailed)
{
    connectToKomga();
    kobold_app_select_book(app, "N1", TRUE, window, kobold_toast_error);
    INTERFACE_WAIT_FOR(findListRow(part(KOBOLD_TYPE_KOBO_PAGE), "Naruto — Naruto 1"));
    setEnvironment("PATH", library->folder.filePath("nothing"));
    clickButton(window, "Sync");
    INTERFACE_WAIT_FOR(dialog() && findLabel(dialog(), "kepubify"));
}

TEST(asksBeforeClosingDuringASync)
{
    connectToKomga();
    FakeHttpServer::Response silent;
    silent.silent = true;
    library->server.setResponse("GET /api/v1/books/N1/file", silent);
    kobold_app_select_book(app, "N1", TRUE, window, kobold_toast_error);
    INTERFACE_WAIT_FOR(findListRow(part(KOBOLD_TYPE_KOBO_PAGE), "Naruto — Naruto 1"));
    clickButton(window, "Sync");
    INTERFACE_WAIT_FOR(kobold_item_flag(state(KOBOLD_TOPIC_OPERATION), "busy") && dialog());
    gtk_window_close(GTK_WINDOW(window));
    INTERFACE_WAIT_FOR(findButton(window, "Quit Anyway"));
    CHECK(gtk_widget_get_visible(window));
    bool closed = false;
    g_signal_connect(window, "destroy", G_CALLBACK(+[](GtkWidget *, bool *done) {
        *done = true;
    }), &closed);
    clickButton(window, "Quit Anyway");
    INTERFACE_WAIT_FOR(closed);
    window = nullptr;
}

// R18: what is hidden is on no part of the window.
TEST(hidesAdultContent)
{
    connectToKomga();
    openSettings("parental");
    clickButton(dialog(), "Turn On…");
    INTERFACE_WAIT_FOR(findNamed(window, "pin-again"));
    gtk_editable_set_text(GTK_EDITABLE(findNamed(window, "pin")), "2468");
    gtk_editable_set_text(GTK_EDITABLE(findNamed(window, "pin-again")), "2467");
    clickButton(window, "Turn On");
    CHECK(findLabel(window, "The two PINs differ."));
    gtk_editable_set_text(GTK_EDITABLE(findNamed(window, "pin-again")), "2468");
    clickButton(window, "Turn On");
    INTERFACE_WAIT_FOR(kobold_item_flag(state(KOBOLD_TOPIC_PARENTAL), "locked"));
    INTERFACE_WAIT_FOR(!findNamed(window, "pin"));
    closeDialogs();
    CHECK(!findLabel(window, "Night Tales"));

    clickButton(window, "Adult content is hidden; enter the PIN to show it");
    INTERFACE_WAIT_FOR(findNamed(window, "pin"));
    gtk_editable_set_text(GTK_EDITABLE(findNamed(window, "pin")), "1111");
    clickButton(window, "Unlock");
    INTERFACE_WAIT_FOR(findLabel(dialog(), "Wrong PIN") || findLabel(dialog(), "PIN is wrong") || findLabel(dialog(), "ncorrect"));
    gtk_editable_set_text(GTK_EDITABLE(findNamed(window, "pin")), "2468");
    clickButton(window, "Unlock");
    INTERFACE_WAIT_FOR(findListRow(part(KOBOLD_TYPE_LIBRARY), "Night Tales"));
    clickButton(window, "Hide adult content again");
    INTERFACE_WAIT_FOR(!findListRow(part(KOBOLD_TYPE_LIBRARY), "Night Tales"));
}

TEST(changesTheSettings)
{
    connectToKomga();
    openSettings("kobos");
    GtkWidget *const eject = findRow(dialog(), "Eject after sync");
    CHECK(eject);
    const bool before = adw_switch_row_get_active(ADW_SWITCH_ROW(eject));
    adw_switch_row_set_active(ADW_SWITCH_ROW(eject), !before);
    INTERFACE_WAIT_FOR((kobold_item_flag(state(KOBOLD_TOPIC_SETTINGS), "ejectAfterSync") != FALSE) == !before);

    GtkWidget *const row = findRow(dialog(), stateText(KOBOLD_TOPIC_KOBO, "name"));
    CHECK(row);
    g_signal_emit_by_name(row, "activated");
    INTERFACE_WAIT_FOR(findNamed(dialog(), "kobo-name"));
    enter(findNamed(dialog(), "kobo-name"), "Bedside");
    INTERFACE_WAIT_FOR(stateText(KOBOLD_TOPIC_KOBO, "name") == "Bedside");
    // Read again from the Kobo's row, without losing the page.
    CHECK(findNamed(dialog(), "kobo-name"));

    // Without its configuration file, the Kobo is left as it is, and the reason is shown.
    GtkWidget *const sideload = findNamed(dialog(), "sideload");
    CHECK(click(sideload));
    INTERFACE_WAIT_FOR(findLabel(dialog(), "eReader.conf"));
    EQUAL(std::string(gtk_button_get_label(GTK_BUTTON(sideload))), std::string("Turn On"));
    Files::createFolders(library->media + "/KOBOeReader/.kobo/Kobo");
    writeFile(library->media + "/KOBOeReader/.kobo/Kobo/Kobo eReader.conf", "[ApplicationPreferences]\nWindowSize=@Size(1072 1448)\n");
    CHECK(click(sideload));
    INTERFACE_WAIT_FOR(std::string(gtk_button_get_label(GTK_BUTTON(sideload))) == "Turn Off" && !kobold_item_flag(state(KOBOLD_TOPIC_KOBO), "syncBusy"));
    CHECK(readFile(library->media + "/KOBOeReader/.kobo/Kobo/Kobo eReader.conf").find("SideloadedMode=true") != std::string::npos);
}

TEST(opensEveryPage)
{
    connectToKomga();
    for (const char *const page : {"komga", "kobos", "shelves", "parental", "application"}) {
        openSettings(page);
        EQUAL(std::string(adw_preferences_dialog_get_visible_page_name(ADW_PREFERENCES_DIALOG(dialog()))), std::string(page));
        closeDialogs();
    }
    for (const char *const action : {"win.about", "win.shortcuts", "win.diagnostics"}) {
        gtk_widget_activate_action(window, action, nullptr);
        INTERFACE_WAIT_FOR(dialog());
        closeDialogs();
    }
}

// R17: usable from 360 pixels wide, one page after the other.
TEST(fitsANarrowWindow)
{
    connectToKomga();
    kobold_app_open_item(app, "series", "NARUTO");
    // With the 5 pixels of border on each side that it has without a compositor.
    gtk_window_set_default_size(GTK_WINDOW(window), 370, 650);
    GtkWidget *const split = part(ADW_TYPE_NAVIGATION_SPLIT_VIEW);
    INTERFACE_WAIT_FOR(adw_navigation_split_view_get_collapsed(ADW_NAVIGATION_SPLIT_VIEW(split)));
    INTERFACE_WAIT_FOR(gtk_widget_get_width(window) == 360);
    adw_navigation_split_view_set_show_content(ADW_NAVIGATION_SPLIT_VIEW(split), TRUE);
    gtk_widget_activate_action(window, "win.show-kobo", nullptr);
    INTERFACE_WAIT_FOR(gtk_widget_get_mapped(part(KOBOLD_TYPE_KOBO_PAGE)));
    CHECK(findButton(window, "Sync"));
    // Anything too wide is a warning, which ends the test.
    for (const char *const page : {"komga", "kobos", "shelves", "parental", "application"}) {
        openSettings(page);
        waitWithInterface([]() {
            return false;
        }, std::chrono::milliseconds(60));
        closeDialogs();
    }
    kobold_show_kobo_books(window, app, FakeLibrary::Serial.c_str());
    waitWithInterface([]() {
        return false;
    }, std::chrono::milliseconds(200));
}

TEST(editsAShelf)
{
    connectToKomga();
    writeArchive(library->books + "/gift.cbz",
                 {{"ComicInfo.xml", "<ComicInfo><Title>A Gift</Title><Series>Gifts</Series><Number>1</Number></ComicInfo>"}, {"1.png", png(Red, 40, 60)}});
    kobold_app_add_shelf(app, "Home", library->books.c_str(), window, kobold_toast_error);
    INTERFACE_WAIT_FOR(findListRow(part(KOBOLD_TYPE_LIBRARY), "Gifts"));
    KoboldList *const rows = kobold_app_get(app, KOBOLD_TOPIC_SIDEBAR);
    std::string id;
    for (guint i = 0; i < kobold_list_size(rows); ++i) {
        if (std::string(kobold_item_text(kobold_list_get(rows, i), "title")) == "Gifts") {
            id = kobold_item_text(kobold_list_get(rows, i), "id");
        }
    }
    kobold_list_unref(rows);
    kobold_app_open_item(app, "series", id.c_str());
    INTERFACE_WAIT_FOR(findListRow(part(KOBOLD_TYPE_CONTENT), "A Gift"));
    clickButton(findListRow(part(KOBOLD_TYPE_CONTENT), "A Gift"), "Edit Book…");
    INTERFACE_WAIT_FOR(dialog() && findNamed(dialog(), "title"));
    GtkWidget *const title = findNamed(dialog(), "title");
    EQUAL(std::string(gtk_editable_get_text(GTK_EDITABLE(title))), std::string("A Gift"));
    INTERFACE_WAIT_FOR(findButton(dialog(), "Save"));
    CHECK(!click(findButton(dialog(), "Save")));
    gtk_editable_set_text(GTK_EDITABLE(title), "The Gift");
    clickButton(dialog(), "Save");
    INTERFACE_WAIT_FOR(findListRow(part(KOBOLD_TYPE_CONTENT), "The Gift"));
    INTERFACE_WAIT_FOR(adw_dialog_get_can_close(ADW_DIALOG(dialog())));

    library->server.setResponse("GET /search.json", {200, R"({"docs": [{"key": "/works/OL1W", "title": "Gift Book", "author_name": ["Somebody"], "publisher": ["Viz"]}]})"});
    library->server.setResponse("GET /books/v1/volumes", {200, R"({"items": []})"});
    GtkWidget *const find = findRow(dialog(), "Find Metadata…");
    CHECK(find);
    g_signal_emit_by_name(find, "activated");
    GtkWidget *result = nullptr;
    INTERFACE_WAIT_FOR(result = findWidget(dialog(), [](GtkWidget *widget) {
        return ADW_IS_ACTION_ROW(widget) && std::string(adw_preferences_row_get_title(ADW_PREFERENCES_ROW(widget))).find("Gift Book") != std::string::npos;
    }));
    g_signal_emit_by_name(result, "activated");
    INTERFACE_WAIT_FOR(findLabel(dialog(), "Found: Viz"));
    clickButton(dialog(), "Apply");
    // Only the checked fields: the title that was typed stays.
    INTERFACE_WAIT_FOR(findNamed(dialog(), "publisher") && std::string(gtk_editable_get_text(GTK_EDITABLE(findNamed(dialog(), "publisher")))) == "Viz");
    EQUAL(std::string(gtk_editable_get_text(GTK_EDITABLE(findNamed(dialog(), "title")))), std::string("The Gift"));

    // What is typed is not lost by closing.
    gtk_editable_set_text(GTK_EDITABLE(findNamed(dialog(), "title")), "Another");
    GtkWidget *const editor = dialog();
    adw_dialog_close(ADW_DIALOG(editor));
    INTERFACE_WAIT_FOR(findButton(window, "Discard"));
    clickButton(window, "Discard");
    INTERFACE_WAIT_FOR(!dialog());
}

TEST(changesTheBooksOfAKobo)
{
    Files::remove(library->media + "/KOBOeReader/.kobo/KoboReader.sqlite");
    createKoboBooksDatabase(library->media + "/KOBOeReader");
    connectToKomga();
    openSettings("kobos");
    g_signal_emit_by_name(findRow(dialog(), stateText(KOBOLD_TOPIC_KOBO, "name")), "activated");
    INTERFACE_WAIT_FOR(findButton(dialog(), "Manage…"));
    clickButton(dialog(), "Manage…");
    INTERFACE_WAIT_FOR(findListRow(dialog(), "Lanterns 1"));
    GtkWidget *const books = dialog();
    gtk_check_button_set_active(GTK_CHECK_BUTTON(firstOf(findListRow(books, "Lanterns 1"), GTK_TYPE_CHECK_BUTTON)), TRUE);
    INTERFACE_WAIT_FOR(findLabel(books, "1 checked"));
    gtk_widget_activate_action(firstOf(books, GTK_TYPE_LIST_VIEW), "books.hide", nullptr);
    INTERFACE_WAIT_FOR(findLabel(window, "The Kobo's database is backed up first."));
    clickButton(window, "Apply");
    INTERFACE_WAIT_FOR(findLabel(books, "1 hidden"));
    INTERFACE_WAIT_FOR(findButton(window, "Eject Now"));

    GtkWidget *const stack = firstOf(books, ADW_TYPE_VIEW_STACK);
    adw_view_stack_set_visible_child_name(ADW_VIEW_STACK(stack), "history");
    INTERFACE_WAIT_FOR(findButton(stack, "Undo") && gtk_widget_is_sensitive(findButton(stack, "Undo")));
    clickButton(stack, "Undo");
    INTERFACE_WAIT_FOR(findLabel(stack, "undone"));
    adw_view_stack_set_visible_child_name(ADW_VIEW_STACK(stack), "backups");
    INTERFACE_WAIT_FOR(findButton(stack, "Restore…"));
}

TEST_MAIN
