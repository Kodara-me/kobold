/* SPDX-License-Identifier: MIT */

#include "kobold-window.h"
#include "kobold-content.h"
#include "kobold-dialogs.h"
#include "kobold-library.h"
#include "kobold-pane.h"
#include "kobold-settings.h"

#include <glib/gstdio.h>

/* How often the user's activity is told, for the lock of parental control. */
#define TOUCH_INTERVAL (5 * G_USEC_PER_SEC)

struct _KoboldWindow
{
  AdwApplicationWindow parent_instance;
  KoboldApp *app;
  GtkWidget *split;
  GtkWidget *overlay;
  GtkWidget *library;
  AdwNavigationPage *content_page;
  GtkWidget *library_banner;
  GtkWidget *content_banner;
  GtkWidget *lock;
  GtkWidget *library_toggle;
  AdwDialog *operation; /* Weak. */
  gint64 operation_number;
  gint64 touched;
};

G_DEFINE_FINAL_TYPE (KoboldWindow, kobold_window, ADW_TYPE_APPLICATION_WINDOW)

/* --- The size, kept between sessions --- */

static char *
state_path (void)
{
  return g_build_filename (g_get_user_state_dir (), "kobold", "window.ini", NULL);
}

static void
restore_size (KoboldWindow *self)
{
  int width = 1200;
  int height = 760;
  g_autoptr (GKeyFile) state = g_key_file_new ();
  g_autofree char *path = state_path ();
  if (g_key_file_load_from_file (state, path, G_KEY_FILE_NONE, NULL))
    {
      int saved_width = g_key_file_get_integer (state, "Window", "Width", NULL);
      int saved_height = g_key_file_get_integer (state, "Window", "Height", NULL);
      if (saved_width >= 360 && saved_height >= 300)
        {
          width = saved_width;
          height = saved_height;
        }
      if (g_key_file_get_boolean (state, "Window", "Maximized", NULL))
        gtk_window_maximize (GTK_WINDOW (self));
    }
  gtk_window_set_default_size (GTK_WINDOW (self), width, height);
}

static void
save_size (KoboldWindow *self)
{
  int width, height;
  gtk_window_get_default_size (GTK_WINDOW (self), &width, &height);
  g_autoptr (GKeyFile) state = g_key_file_new ();
  g_key_file_set_integer (state, "Window", "Width", width);
  g_key_file_set_integer (state, "Window", "Height", height);
  g_key_file_set_boolean (state, "Window", "Maximized", gtk_window_is_maximized (GTK_WINDOW (self)));
  g_autofree char *path = state_path ();
  g_autofree char *folder = g_path_get_dirname (path);
  g_autoptr (GError) error = NULL;
  g_mkdir_with_parents (folder, 0700);
  if (!g_key_file_save_to_file (state, path, &error))
    g_warning ("the size of the window was not saved: %s", error->message);
}

/* --- Closing --- */

static void
quit (gpointer owner, const char *data)
{
  save_size (owner);
  gtk_window_destroy (GTK_WINDOW (owner));
}

/* The dialog of an operation that runs cannot be closed: closing the window comes here too, before the window hears of it. */
static void
ask_to_quit (KoboldWindow *self)
{
  kobold_confirm (GTK_WIDGET (self), C_ ("@title:dialog", "Operation in Progress"), _ ("Kobold is still working with the Kobo. Quitting now may leave the sync unfinished."), C_ ("@action:button", "Quit Anyway"), TRUE, quit, NULL);
}

static gboolean
kobold_window_close_request (GtkWindow *window)
{
  KoboldWindow *self = KOBOLD_WINDOW (window);
  if (kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_OPERATION), "busy"))
    {
      ask_to_quit (self);
      return TRUE;
    }
  save_size (self);
  return GTK_WINDOW_CLASS (kobold_window_parent_class)->close_request (window);
}

/* --- What the window shows --- */

static void
set_enabled (KoboldWindow *self, const char *name, gboolean enabled)
{
  g_simple_action_set_enabled (G_SIMPLE_ACTION (g_action_map_lookup_action (G_ACTION_MAP (self), name)), enabled);
}

