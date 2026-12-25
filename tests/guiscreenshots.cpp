// SPDX-License-Identifier: MIT

// Takes the screenshots of the README; scripts/demo/screenshots.sh prepares the demo data and runs it.
// Usage: kobold-gui-screenshots <output folder> <series to open>

#include "kobold-dialogs.h"
#include "kobold-kobo-books.h"
#include "kobold-settings.h"
#include "kobold-window.h"
#include "support/interface.h"

#include <cstdio>
#include <functional>
#include <string>

using namespace Kobold::Testing;

namespace
{
KoboldApp *app = nullptr;
GtkWidget *window = nullptr;
std::string folder;
int failures = 0;

bool waitFor(const std::function<bool()> &condition, int milliseconds = 20000)
{
    const gint64 end = g_get_monotonic_time() + milliseconds * gint64(1000);
    while (!condition()) {
        if (g_get_monotonic_time() > end) {
            return false;
        }
        if (!g_main_context_iteration(nullptr, FALSE)) {
            g_usleep(1000);
        }
    }
    return true;
}

// Long enough for the animations and the covers.
void settle(int milliseconds = 900)
{
    waitFor([] {
        return false;
    }, milliseconds);
}

void need(const char *what, const std::function<bool()> &condition)
{
    if (!waitFor(condition)) {
        std::fprintf(stderr, "error: %s\n", what);
        ++failures;
    }
}

void take(const std::string &name)
{
    settle();
    const std::string path = folder + "/" + name + ".png";
    if (!saveWindow(window, path)) {
        std::fprintf(stderr, "error: cannot write %s\n", path.c_str());
        ++failures;
    }
}

const KoboldItem *state(KoboldTopic topic)
{
    return kobold_app_get_state(app, topic);
}

void closeDialog()
{
    if (AdwDialog *const dialog = adw_application_window_get_visible_dialog(ADW_APPLICATION_WINDOW(window))) {
        adw_dialog_force_close(dialog);
    }
    settle(400);
}

void resize(int width, int height)
{
    gtk_window_set_default_size(GTK_WINDOW(window), width, height);
    settle(500);
}

void openSettings(const char *page)
{
    adw_dialog_present(kobold_settings_new(app, page), window);
}

std::string idOf(KoboldTopic topic, const std::string &title)
{
    KoboldList *const rows = kobold_app_get(app, topic);
    std::string id;
    for (guint i = 0; i < kobold_list_size(rows); ++i) {
        if (title == kobold_item_text(kobold_list_get(rows, i), "title")) {
            id = kobold_item_text(kobold_list_get(rows, i), "id");
        }
    }
    kobold_list_unref(rows);
    return id;
}

bool idle()
{
    return !kobold_item_flag(state(KOBOLD_TOPIC_OPERATION), "busy");
}

} // namespace

int main(int argc, char **argv)
{
    if (argc != 3 || g_strcmp0(g_getenv("KOBOLD_KEYCHAIN"), "memory") != 0) {
        std::fprintf(stderr, "usage: scripts/demo/screenshots.sh\n");
        return 2;
    }
    folder = argv[1];
    kobold_translations_setup();
    // Not registered anywhere: there is no session bus.
    GtkApplication *const application = GTK_APPLICATION(adw_application_new("me.kodara.kobold", G_APPLICATION_NON_UNIQUE));
    g_application_register(G_APPLICATION(application), nullptr, nullptr);
    kobold_gui_add_style();
    kobold_window_set_shortcuts(application);
    char *const icons = kobold_icons_folder();
    app = kobold_app_new(icons);
    g_free(icons);
    window = kobold_window_new(application, app);
    resize(1240, 780);
    gtk_window_present(GTK_WINDOW(window));
    kobold_app_start(app);
    kobold_app_save_api_key(app, "demo");
    need("Komga is not ready", [] {
        return g_str_equal(kobold_item_text(state(KOBOLD_TOPIC_KOMGA), "state"), "ready") && kobold_item_flag(state(KOBOLD_TOPIC_KOBO), "connected");
    });
    settle(1500);
    take("1-start");

    kobold_app_open_item(app, "series", idOf(KOBOLD_TOPIC_SIDEBAR, argv[2]).c_str());
    need("the series does not open", [] {
        return *kobold_item_text(state(KOBOLD_TOPIC_CONTENT), "title") != '\0' && !kobold_item_flag(state(KOBOLD_TOPIC_CONTENT), "loading");
    });
    take("2-series");
    adw_style_manager_set_color_scheme(adw_style_manager_get_default(), ADW_COLOR_SCHEME_FORCE_DARK);
    take("3-dark");
    adw_style_manager_set_color_scheme(adw_style_manager_get_default(), ADW_COLOR_SCHEME_DEFAULT);

    kobold_app_sync(app, TRUE);
    need("the preview does not end", [] {
        return kobold_item_number(state(KOBOLD_TOPIC_OPERATION), "number") > 0 && idle();
    });
    take("4-preview");
    closeDialog();

    resize(800, 780);
    take("5-medium");
    // The border of a window without a compositor is 5 pixels wide.
    resize(370, 730);
    take("5-narrow");
    GtkWidget *const split = findWidget(window, [](GtkWidget *widget) {
        return ADW_IS_NAVIGATION_SPLIT_VIEW(widget);
    });
    adw_navigation_split_view_set_show_content(ADW_NAVIGATION_SPLIT_VIEW(split), TRUE);
    take("5-narrow-series");
    gtk_widget_activate_action(window, "win.show-kobo", nullptr);
    take("5-narrow-kobo");
    gtk_widget_activate_action(window, "win.show-kobo", nullptr);
    openSettings("komga");
    take("5-narrow-settings");
    closeDialog();
    kobold_show_kobo_books(window, app, kobold_item_text(state(KOBOLD_TOPIC_KOBO), "serial"));
    take("5-narrow-kobo-books");
    closeDialog();
    resize(1240, 780);

    for (const char *const page : {"komga", "kobos", "shelves", "parental", "application"}) {
        openSettings(page);
        take(std::string("6-settings-") + page);
        if (g_str_equal(page, "kobos")) {
            GtkWidget *const row = findRow(window, kobold_item_text(state(KOBOLD_TOPIC_KOBO), "name"));
            if (row) {
                g_signal_emit_by_name(row, "activated");
            }
            take("6-settings-kobo");
        }
        closeDialog();
    }
    kobold_show_kobo_books(window, app, kobold_item_text(state(KOBOLD_TOPIC_KOBO), "serial"));
    take("7-kobo-books");
    closeDialog();
    gtk_widget_activate_action(window, "win.diagnostics", nullptr);
    need("the checks do not end", [] {
        return !kobold_item_flag(state(KOBOLD_TOPIC_CHECKS), "running");
    });
    take("8-diagnostics");
    closeDialog();
    kobold_ask_pin(window, app, KOBOLD_PIN_ENABLE);
    take("9-pin");
    closeDialog();
    gtk_widget_activate_action(window, "win.shortcuts", nullptr);
    take("9-shortcuts");
    closeDialog();
    gtk_widget_activate_action(window, "win.about", nullptr);
    take("9-about");
    closeDialog();

    gtk_window_destroy(GTK_WINDOW(window));
    g_object_unref(app);
    g_object_unref(application);
    return failures == 0 ? 0 : 1;
}