static void
update (gpointer data)
{
  KoboldWindow *self = data;
  const KoboldItem *komga = kobold_app_get_state (self->app, KOBOLD_TOPIC_KOMGA);
  const char *state = kobold_item_text (komga, "state");
  gboolean ready = g_str_equal (state, "ready");
  gboolean busy = kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_OPERATION), "busy");
  gboolean connected = kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_KOBO), "connected");
  const char *const with_kobo[] = { "sync", "preview", "send-progress", "preview-progress" };
  for (guint i = 0; i < G_N_ELEMENTS (with_kobo); i++)
    set_enabled (self, with_kobo[i], connected && ready && !busy);
  set_enabled (self, "sync-all", ready && !busy);
  set_enabled (self, "eject", connected && !busy);
  set_enabled (self, "reload-kobos", !busy);
  set_enabled (self, "reload-library", ready && !kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_LIBRARY), "loading"));

  /* Without a key, shelves alone are enough: nothing is wrong then. */
  gboolean wrong = !ready && !g_str_equal (state, "connecting") && !(g_str_equal (state, "noKey") && kobold_item_flag (komga, "hasShelves"));
  gboolean narrow = adw_navigation_split_view_get_collapsed (ADW_NAVIGATION_SPLIT_VIEW (self->split));
  GtkWidget *banners[] = { self->library_banner, self->content_banner };
  for (guint i = 0; i < G_N_ELEMENTS (banners); i++)
    {
      adw_banner_set_title (ADW_BANNER (banners[i]), wrong ? kobold_item_text (komga, "message") : "");
      adw_banner_set_revealed (ADW_BANNER (banners[i]), wrong && (i == 1 || narrow));
    }
  gtk_widget_set_visible (self->library_toggle, narrow);

  const char *title = kobold_item_text (kobold_app_get_state (self->app, KOBOLD_TOPIC_CONTENT), "title");
  adw_navigation_page_set_title (self->content_page, *title != '\0' ? title : _ ("Kobold"));

  const KoboldItem *parental = kobold_app_get_state (self->app, KOBOLD_TOPIC_PARENTAL);
  gboolean locked = kobold_item_flag (parental, "locked");
  gtk_widget_set_visible (self->lock, kobold_item_flag (parental, "enabled"));
  gtk_button_set_icon_name (GTK_BUTTON (self->lock), locked ? "changes-prevent-symbolic" : "changes-allow-symbolic");
  kobold_name_widget (self->lock, locked ? _ ("Adult content is hidden; enter the PIN to show it") : _ ("Hide adult content again"));
}

static void
operation_changed (gpointer data)
{
  KoboldWindow *self = data;
  update (self);
  gint64 number = kobold_item_number (kobold_app_get_state (self->app, KOBOLD_TOPIC_OPERATION), "number");
  if (number == self->operation_number)
    return;
  self->operation_number = number;
  if (self->operation != NULL)
    return;
  g_set_weak_pointer (&self->operation, kobold_show_operation (GTK_WIDGET (self), self->app));
  g_signal_connect_object (self->operation, "close-attempt", G_CALLBACK (ask_to_quit), self, G_CONNECT_SWAPPED);
}

static void
happened (KoboldWindow *self, guint event, gboolean ok, const char *message)
{
  switch ((KoboldEvent) event)
    {
    case KOBOLD_EVENT_MOUNT:
    case KOBOLD_EVENT_SERIES_SET:
      kobold_toast (GTK_WIDGET (self), message);
      break;
    case KOBOLD_EVENT_CREDENTIALS_NEEDED:
      kobold_ask_credentials (GTK_WIDGET (self), self->app);
      break;
    case KOBOLD_EVENT_REMOVALS:
      kobold_ask_removals (GTK_WIDGET (self), self->app);
      break;
    case KOBOLD_EVENT_PARENTAL:
    case KOBOLD_EVENT_API_KEY:
    case KOBOLD_EVENT_LOOKUP:
      /* For the dialog that asked. */
      break;
    }
}

/* Something was opened: on a narrow window, it takes the place of what it was opened from. */
static void
show_content (KoboldWindow *self)
{
  adw_navigation_split_view_set_show_content (ADW_NAVIGATION_SPLIT_VIEW (self->split), TRUE);
  if (adw_overlay_split_view_get_collapsed (ADW_OVERLAY_SPLIT_VIEW (self->overlay)))
    adw_overlay_split_view_set_show_sidebar (ADW_OVERLAY_SPLIT_VIEW (self->overlay), FALSE);
}

static gboolean
user_did_something (KoboldWindow *self, GdkEvent *event)
{
  gint64 now = g_get_monotonic_time ();
  if (now - self->touched >= TOUCH_INTERVAL)
    {
      self->touched = now;
      kobold_app_touch (self->app);
    }
  return GDK_EVENT_PROPAGATE;
}

/* --- Actions --- */

static void
settings_activated (GSimpleAction *action, GVariant *page, gpointer data)
{
  KoboldWindow *self = data;
  const char *name = g_variant_get_string (page, NULL);
  adw_dialog_present (kobold_settings_new (self->app, *name != '\0' ? name : NULL), GTK_WIDGET (self));
}

static void
diagnostics_activated (GSimpleAction *action, GVariant *parameter, gpointer data)
{
  KoboldWindow *self = data;
  kobold_show_diagnostics (GTK_WIDGET (self), self->app);
}

static void
about_activated (GSimpleAction *action, GVariant *parameter, gpointer data)
{
  AdwDialog *dialog = adw_about_dialog_new ();
  AdwAboutDialog *about = ADW_ABOUT_DIALOG (dialog);
  adw_about_dialog_set_application_name (about, _ ("Kobold"));
  adw_about_dialog_set_application_icon (about, "me.kodara.kobold");
  adw_about_dialog_set_version (about, kobold_version ());
  adw_about_dialog_set_comments (about, _ ("Synchronize Komga books with a Kobo e-reader"));
  adw_about_dialog_set_developer_name (about, "Jonathan St-Michel");
  adw_about_dialog_set_license_type (about, GTK_LICENSE_MIT_X11);
  adw_about_dialog_set_copyright (about, "© 2026 Jonathan St-Michel");
  adw_about_dialog_set_website (about, "https://github.com/Kodara-me/kobold");
  adw_about_dialog_set_issue_url (about, "https://github.com/Kodara-me/kobold/issues");
  const char *const authors[] = { "Jonathan St-Michel https://github.com/jstmichel", NULL };
  adw_about_dialog_set_developers (about, (const char **) authors);
  const char *const kira[] = { "Kira https://github.com/kira-kodara", NULL };
  adw_about_dialog_add_credit_section (about, C_ ("@info:credit", "AI pair programmer: specifications and code"), (const char **) kira);
  adw_dialog_present (dialog, GTK_WIDGET (data));
}

static void
shortcuts_activated (GSimpleAction *action, GVariant *parameter, gpointer data)
{
  AdwDialog *dialog = adw_shortcuts_dialog_new ();
  const struct
  {
    const char *title;
    const char *action;
  } shortcuts[] = { { _ ("Sync"), "win.sync" },
                    { _ ("Preview the sync"), "win.preview" },
                    { _ ("Search the library"), "win.search" },
                    { _ ("Reload the library"), "win.reload-library" },
                    { _ ("Look for Kobos"), "win.reload-kobos" },
                    { _ ("Show or hide the Kobo panel"), "win.show-kobo" },
                    { _ ("Preferences"), "win.settings::" },
                    { _ ("Close the window"), "window.close" } };
  AdwShortcutsSection *section = adw_shortcuts_section_new (NULL);
  for (guint i = 0; i < G_N_ELEMENTS (shortcuts); i++)
    adw_shortcuts_section_add (section, adw_shortcuts_item_new_from_action (shortcuts[i].title, shortcuts[i].action));
  adw_shortcuts_dialog_add (ADW_SHORTCUTS_DIALOG (dialog), section);
  adw_dialog_present (dialog, GTK_WIDGET (data));
}

static void
search_activated (GSimpleAction *action, GVariant *parameter, gpointer data)
{
  KoboldWindow *self = data;
  adw_navigation_split_view_set_show_content (ADW_NAVIGATION_SPLIT_VIEW (self->split), FALSE);
  kobold_library_focus_search (KOBOLD_LIBRARY (self->library));
}

/* The actions that only ask the application for something. */
static void
plain_activated (GSimpleAction *action, GVariant *parameter, gpointer data)
{
  KoboldWindow *self = data;
  const char *name = g_action_get_name (G_ACTION (action));
  if (g_str_equal (name, "sync"))
    kobold_app_sync (self->app, FALSE);
  else if (g_str_equal (name, "preview"))
    kobold_app_sync (self->app, TRUE);
  else if (g_str_equal (name, "sync-all"))
    kobold_app_sync_all (self->app, FALSE);
  else if (g_str_equal (name, "send-progress"))
    kobold_app_send_progress (self->app, FALSE);
  else if (g_str_equal (name, "preview-progress"))
    kobold_app_send_progress (self->app, TRUE);
  else if (g_str_equal (name, "eject"))
    kobold_app_eject_kobo (self->app, kobold_item_text (kobold_app_get_state (self->app, KOBOLD_TOPIC_KOBO), "serial"));
  else if (g_str_equal (name, "reload-kobos"))
    kobold_app_reload_kobos (self->app);
  else if (g_str_equal (name, "reload-library"))
    kobold_app_reload_library (self->app);
}

static void
lock_clicked (KoboldWindow *self)
{
  if (kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_PARENTAL), "locked"))
    kobold_ask_pin (GTK_WIDGET (self), self->app, KOBOLD_PIN_UNLOCK);
  else
    kobold_app_lock_parental (self->app);
}

static void
banner_clicked (KoboldWindow *self)
{
  adw_dialog_present (kobold_settings_new (self->app, "komga"), GTK_WIDGET (self));
}

void
kobold_window_set_shortcuts (GtkApplication *application)
{
  static const struct
  {
    const char *action;
    const char *keys[3];
  } shortcuts[] = { { "win.sync", { "<Control>s" } },        { "win.preview", { "<Control>p" } },   { "win.search", { "<Control>f" } },        { "win.reload-library", { "F5", "<Control>r" } },
                    { "win.reload-kobos", { "<Control>k" } }, { "win.show-kobo", { "F9" } },       { "win.settings::", { "<Control>comma" } }, { "win.shortcuts", { "<Control>question" } },
                    { "window.close", { "<Control>w", "<Control>q" } } };
  for (guint i = 0; i < G_N_ELEMENTS (shortcuts); i++)
    gtk_application_set_accels_for_action (application, shortcuts[i].action, shortcuts[i].keys);
}

/* --- The window --- */

static void
kobold_window_dispose (GObject *object)
{
  KoboldWindow *self = KOBOLD_WINDOW (object);
  g_clear_weak_pointer (&self->operation);
  /* The action holds the view, which holds the buttons that follow the action. */
  g_action_map_remove_action (G_ACTION_MAP (self), "show-kobo");
  g_clear_object (&self->app);
  G_OBJECT_CLASS (kobold_window_parent_class)->dispose (object);
}

static void
kobold_window_class_init (KoboldWindowClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = kobold_window_dispose;
  GTK_WINDOW_CLASS (klass)->close_request = kobold_window_close_request;
}

static void
kobold_window_init (KoboldWindow *self)
{
}

static GtkWidget *
make_menu (void)
{
  static const struct
  {
    int section;
    const char *label;
    const char *action;
  } entries[] = { { 0, NC_ ("@action:inmenu", "Sync All Connected Kobos"), "win.sync-all" },
                  { 0, NC_ ("@action:inmenu", "Send Reading Progress"), "win.send-progress" },
                  { 0, NC_ ("@action:inmenu", "Preview Reading Progress"), "win.preview-progress" },
                  { 1, NC_ ("@action:inmenu", "Reload Library"), "win.reload-library" },
                  { 1, NC_ ("@action:inmenu", "Diagnostics"), "win.diagnostics" },
                  { 2, NC_ ("@action:inmenu", "Preferences"), "win.settings::" },
                  { 2, NC_ ("@action:inmenu", "Keyboard Shortcuts"), "win.shortcuts" },
                  { 2, NC_ ("@action:inmenu", "About Kobold"), "win.about" } };
  g_autoptr (GMenu) menu = g_menu_new ();
  for (int section = 0; section < 3; section++)
    {
      g_autoptr (GMenu) items = g_menu_new ();
      for (guint i = 0; i < G_N_ELEMENTS (entries); i++)
        if (entries[i].section == section)
          g_menu_append (items, g_dpgettext2 (NULL, "@action:inmenu", entries[i].label), entries[i].action);
      g_menu_append_section (menu, NULL, G_MENU_MODEL (items));
    }
  GtkWidget *button = gtk_menu_button_new ();
  gtk_menu_button_set_icon_name (GTK_MENU_BUTTON (button), "open-menu-symbolic");
  gtk_menu_button_set_menu_model (GTK_MENU_BUTTON (button), G_MENU_MODEL (menu));
  gtk_menu_button_set_primary (GTK_MENU_BUTTON (button), TRUE);
  kobold_name_widget (button, C_ ("@action:button", "Main Menu"));
  return button;
}

/* A page with its header bar, and a banner under it. */
static GtkWidget *
make_page (GtkWidget *header, GtkWidget *banner, GtkWidget *content)
{
  GtkWidget *view = adw_toolbar_view_new ();
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), header);
  if (banner != NULL)
    adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), banner);
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), content);
  return view;
}

static GtkWidget *
make_banner (KoboldWindow *self)
{
  GtkWidget *banner = adw_banner_new ("");
  adw_banner_set_use_markup (ADW_BANNER (banner), FALSE);
  adw_banner_set_button_label (ADW_BANNER (banner), C_ ("@action:button", "Open Preferences…"));
  g_signal_connect_object (banner, "button-clicked", G_CALLBACK (banner_clicked), self, G_CONNECT_SWAPPED);
  return banner;
}

/* Shows or hides the Kobo; as an action, it is also in the keyboard shortcuts. */
static GtkWidget *
make_toggle (void)
{
  GtkWidget *toggle = gtk_toggle_button_new ();
  gtk_button_set_icon_name (GTK_BUTTON (toggle), "tablet-symbolic");
  gtk_actionable_set_action_name (GTK_ACTIONABLE (toggle), "win.show-kobo");
  kobold_name_widget (toggle, C_ ("@action:inmenu", "Show Kobo Panel"));
  return toggle;
}

static void
add_breakpoint (KoboldWindow *self, const char *condition, gboolean narrow)
{
  AdwBreakpoint *breakpoint = adw_breakpoint_new (adw_breakpoint_condition_parse (condition));
  g_auto (GValue) yes = G_VALUE_INIT;
  g_value_init (&yes, G_TYPE_BOOLEAN);
  g_value_set_boolean (&yes, TRUE);
  adw_breakpoint_add_setter (breakpoint, G_OBJECT (self->overlay), "collapsed", &yes);
  if (narrow)
    adw_breakpoint_add_setter (breakpoint, G_OBJECT (self->split), "collapsed", &yes);
  adw_application_window_add_breakpoint (ADW_APPLICATION_WINDOW (self), breakpoint);
}

GtkWidget *
kobold_window_new (GtkApplication *application, KoboldApp *app)
{
  KoboldWindow *self = g_object_new (KOBOLD_TYPE_WINDOW, "application", application, "title", _ ("Kobold"), "icon-name", "me.kodara.kobold", "width-request", 360, "height-request", 300, NULL);
  self->app = g_object_ref (app);
  restore_size (self);
  static const GActionEntry actions[] = { { .name = "sync", .activate = plain_activated },
                                          { .name = "preview", .activate = plain_activated },
                                          { .name = "sync-all", .activate = plain_activated },
                                          { .name = "send-progress", .activate = plain_activated },
                                          { .name = "preview-progress", .activate = plain_activated },
                                          { .name = "eject", .activate = plain_activated },
                                          { .name = "reload-kobos", .activate = plain_activated },
                                          { .name = "reload-library", .activate = plain_activated },
                                          { .name = "search", .activate = search_activated },
                                          { .name = "settings", .activate = settings_activated, .parameter_type = "s" },
                                          { .name = "diagnostics", .activate = diagnostics_activated },
                                          { .name = "shortcuts", .activate = shortcuts_activated },
                                          { .name = "about", .activate = about_activated } };
  g_action_map_add_action_entries (G_ACTION_MAP (self), actions, G_N_ELEMENTS (actions), self);

  self->library = kobold_library_new (app);
  g_signal_connect_object (self->library, "opened", G_CALLBACK (show_content), self, G_CONNECT_SWAPPED);
  GtkWidget *library_header = adw_header_bar_new ();
  self->lock = kobold_icon_button ("changes-prevent-symbolic", "");
  g_signal_connect_object (self->lock, "clicked", G_CALLBACK (lock_clicked), self, G_CONNECT_SWAPPED);
  adw_header_bar_pack_start (ADW_HEADER_BAR (library_header), self->lock);
  self->library_toggle = make_toggle ();
  adw_header_bar_pack_end (ADW_HEADER_BAR (library_header), make_menu ());
  adw_header_bar_pack_end (ADW_HEADER_BAR (library_header), self->library_toggle);
  self->library_banner = make_banner (self);
  AdwNavigationPage *library_page = adw_navigation_page_new (make_page (library_header, self->library_banner, self->library), _ ("Library"));

  GtkWidget *content_header = adw_header_bar_new ();
  adw_header_bar_pack_end (ADW_HEADER_BAR (content_header), make_toggle ());
  self->content_banner = make_banner (self);
  self->content_page = adw_navigation_page_new (make_page (content_header, self->content_banner, kobold_content_new (app)), _ ("Kobold"));

  self->split = adw_navigation_split_view_new ();
  adw_navigation_split_view_set_min_sidebar_width (ADW_NAVIGATION_SPLIT_VIEW (self->split), 240);
  adw_navigation_split_view_set_max_sidebar_width (ADW_NAVIGATION_SPLIT_VIEW (self->split), 340);
  adw_navigation_split_view_set_sidebar_width_fraction (ADW_NAVIGATION_SPLIT_VIEW (self->split), 0.36);
  adw_navigation_split_view_set_sidebar (ADW_NAVIGATION_SPLIT_VIEW (self->split), library_page);
  adw_navigation_split_view_set_content (ADW_NAVIGATION_SPLIT_VIEW (self->split), self->content_page);
  g_signal_connect_object (self->split, "notify::collapsed", G_CALLBACK (update), self, G_CONNECT_SWAPPED);

  GtkWidget *pane = kobold_pane_new (app);
  g_signal_connect_object (pane, "opened", G_CALLBACK (show_content), self, G_CONNECT_SWAPPED);
  GtkWidget *pane_header = adw_header_bar_new ();
  adw_header_bar_set_title_widget (ADW_HEADER_BAR (pane_header), adw_window_title_new (_ ("Kobo"), ""));
  self->overlay = adw_overlay_split_view_new ();
  adw_overlay_split_view_set_sidebar_position (ADW_OVERLAY_SPLIT_VIEW (self->overlay), GTK_PACK_END);
  adw_overlay_split_view_set_min_sidebar_width (ADW_OVERLAY_SPLIT_VIEW (self->overlay), 300);
  adw_overlay_split_view_set_max_sidebar_width (ADW_OVERLAY_SPLIT_VIEW (self->overlay), 360);
  adw_overlay_split_view_set_sidebar_width_fraction (ADW_OVERLAY_SPLIT_VIEW (self->overlay), 0.28);
  adw_overlay_split_view_set_content (ADW_OVERLAY_SPLIT_VIEW (self->overlay), self->split);
  adw_overlay_split_view_set_sidebar (ADW_OVERLAY_SPLIT_VIEW (self->overlay), make_page (pane_header, NULL, pane));
  g_autoptr (GPropertyAction) show = g_property_action_new ("show-kobo", self->overlay, "show-sidebar");
  g_action_map_add_action (G_ACTION_MAP (self), G_ACTION (show));

  GtkWidget *toasts = adw_toast_overlay_new ();
  adw_toast_overlay_set_child (ADW_TOAST_OVERLAY (toasts), self->overlay);
  adw_application_window_set_content (ADW_APPLICATION_WINDOW (self), toasts);
  /* The last one that applies wins. */
  add_breakpoint (self, "max-width: 960sp", FALSE);
  add_breakpoint (self, "max-width: 620sp", TRUE);

  GtkEventController *events = gtk_event_controller_legacy_new ();
  gtk_event_controller_set_propagation_phase (events, GTK_PHASE_CAPTURE);
  g_signal_connect_object (events, "event", G_CALLBACK (user_did_something), self, G_CONNECT_SWAPPED);
  gtk_widget_add_controller (GTK_WIDGET (self), events);

  const KoboldTopic topics[] = { KOBOLD_TOPIC_KOMGA, KOBOLD_TOPIC_KOBO, KOBOLD_TOPIC_LIBRARY, KOBOLD_TOPIC_CONTENT, KOBOLD_TOPIC_PARENTAL };
  for (guint i = 0; i < G_N_ELEMENTS (topics); i++)
    kobold_watch (app, topics[i], update, self);
  kobold_watch (app, KOBOLD_TOPIC_OPERATION, operation_changed, self);
  kobold_watch_events (app, G_CALLBACK (happened), self);
  update (self);
  return GTK_WIDGET (self);
}
