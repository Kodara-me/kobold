/* SPDX-License-Identifier: MIT */

#include "kobold-settings.h"
#include "kobold-dialogs.h"
#include "kobold-kobo-books.h"

/* The settings of one Kobo, on a page of their own. */
typedef struct
{
  char *serial;
  AdwNavigationPage *page;
  GtkWidget *model;
  GtkWidget *name;
  GtkWidget *profile;
  GtkWidget *books;
  GtkWidget *backup;
  GtkWidget *sync_state;
  GtkWidget *install;
  GtkWidget *reinstall;
  GtkWidget *change_key;
  GtkWidget *reset;
  GtkWidget *uninstall;
  GtkWidget *sideload;
  GtkWidget *sideload_button;
  GtkWidget *result;
  char *shown_name;
  gboolean asked; /* The result of the last action is about this Kobo. */
  gboolean running;
} KoboPage;

struct _KoboldSettings
{
  AdwPreferencesDialog parent_instance;
  KoboldApp *app;
  gboolean updating;

  GtkWidget *url;
  char *shown_url;
  GtkWidget *komga_state;
  GtkWidget *key;

  GtkWidget *eject;
  GtkWidget *series;
  GtkWidget *steps;
  GtkWidget *kobos;
  GPtrArray *kobo_rows;
  KoboPage *kobo;

  GtkWidget *create;
  GtkWidget *add;
  GtkWidget *shelf_name;
  GtkWidget *shelf_status;
  GtkWidget *shelves;
  GPtrArray *shelf_rows;
  GtkWidget *edits;
  GtkWidget *comicvine;
  GtkWidget *remove_comicvine;

  GtkWidget *parental_state;
  GtkWidget *turn_on;
  GtkWidget *unlock;
  GtkWidget *lock;
  GtkWidget *turn_off;
  GtkWidget *rules;
  GtkWidget *age;
  GtkWidget *keywords;
  char *shown_keywords;
  GtkWidget *auto_lock;
  GtkWidget *genres;
  GPtrArray *genre_rows;

  GtkWidget *icons[3];
  GtkWidget *cache;
};

G_DEFINE_FINAL_TYPE (KoboldSettings, kobold_settings, ADW_TYPE_PREFERENCES_DIALOG)

static const char *const icon_names[] = { "peek", "sync", "face" };

static GtkWidget *
page_new (const char *name, const char *title, const char *icon)
{
  GtkWidget *page = adw_preferences_page_new ();
  adw_preferences_page_set_name (ADW_PREFERENCES_PAGE (page), name);
  adw_preferences_page_set_title (ADW_PREFERENCES_PAGE (page), title);
  adw_preferences_page_set_icon_name (ADW_PREFERENCES_PAGE (page), icon);
  return page;
}

static void
add_group (GtkWidget *page, GtkWidget *group)
{
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group));
}

static void
add_row (GtkWidget *group, GtkWidget *row)
{
  adw_preferences_group_add (ADW_PREFERENCES_GROUP (group), row);
}

static GtkWidget *
switch_row (const char *title, const char *subtitle)
{
  GtkWidget *row = adw_switch_row_new ();
  kobold_row_texts (row, title, subtitle);
  return row;
}

static const char *
typed (GtkWidget *row)
{
  return gtk_editable_get_text (GTK_EDITABLE (row));
}

/* Shows a value in an entry with an apply button, unless the user is changing it. */
static void
show_text (GtkWidget *row, char **shown, const char *text)
{
  if (g_strcmp0 (*shown, text) == 0)
    return;
  g_set_str (shown, text);
  adw_entry_row_set_show_apply_button (ADW_ENTRY_ROW (row), FALSE);
  gtk_editable_set_text (GTK_EDITABLE (row), text);
  adw_entry_row_set_show_apply_button (ADW_ENTRY_ROW (row), TRUE);
}

/* The rows of a list in a group, made again when the list changes. */
static void
replace_rows (KoboldSettings *self, GtkWidget *group, GPtrArray *rows, KoboldTopic topic, GtkWidget *(*make) (KoboldSettings *, const KoboldItem *))
{
  for (guint i = 0; i < rows->len; i++)
    adw_preferences_group_remove (ADW_PREFERENCES_GROUP (group), g_ptr_array_index (rows, i));
  g_ptr_array_set_size (rows, 0);
  g_autoptr (KoboldList) list = kobold_app_get (self->app, topic);
  for (guint i = 0; i < kobold_list_size (list); i++)
    {
      GtkWidget *row = make (self, kobold_list_get (list, i));
      add_row (group, row);
      g_ptr_array_add (rows, row);
    }
}

/* --- Komga --- */

static void
update_komga (gpointer data)
{
  KoboldSettings *self = data;
  const KoboldItem *komga = kobold_app_get_state (self->app, KOBOLD_TOPIC_KOMGA);
  show_text (self->url, &self->shown_url, kobold_item_text (komga, "url"));
  g_autofree char *connected = kobold_format (_ ("Connected as %1"), kobold_item_text (komga, "email"), NULL);
  gboolean ready = g_str_equal (kobold_item_text (komga, "state"), "ready");
  kobold_row_texts (self->komga_state, NULL, ready ? connected : kobold_item_text (komga, "message"));
}

static void
url_applied (KoboldSettings *self)
{
  kobold_app_set_komga_url (self->app, typed (self->url), self, kobold_toast_error);
}

static void
key_applied (KoboldSettings *self)
{
  if (*typed (self->key) == '\0')
    return;
  kobold_toast (GTK_WIDGET (self), _ ("Checking the key with Komga…"));
  kobold_app_save_api_key (self->app, typed (self->key));
}

static GtkWidget *
make_komga (KoboldSettings *self)
{
  GtkWidget *page = page_new ("komga", C_ ("@title", "Komga"), "network-server-symbolic");
  g_autofree char *example = kobold_format (_ ("For example %1"), "https://komga.example.com", NULL);
  GtkWidget *server = kobold_group (C_ ("@title:group", "Server"), example);
  self->url = adw_entry_row_new ();
  gtk_widget_set_name (self->url, "komga-url");
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (self->url), _ ("Server URL"));
  adw_entry_row_set_input_purpose (ADW_ENTRY_ROW (self->url), GTK_INPUT_PURPOSE_URL);
  g_signal_connect_object (self->url, "apply", G_CALLBACK (url_applied), self, G_CONNECT_SWAPPED);
  add_row (server, self->url);
  add_group (page, server);

  GtkWidget *account = kobold_group (C_ ("@title:group", "API Key"), _ ("Create one in Komga under My Account, API Keys. It is kept in the keyring of the system."));
  self->komga_state = adw_action_row_new ();
  kobold_row_texts (self->komga_state, _ ("Status"), NULL);
  gtk_widget_add_css_class (self->komga_state, "property");
  add_row (account, self->komga_state);
  self->key = adw_password_entry_row_new ();
  gtk_widget_set_name (self->key, "komga-key");
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (self->key), _ ("New API key"));
  adw_entry_row_set_show_apply_button (ADW_ENTRY_ROW (self->key), TRUE);
  g_signal_connect_object (self->key, "apply", G_CALLBACK (key_applied), self, G_CONNECT_SWAPPED);
  add_row (account, self->key);
  add_group (page, account);
  return page;
}

/* --- One Kobo --- */

static void
kobo_page_free (KoboPage *page)
{
  g_free (page->serial);
  g_free (page->shown_name);
  g_free (page);
}

static void
update_kobo_page (KoboldSettings *self)
{
  KoboPage *page = self->kobo;
  if (page == NULL)
    return;
  g_autoptr (KoboldList) list = kobold_app_get (self->app, KOBOLD_TOPIC_KOBOS);
  const KoboldItem *kobo = NULL;
  for (guint i = 0; i < kobold_list_size (list); i++)
    if (g_str_equal (kobold_item_text (kobold_list_get (list, i), "serial"), page->serial))
      kobo = kobold_list_get (list, i);
  if (kobo == NULL)
    return;
  const KoboldItem *state = kobold_app_get_state (self->app, KOBOLD_TOPIC_KOBO);
  gboolean connected = kobold_item_flag (kobo, "connected");
  gboolean ready = g_str_equal (kobold_item_text (kobold_app_get_state (self->app, KOBOLD_TOPIC_KOMGA), "state"), "ready");
  gboolean busy = kobold_item_flag (state, "syncBusy");
  gboolean installed = kobold_item_flag (kobo, "koboSync");

  adw_navigation_page_set_title (page->page, kobold_item_text (kobo, "name"));
  g_autofree char *serial = kobold_format (connected ? _ ("Serial %1, connected") : _ ("Serial %1, not connected"), page->serial, NULL);
  kobold_row_texts (page->model, kobold_item_text (kobo, "model"), serial);
  show_text (page->name, &page->shown_name, kobold_item_text (kobo, "name"));

  self->updating = TRUE;
  const char *profile = kobold_item_text (kobo, "profile");
  g_autoptr (KoboldList) profiles = kobold_app_get (self->app, KOBOLD_TOPIC_COMIC_PROFILES);
  guint chosen = 0;
  if (g_str_equal (kobold_item_text (kobo, "profileSource"), "override"))
    for (guint i = 0; i < kobold_list_size (profiles); i++)
      if (g_str_equal (kobold_item_text (kobold_list_get (profiles, i), "name"), profile))
        chosen = i + 1;
  adw_combo_row_set_selected (ADW_COMBO_ROW (page->profile), chosen);
  g_autofree char *with = kobold_format (_ ("Comics are converted with the KCC profile %1."), profile, NULL);
  kobold_row_texts (page->profile, NULL, *profile == '\0' ? _ ("No profile: comics are skipped for this Kobo.") : with);
  kobold_set_switch (page->backup, kobold_item_flag (kobo, "backupBeforeSync"));
  self->updating = FALSE;

  kobold_row_texts (page->books, NULL, connected ? _ ("See every book of the Kobo, hide or show them, with a backup and a way to undo.") : _ ("Connect the Kobo first."));
  gtk_widget_set_sensitive (page->books, connected);
  const char *message = kobold_item_text (kobo, "koboSyncMessage");
  kobold_row_texts (page->sync_state, NULL, !installed ? _ ("Not installed") : *message != '\0' ? message : _ ("Installed"));
  const char *reason = !connected ? _ ("Connect the Kobo first.") : !ready ? _ ("Komga is not ready.") : "";
  GtkWidget *on_kobo[] = { page->install, page->reinstall, page->uninstall };
  for (guint i = 0; i < G_N_ELEMENTS (on_kobo); i++)
    {
      gtk_widget_set_visible (on_kobo[i], i == 0 ? !installed : installed);
      gtk_widget_set_sensitive (on_kobo[i], connected && ready && !busy);
      kobold_row_texts (on_kobo[i], NULL, reason);
    }
  gtk_widget_set_visible (page->change_key, installed);
  gtk_widget_set_visible (page->reset, installed);
  gtk_widget_set_sensitive (page->change_key, ready && !busy);
  gtk_widget_set_sensitive (page->reset, ready && !busy);
  gboolean sideloaded = kobold_item_flag (kobo, "sideloaded");
  kobold_row_texts (page->sideload, NULL, !connected ? _ ("Connect the Kobo first.") : sideloaded ? _ ("On") : _ ("Off"));
  gtk_widget_set_sensitive (page->sideload, connected && !busy);
  gtk_button_set_label (GTK_BUTTON (page->sideload_button), sideloaded ? C_ ("@action:button", "Turn Off") : C_ ("@action:button", "Turn On"));
  g_object_set_data (G_OBJECT (page->sideload_button), "kobold-action", (gpointer) (sideloaded ? "sideloadOff" : "sideloadOn"));

  const char *result = busy ? _ ("Working…") : kobold_item_text (state, "syncResult");
  gtk_widget_set_visible (page->result, page->asked && *result != '\0');
  kobold_row_texts (page->result, result, NULL);
  /* The row can be out of sight. */
  if (page->running && !busy)
    kobold_toast (GTK_WIDGET (self), result);
  page->running = page->asked && busy;
  if (!busy && !kobold_item_flag (state, "syncResultOk"))
    gtk_widget_add_css_class (page->result, "error");
  else
    gtk_widget_remove_css_class (page->result, "error");
}

static void
run_kobo_sync (gpointer owner, const char *action)
{
  KoboldSettings *self = owner;
  if (self->kobo == NULL)
    return;
  self->kobo->asked = TRUE;
  kobold_app_run_kobo_sync (self->app, self->kobo->serial, action);
}

static void
sync_clicked (GtkButton *button, KoboldSettings *self)
{
  const char *action = g_object_get_data (G_OBJECT (button), "kobold-action");
  if (g_str_equal (action, "reset"))
    {
      g_autofree char *body = kobold_format (_ ("%1 will download every book again from Komga at its next sync."), self->kobo->shown_name, NULL);
      kobold_confirm (GTK_WIDGET (self), C_ ("@title:dialog", "Force Full Sync"), body, C_ ("@action:button", "Force Full Sync"), FALSE, run_kobo_sync, action);
      return;
    }
  if (g_str_equal (action, "sideloadOn") && gtk_widget_get_visible (self->kobo->uninstall))
    {
      g_autofree char *body = kobold_format (_ ("%1 uses the Komga sync. Sideload mode removes it. Continue?"), self->kobo->shown_name, NULL);
      kobold_confirm (GTK_WIDGET (self), C_ ("@title:dialog", "Turn On Sideload Mode"), body, C_ ("@action:button", "Turn On Sideload Mode"), FALSE, run_kobo_sync, action);
      return;
    }
  run_kobo_sync (self, action);
}

static void
name_applied (KoboldSettings *self)
{
  kobold_app_rename_kobo (self->app, self->kobo->serial, typed (self->kobo->name), self, kobold_toast_error);
}

static void
profile_chosen (KoboldSettings *self)
{
  if (self->updating || self->kobo == NULL)
    return;
  guint position = adw_combo_row_get_selected (ADW_COMBO_ROW (self->kobo->profile));
  g_autoptr (KoboldList) profiles = kobold_app_get (self->app, KOBOLD_TOPIC_COMIC_PROFILES);
  kobold_app_set_comic_profile (self->app, self->kobo->serial, position == 0 || position > kobold_list_size (profiles) ? "" : kobold_item_text (kobold_list_get (profiles, position - 1), "name"));
}

static void
backup_toggled (KoboldSettings *self)
{
  if (!self->updating && self->kobo != NULL)
    kobold_app_set_backup_before_sync (self->app, self->kobo->serial, adw_switch_row_get_active (ADW_SWITCH_ROW (self->kobo->backup)));
}

static void
books_clicked (KoboldSettings *self)
{
  kobold_show_kobo_books (GTK_WIDGET (self), self->app, self->kobo->serial);
}

static void
kobo_page_hidden (KoboldSettings *self)
{
  g_clear_pointer (&self->kobo, kobo_page_free);
}

static GtkWidget *
sync_row (KoboldSettings *self, const char *title, const char *subtitle, const char *button, const char *action)
{
  GtkWidget *made = NULL;
  GtkWidget *row = kobold_action_row (title, subtitle, button, G_CALLBACK (sync_clicked), self, &made);
  g_object_set_data (G_OBJECT (made), "kobold-action", (gpointer) action);
  return row;
}

static void
open_kobo (GtkWidget *row, KoboldSettings *self)
{
  g_clear_pointer (&self->kobo, kobo_page_free);
  KoboPage *kobo = g_new0 (KoboPage, 1);
  self->kobo = kobo;
  kobo->serial = g_strdup (g_object_get_data (G_OBJECT (row), "kobold-serial"));
  GtkWidget *content = adw_preferences_page_new ();

  GtkWidget *identity = kobold_group (NULL, NULL);
  kobo->model = adw_action_row_new ();
  add_row (identity, kobo->model);
  kobo->name = adw_entry_row_new ();
  gtk_widget_set_name (kobo->name, "kobo-name");
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (kobo->name), _ ("Name"));
  g_signal_connect_object (kobo->name, "apply", G_CALLBACK (name_applied), self, G_CONNECT_SWAPPED);
  add_row (identity, kobo->name);
  add_group (content, identity);

  GtkWidget *books = kobold_group (C_ ("@title:group", "Books"), NULL);
  GtkWidget *button = NULL;
  kobo->books = kobold_action_row (_ ("Books on the Kobo"), "", C_ ("@action:button", "Manage…"), NULL, NULL, &button);
  g_signal_connect_object (button, "clicked", G_CALLBACK (books_clicked), self, G_CONNECT_SWAPPED);
  add_row (books, kobo->books);
  kobo->backup = switch_row (C_ ("@option:check", "Back up the database before each sync"), _ ("Backups older than 90 days are removed; the five most recent are kept."));
  g_signal_connect_object (kobo->backup, "notify::active", G_CALLBACK (backup_toggled), self, G_CONNECT_SWAPPED);
  add_row (books, kobo->backup);
  g_autoptr (GtkStringList) names = gtk_string_list_new (NULL);
  gtk_string_list_append (names, C_ ("@item:inlistbox", "Automatic"));
  g_autoptr (KoboldList) profiles = kobold_app_get (self->app, KOBOLD_TOPIC_COMIC_PROFILES);
  for (guint i = 0; i < kobold_list_size (profiles); i++)
    gtk_string_list_append (names, kobold_item_text (kobold_list_get (profiles, i), "name"));
  kobo->profile = adw_combo_row_new ();
  kobold_row_texts (kobo->profile, _ ("Comic profile"), "");
  adw_combo_row_set_model (ADW_COMBO_ROW (kobo->profile), G_LIST_MODEL (names));
  g_signal_connect_object (kobo->profile, "notify::selected", G_CALLBACK (profile_chosen), self, G_CONNECT_SWAPPED);
  add_row (books, kobo->profile);
  add_group (content, books);

  GtkWidget *sync = kobold_group (C_ ("@title:group", "Komga Sync"), _ ("EPUB books come from Komga over Wi-Fi; comics and PDF stay with Kobold. The selection does not apply to EPUB books."));
  kobo->sync_state = adw_action_row_new ();
  kobold_row_texts (kobo->sync_state, _ ("Status"), NULL);
  gtk_widget_add_css_class (kobo->sync_state, "property");
  kobo->install = sync_row (self, _ ("Install on the Kobo"), "", C_ ("@action:button", "Install"), "install");
  kobo->reinstall = sync_row (self, _ ("Install again on the Kobo"), "", C_ ("@action:button", "Reinstall"), "reinstall");
  kobo->change_key = sync_row (self, _ ("Key of the Kobo"), _ ("Creates a new Komga key for this Kobo; the former one can then be deleted in Komga."), C_ ("@action:button", "Change Key…"), "changeKey");
  kobo->reset = sync_row (self, _ ("Full sync"), _ ("The Kobo downloads every book again from Komga."), C_ ("@action:button", "Force Full Sync…"), "reset");
  kobo->uninstall = sync_row (self, _ ("Remove from the Kobo"), "", C_ ("@action:button", "Uninstall"), "uninstall");
  GtkWidget *sync_rows[] = { kobo->sync_state, kobo->install, kobo->reinstall, kobo->change_key, kobo->reset, kobo->uninstall };
  for (guint i = 0; i < G_N_ELEMENTS (sync_rows); i++)
    add_row (sync, sync_rows[i]);
  add_group (content, sync);

  GtkWidget *sideload = kobold_group (C_ ("@title:group", "Sideload Mode"),
                                      _ ("The Kobo reads its own books without a Kobo account; Home becomes My Books and Discover becomes Activity. The Kobo no longer syncs, so it cannot be used with the Komga sync: turning one on "
                                         "turns the other off. The original configuration file is kept in .kobold on the Kobo."));
  kobo->sideload = kobold_action_row (_ ("Sideload mode"), "", "", G_CALLBACK (sync_clicked), self, &kobo->sideload_button);
  gtk_widget_set_name (kobo->sideload_button, "sideload");
  add_row (sideload, kobo->sideload);
  add_group (content, sideload);
  GtkWidget *outcome = kobold_group (NULL, NULL);
  kobo->result = adw_action_row_new ();
  adw_action_row_set_title_lines (ADW_ACTION_ROW (kobo->result), 0);
  add_row (outcome, kobo->result);
  add_group (content, outcome);

  GtkWidget *view = adw_toolbar_view_new ();
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), adw_header_bar_new ());
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), content);
  kobo->page = adw_navigation_page_new (view, " ");
  g_signal_connect_object (kobo->page, "hidden", G_CALLBACK (kobo_page_hidden), self, G_CONNECT_SWAPPED);
  update_kobo_page (self);
  adw_preferences_dialog_push_subpage (ADW_PREFERENCES_DIALOG (self), kobo->page);
}

/* --- The Kobos --- */

static GtkWidget *
make_kobo_row (KoboldSettings *self, const KoboldItem *kobo)
{
  GtkWidget *row = adw_action_row_new ();
  g_autofree char *details = kobold_item_flag (kobo, "connected") ? g_strdup_printf ("%s · %s", kobold_item_text (kobo, "model"), _ ("Connected")) : g_strdup (kobold_item_text (kobo, "model"));
  kobold_row_texts (row, kobold_item_text (kobo, "name"), details);
  adw_action_row_add_suffix (ADW_ACTION_ROW (row), gtk_image_new_from_icon_name ("go-next-symbolic"));
  gtk_list_box_row_set_activatable (GTK_LIST_BOX_ROW (row), TRUE);
  g_object_set_data_full (G_OBJECT (row), "kobold-serial", g_strdup (kobold_item_text (kobo, "serial")), g_free);
  g_signal_connect_object (row, "activated", G_CALLBACK (open_kobo), self, 0);
  return row;
}

static void
update_kobos (gpointer data)
{
  KoboldSettings *self = data;
  replace_rows (self, self->kobos, self->kobo_rows, KOBOLD_TOPIC_KOBOS, make_kobo_row);
  adw_preferences_group_set_description (ADW_PREFERENCES_GROUP (self->kobos), self->kobo_rows->len == 0 ? _ ("No Kobo known yet. Plug one in: it appears here.") : NULL);
  update_kobo_page (self);
}

static void
update_state (gpointer data)
{
  update_kobo_page (data);
}

static void
update_switches (gpointer data)
{
  KoboldSettings *self = data;
  const KoboldItem *settings = kobold_app_get_state (self->app, KOBOLD_TOPIC_SETTINGS);
  self->updating = TRUE;
  kobold_set_switch (self->eject, kobold_item_flag (settings, "ejectAfterSync"));
  kobold_set_switch (self->series, kobold_item_flag (settings, "seriesOnConnect"));
  kobold_set_switch (self->steps, kobold_item_flag (settings, "showSeriesSteps"));
  for (guint i = 0; i < G_N_ELEMENTS (icon_names); i++)
    if (g_str_equal (kobold_item_text (settings, "appIcon"), icon_names[i]))
      gtk_check_button_set_active (GTK_CHECK_BUTTON (self->icons[i]), TRUE);
  g_autofree char *create = kobold_format (_ ("Creates the folder \"%1\" in %2, with its own icon, and adds it as a shelf. Put books there, then rescan."), C_ ("@info folder and shelf name", "Kobold Library"),
                                           kobold_item_text (settings, "libraryParent"), NULL);
  kobold_row_texts (self->create, NULL, create);
  self->updating = FALSE;
}

static void
switch_toggled (KoboldSettings *self)
{
  if (self->updating)
    return;
  const KoboldItem *settings = kobold_app_get_state (self->app, KOBOLD_TOPIC_SETTINGS);
  gboolean eject = adw_switch_row_get_active (ADW_SWITCH_ROW (self->eject));
  gboolean series = adw_switch_row_get_active (ADW_SWITCH_ROW (self->series));
  gboolean steps = adw_switch_row_get_active (ADW_SWITCH_ROW (self->steps));
  if (eject != kobold_item_flag (settings, "ejectAfterSync"))
    kobold_app_set_eject_after_sync (self->app, eject);
  if (series != kobold_item_flag (settings, "seriesOnConnect"))
    kobold_app_set_series_on_connect (self->app, series);
  if (steps != kobold_item_flag (settings, "showSeriesSteps"))
    kobold_app_set_show_series_steps (self->app, steps);
}

static GtkWidget *
make_kobos (KoboldSettings *self)
{
  GtkWidget *page = page_new ("kobos", C_ ("@title", "Kobos"), "tablet-symbolic");
  self->kobos = kobold_group (C_ ("@title:group", "Known Kobos"), NULL);
  add_group (page, self->kobos);
  GtkWidget *syncs = kobold_group (C_ ("@title:group", "Every Sync"), NULL);
  self->eject = switch_row (C_ ("@option:check", "Eject after sync"), _ ("A sync that changed a Kobo ejects it, so that it indexes its books."));
  self->series = switch_row (C_ ("@option:check", "Set series when a Kobo is connected"),
                             _ ("The Kobo groups books by series only once it has imported them: Kobold sets their series as soon as the Kobo is connected again, after a backup of its database."));
  self->steps = switch_row (C_ ("@option:check", "Show the steps to group new books by series"), _ ("After a sync that copied books of a series, explains how to reconnect the Kobo so that they are grouped."));
  GtkWidget *rows[] = { self->eject, self->series, self->steps };
  for (guint i = 0; i < G_N_ELEMENTS (rows); i++)
    {
      g_signal_connect_object (rows[i], "notify::active", G_CALLBACK (switch_toggled), self, G_CONNECT_SWAPPED);
      add_row (syncs, rows[i]);
    }
  add_group (page, syncs);
  return page;
}

/* --- Shelves --- */

static gint64
shelf_of (gpointer widget)
{
  return *(gint64 *) g_object_get_data (G_OBJECT (widget), "kobold-shelf");
}

static void
shelf_scan_clicked (GtkButton *button, KoboldSettings *self)
{
  kobold_app_scan_shelf (self->app, shelf_of (button));
}

static void
remove_shelf (gpointer owner, const char *id)
{
  kobold_app_remove_shelf (KOBOLD_SETTINGS (owner)->app, g_ascii_strtoll (id, NULL, 10));
}

static void
shelf_remove_clicked (GtkButton *button, KoboldSettings *self)
{
  g_autofree char *id = g_strdup_printf ("%" G_GINT64_FORMAT, shelf_of (button));
  kobold_confirm (GTK_WIDGET (self), C_ ("@title:dialog", "Remove Shelf"), _ ("Kobold forgets this shelf; its files are not touched."), C_ ("@action:button", "Remove Shelf"), TRUE, remove_shelf, id);
}

static void
rename_answered (AdwAlertDialog *dialog, const char *response, KoboldSettings *self)
{
  GtkWidget *group = adw_alert_dialog_get_extra_child (dialog);
  if (g_str_equal (response, "accept"))
    kobold_app_rename_shelf (self->app, shelf_of (dialog), typed (g_object_get_data (G_OBJECT (group), "kobold-name")), self, kobold_toast_error);
}

static void
set_shelf (GtkWidget *widget, gint64 id)
{
  gint64 *copy = g_new (gint64, 1);
  *copy = id;
  g_object_set_data_full (G_OBJECT (widget), "kobold-shelf", copy, g_free);
}

static void
shelf_rename_clicked (GtkButton *button, KoboldSettings *self)
{
  AdwDialog *dialog = adw_alert_dialog_new (C_ ("@title:dialog", "Rename Shelf"), NULL);
  adw_alert_dialog_add_responses (ADW_ALERT_DIALOG (dialog), "cancel", C_ ("@action:button", "Cancel"), "accept", C_ ("@action:button", "Rename"), NULL);
  adw_alert_dialog_set_response_appearance (ADW_ALERT_DIALOG (dialog), "accept", ADW_RESPONSE_SUGGESTED);
  adw_alert_dialog_set_default_response (ADW_ALERT_DIALOG (dialog), "accept");
  adw_alert_dialog_set_close_response (ADW_ALERT_DIALOG (dialog), "cancel");
  GtkWidget *name = adw_entry_row_new ();
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (name), _ ("Name"));
  gtk_editable_set_text (GTK_EDITABLE (name), g_object_get_data (G_OBJECT (button), "kobold-name"));
  adw_entry_row_set_activates_default (ADW_ENTRY_ROW (name), TRUE);
  GtkWidget *group = kobold_group (NULL, NULL);
  add_row (group, name);
  g_object_set_data (G_OBJECT (group), "kobold-name", name);
  adw_alert_dialog_set_extra_child (ADW_ALERT_DIALOG (dialog), group);
  set_shelf (GTK_WIDGET (dialog), shelf_of (button));
  g_signal_connect_object (dialog, "response", G_CALLBACK (rename_answered), self, 0);
  adw_dialog_present (dialog, GTK_WIDGET (self));
}

static GtkWidget *
make_shelf_row (KoboldSettings *self, const KoboldItem *shelf)
{
  GtkWidget *row = adw_action_row_new ();
  gint64 count = kobold_item_number (shelf, "books");
  g_autofree char *number = g_strdup_printf ("%" G_GINT64_FORMAT, count);
  g_autofree char *books = kobold_format (ngettext ("1 book", "%1 books", (gulong) count), number, NULL);
  const char *scan = kobold_item_text (shelf, "lastScan");
  g_autofree char *state = !kobold_item_flag (shelf, "available") ? g_strdup (_ ("Unavailable: is the share mounted?")) : *scan == '\0' ? g_strdup (books) : kobold_format (_ ("%1, scanned %2"), books, scan, NULL);
  g_autofree char *details = g_strdup_printf ("%s\n%s", kobold_item_text (shelf, "path"), state);
  kobold_row_texts (row, kobold_item_text (shelf, "name"), details);
  gboolean idle = !kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_SHELF_SCAN), "scanning");
  const struct
  {
    const char *icon;
    const char *name;
    GCallback clicked;
  } buttons[] = { { "view-refresh-symbolic", C_ ("@action:button", "Rescan"), G_CALLBACK (shelf_scan_clicked) },
                  { "document-edit-symbolic", C_ ("@action:button", "Rename"), G_CALLBACK (shelf_rename_clicked) },
                  { "user-trash-symbolic", C_ ("@action:button", "Remove Shelf"), G_CALLBACK (shelf_remove_clicked) } };
  for (guint i = 0; i < G_N_ELEMENTS (buttons); i++)
    {
      GtkWidget *button = kobold_icon_button (buttons[i].icon, buttons[i].name);
      set_shelf (button, kobold_item_number (shelf, "id"));
      g_object_set_data_full (G_OBJECT (button), "kobold-name", g_strdup (kobold_item_text (shelf, "name")), g_free);
      g_signal_connect_object (button, "clicked", buttons[i].clicked, self, 0);
      gtk_widget_set_sensitive (button, idle);
      adw_action_row_add_suffix (ADW_ACTION_ROW (row), button);
    }
  return row;
}

static void
update_shelves (gpointer data)
{
  KoboldSettings *self = data;
  replace_rows (self, self->shelves, self->shelf_rows, KOBOLD_TOPIC_SHELVES, make_shelf_row);
  gboolean some = self->shelf_rows->len > 0;
  gtk_widget_set_visible (self->shelves, some);
  gtk_widget_set_visible (self->edits, some);
  gtk_widget_set_visible (self->create, !some);
}

static void
update_scan (gpointer data)
{
  KoboldSettings *self = data;
  const KoboldItem *scan = kobold_app_get_state (self->app, KOBOLD_TOPIC_SHELF_SCAN);
  gboolean scanning = kobold_item_flag (scan, "scanning");
  const char *status = kobold_item_text (scan, "status");
  gtk_widget_set_visible (self->shelf_status, *status != '\0');
  kobold_row_texts (self->shelf_status, status, NULL);
  gtk_widget_set_sensitive (self->create, !scanning);
  gtk_widget_set_sensitive (self->add, !scanning);
  update_shelves (self);
}

static void
create_clicked (KoboldSettings *self)
{
  kobold_app_create_library (self->app, self, kobold_toast_error);
}

static void
shelf_added (gpointer owner, const char *error)
{
  kobold_toast_error (owner, error);
  if (error == NULL)
    gtk_editable_set_text (GTK_EDITABLE (KOBOLD_SETTINGS (owner)->shelf_name), "");
}

static void
shelf_folder_chosen (GObject *source, GAsyncResult *result, gpointer data)
{
  g_autoptr (KoboldSettings) self = data;
  g_autoptr (GFile) folder = gtk_file_dialog_select_folder_finish (GTK_FILE_DIALOG (source), result, NULL);
  g_autofree char *path = folder != NULL ? g_file_get_path (folder) : NULL;
  if (path != NULL && self->app != NULL)
    kobold_app_add_shelf (self->app, typed (self->shelf_name), path, self, shelf_added);
}

static GtkWindow *
window_of (KoboldSettings *self)
{
  return GTK_WINDOW (gtk_widget_get_root (GTK_WIDGET (self)));
}

static void
add_clicked (KoboldSettings *self)
{
  g_autoptr (GtkFileDialog) dialog = gtk_file_dialog_new ();
  gtk_file_dialog_set_title (dialog, C_ ("@title:window", "Choose the Shelf's Folder"));
  gtk_file_dialog_select_folder (dialog, window_of (self), NULL, shelf_folder_chosen, g_object_ref (self));
}

static GtkFileDialog *
edits_dialog (const char *title)
{
  GtkFileDialog *dialog = gtk_file_dialog_new ();
  gtk_file_dialog_set_title (dialog, title);
  g_autoptr (GtkFileFilter) filter = gtk_file_filter_new ();
  gtk_file_filter_set_name (filter, _ ("Kobold shelf edits (JSON)"));
  gtk_file_filter_add_suffix (filter, "json");
  gtk_file_dialog_set_default_filter (dialog, filter);
  return dialog;
}

static void
edits_exported (gpointer owner, const char *error)
{
  kobold_toast (GTK_WIDGET (owner), error != NULL ? error : _ ("Edits exported."));
}

static void
edits_imported (gpointer owner, const char *error)
{
  KoboldSettings *self = owner;
  kobold_toast (GTK_WIDGET (self), error != NULL ? error : kobold_item_text (kobold_app_get_state (self->app, KOBOLD_TOPIC_EDITOR), "message"));
}

static void
export_chosen (GObject *source, GAsyncResult *result, gpointer data)
{
  g_autoptr (KoboldSettings) self = data;
  g_autoptr (GFile) file = gtk_file_dialog_save_finish (GTK_FILE_DIALOG (source), result, NULL);
  g_autofree char *path = file != NULL ? g_file_get_path (file) : NULL;
  if (path != NULL && self->app != NULL)
    kobold_app_export_edits (self->app, path, self, edits_exported);
}

static void
import_chosen (GObject *source, GAsyncResult *result, gpointer data)
{
  g_autoptr (KoboldSettings) self = data;
  g_autoptr (GFile) file = gtk_file_dialog_open_finish (GTK_FILE_DIALOG (source), result, NULL);
  g_autofree char *path = file != NULL ? g_file_get_path (file) : NULL;
  if (path != NULL && self->app != NULL)
    kobold_app_import_edits (self->app, path, self, edits_imported);
}

static void
export_clicked (KoboldSettings *self)
{
  g_autoptr (GtkFileDialog) dialog = edits_dialog (C_ ("@title:window", "Export the Shelf Edits"));
  gtk_file_dialog_set_initial_name (dialog, "kobold-edits.json");
  gtk_file_dialog_save (dialog, window_of (self), NULL, export_chosen, g_object_ref (self));
}

static void
import_clicked (KoboldSettings *self)
{
  g_autoptr (GtkFileDialog) dialog = edits_dialog (C_ ("@title:window", "Import Shelf Edits"));
  gtk_file_dialog_open (dialog, window_of (self), NULL, import_chosen, g_object_ref (self));
}

static void
update_editor (gpointer data)
{
  KoboldSettings *self = data;
  gtk_widget_set_visible (self->remove_comicvine, kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_EDITOR), "hasComicVineKey"));
}

static void
comicvine_applied (KoboldSettings *self)
{
  if (*typed (self->comicvine) == '\0')
    return;
  kobold_app_save_comicvine_key (self->app, typed (self->comicvine));
  gtk_editable_set_text (GTK_EDITABLE (self->comicvine), "");
}

static void
comicvine_removed (KoboldSettings *self)
{
  kobold_app_save_comicvine_key (self->app, "");
}

static GtkWidget *
swapped_row (KoboldSettings *self, const char *title, const char *subtitle, const char *button, GCallback clicked)
{
  GtkWidget *made = NULL;
  GtkWidget *row = kobold_action_row (title, subtitle, button, NULL, NULL, &made);
  g_signal_connect_object (made, "clicked", clicked, self, G_CONNECT_SWAPPED);
  return row;
}

static GtkWidget *
make_shelves (KoboldSettings *self)
{
  GtkWidget *page = page_new ("shelves", C_ ("@title", "Shelves"), "folder-documents-symbolic");
  GtkWidget *add = kobold_group (NULL, _ ("A shelf is a folder of books outside Komga, on this computer or on a network share mounted by the system. Kobold reads it and never changes it."));
  self->create = swapped_row (self, _ ("Kobold Library"), "", C_ ("@action:button", "Create"), G_CALLBACK (create_clicked));
  self->shelf_name = adw_entry_row_new ();
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (self->shelf_name), _ ("Name (optional)"));
  self->add = swapped_row (self, _ ("Folder"), _ ("Choose the folder, then Kobold scans it. Without a name, the shelf takes the folder's name."), C_ ("@action:button", "Add Shelf…"), G_CALLBACK (add_clicked));
  self->shelf_status = adw_action_row_new ();
  adw_action_row_set_title_lines (ADW_ACTION_ROW (self->shelf_status), 0);
  GtkWidget *rows[] = { self->create, self->shelf_name, self->add, self->shelf_status };
  for (guint i = 0; i < G_N_ELEMENTS (rows); i++)
    add_row (add, rows[i]);
  add_group (page, add);
  self->shelves = kobold_group (C_ ("@title:group", "Shelves"), NULL);
  add_group (page, self->shelves);

  self->edits = kobold_group (C_ ("@title:group", "Edits and Online Lookup"),
                              _ ("Comics are looked up on ComicVine with your free key (comicvine.gamespot.com/api), kept in the keyring; without it, on the book sources."));
  add_row (self->edits, swapped_row (self, _ ("Export"), _ ("Your edits and the values accepted online, with their covers, in one file for another computer."), C_ ("@action:button", "Export Edits…"), G_CALLBACK (export_clicked)));
  add_row (self->edits, swapped_row (self, _ ("Import"), _ ("Shelves of the same name get the edits; books are found even when they moved."), C_ ("@action:button", "Import Edits…"), G_CALLBACK (import_clicked)));
  self->comicvine = adw_password_entry_row_new ();
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (self->comicvine), _ ("ComicVine API key"));
  adw_entry_row_set_show_apply_button (ADW_ENTRY_ROW (self->comicvine), TRUE);
  g_signal_connect_object (self->comicvine, "apply", G_CALLBACK (comicvine_applied), self, G_CONNECT_SWAPPED);
  add_row (self->edits, self->comicvine);
  self->remove_comicvine = swapped_row (self, _ ("A ComicVine key is in the keyring"), NULL, C_ ("@action:button", "Remove the Key"), G_CALLBACK (comicvine_removed));
  add_row (self->edits, self->remove_comicvine);
  add_group (page, self->edits);
  return page;
}

/* --- Parental control --- */

static void
update_parental (gpointer data)
{
  KoboldSettings *self = data;
  const KoboldItem *parental = kobold_app_get_state (self->app, KOBOLD_TOPIC_PARENTAL);
  gboolean enabled = kobold_item_flag (parental, "enabled");
  gboolean locked = kobold_item_flag (parental, "locked");
  kobold_row_texts (self->parental_state, !enabled ? _ ("Parental control is off") : locked ? _ ("Adult content is hidden") : _ ("Adult content is shown until Kobold is locked again"), NULL);
  gtk_widget_set_visible (self->turn_on, !enabled);
  gtk_widget_set_visible (self->unlock, enabled && locked);
  gtk_widget_set_visible (self->lock, enabled && !locked);
  gtk_widget_set_visible (self->turn_off, enabled);
  gtk_widget_set_visible (self->rules, enabled);
  gtk_widget_set_sensitive (self->rules, !locked);
  self->updating = TRUE;
  adw_spin_row_set_value (ADW_SPIN_ROW (self->age), (double) kobold_item_number (parental, "ageLimit"));
  adw_spin_row_set_value (ADW_SPIN_ROW (self->auto_lock), (double) kobold_item_number (parental, "autoLockMinutes"));
  show_text (self->keywords, &self->shown_keywords, kobold_item_text (parental, "keywords"));
  self->updating = FALSE;
}

static GtkWidget *
make_genre_row (KoboldSettings *self, const KoboldItem *genre)
{
  gboolean adult = kobold_item_flag (genre, "adult");
  GtkWidget *row = adw_action_row_new ();
  kobold_row_texts (row, kobold_item_text (genre, "name"), adult ? _ ("Adult: hidden while locked") : "");
  if (adult)
    adw_action_row_add_suffix (ADW_ACTION_ROW (row), gtk_image_new_from_icon_name ("changes-prevent-symbolic"));
  return row;
}

static void
update_genres (gpointer data)
{
  KoboldSettings *self = data;
  replace_rows (self, self->genres, self->genre_rows, KOBOLD_TOPIC_GENRES, make_genre_row);
  gtk_widget_set_visible (self->genres, self->genre_rows->len > 0 && kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_PARENTAL), "enabled"));
}

static void
parental_changed (gpointer data)
{
  update_parental (data);
  update_genres (data);
}

/* A refused rule goes back to what it was. */
static void
rules_set (gpointer owner, const char *error)
{
  kobold_toast_error (owner, error);
  update_parental (owner);
}

static void
apply_rules (KoboldSettings *self)
{
  if (!self->updating)
    kobold_app_set_parental_rules (self->app, (int) adw_spin_row_get_value (ADW_SPIN_ROW (self->age)), typed (self->keywords), self, rules_set);
}

static void
auto_lock_changed (KoboldSettings *self)
{
  if (!self->updating)
    kobold_app_set_auto_lock (self->app, (int) adw_spin_row_get_value (ADW_SPIN_ROW (self->auto_lock)));
}

/* 0 has a name in both rows. */
static gboolean
show_zero (AdwSpinRow *row, const char *name)
{
  if (adw_spin_row_get_value (row) > 0)
    return FALSE;
  if (!g_str_equal (gtk_editable_get_text (GTK_EDITABLE (row)), name))
    gtk_editable_set_text (GTK_EDITABLE (row), name);
  return TRUE;
}

static int
read_zero (AdwSpinRow *row, double *value, const char *name)
{
  if (!g_str_equal (gtk_editable_get_text (GTK_EDITABLE (row)), name))
    return FALSE;
  *value = 0;
  return TRUE;
}

static GtkWidget *
spin_row (const char *title, double last, const char *zero)
{
  GtkWidget *row = adw_spin_row_new_with_range (0, last, 1);
  kobold_row_texts (row, title, NULL);
  g_signal_connect (row, "output", G_CALLBACK (show_zero), (gpointer) zero);
  g_signal_connect (row, "input", G_CALLBACK (read_zero), (gpointer) zero);
  return row;
}

static void
turn_on_clicked (KoboldSettings *self)
{
  kobold_ask_pin (GTK_WIDGET (self), self->app, KOBOLD_PIN_ENABLE);
}

static void
unlock_clicked (KoboldSettings *self)
{
  kobold_ask_pin (GTK_WIDGET (self), self->app, KOBOLD_PIN_UNLOCK);
}

static void
turn_off_clicked (KoboldSettings *self)
{
  kobold_ask_pin (GTK_WIDGET (self), self->app, KOBOLD_PIN_DISABLE);
}

static void
lock_clicked (KoboldSettings *self)
{
  kobold_app_lock_parental (self->app);
}

static GtkWidget *
make_parental (KoboldSettings *self)
{
  GtkWidget *page = page_new ("parental", C_ ("@title", "Parental Control"), "changes-prevent-symbolic");
  GtkWidget *state = kobold_group (NULL, _ ("Adult series are hidden in Kobold until the PIN is entered. Nothing changes on the Kobos: hidden books stay in the selections and keep syncing. This is not a security barrier; to really restrict "
                                            "content, give the person a Komga account with an age restriction."));
  self->parental_state = adw_action_row_new ();
  adw_action_row_set_title_lines (ADW_ACTION_ROW (self->parental_state), 0);
  const struct
  {
    GtkWidget **button;
    const char *label;
    GCallback clicked;
  } buttons[] = { { &self->turn_on, C_ ("@action:button", "Turn On…"), G_CALLBACK (turn_on_clicked) },
                  { &self->unlock, C_ ("@action:button", "Unlock…"), G_CALLBACK (unlock_clicked) },
                  { &self->lock, C_ ("@action:button", "Lock Now"), G_CALLBACK (lock_clicked) },
                  { &self->turn_off, C_ ("@action:button", "Turn Off…"), G_CALLBACK (turn_off_clicked) } };
  for (guint i = 0; i < G_N_ELEMENTS (buttons); i++)
    {
      GtkWidget *button = gtk_button_new_with_label (buttons[i].label);
      gtk_widget_set_valign (button, GTK_ALIGN_CENTER);
      g_signal_connect_object (button, "clicked", buttons[i].clicked, self, G_CONNECT_SWAPPED);
      adw_action_row_add_suffix (ADW_ACTION_ROW (self->parental_state), button);
      *buttons[i].button = button;
    }
  add_row (state, self->parental_state);
  add_group (page, state);

  self->rules = kobold_group (C_ ("@title:group", "Adult Content"), NULL);
  self->age = spin_row (_ ("Age rating from"), 21, C_ ("@item:inrange age rule off", "Off"));
  g_signal_connect_object (self->age, "notify::value", G_CALLBACK (apply_rules), self, G_CONNECT_SWAPPED);
  self->keywords = adw_entry_row_new ();
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (self->keywords), _ ("Genres containing (separated by commas)"));
  g_signal_connect_object (self->keywords, "apply", G_CALLBACK (apply_rules), self, G_CONNECT_SWAPPED);
  self->auto_lock = spin_row (_ ("Lock again after (minutes)"), 240, C_ ("@item:inrange lock only on quit", "Only when quitting"));
  g_signal_connect_object (self->auto_lock, "notify::value", G_CALLBACK (auto_lock_changed), self, G_CONNECT_SWAPPED);
  add_row (self->rules, self->age);
  add_row (self->rules, self->keywords);
  add_row (self->rules, self->auto_lock);
  add_group (page, self->rules);
  self->genres = kobold_group (C_ ("@title:group", "Komga Genres"), NULL);
  add_group (page, self->genres);
  return page;
}

/* --- The application --- */

static void
icon_chosen (GtkCheckButton *button, KoboldSettings *self)
{
  if (!self->updating && gtk_check_button_get_active (button))
    kobold_app_set_icon (self->app, g_object_get_data (G_OBJECT (button), "kobold-icon"));
}

static void
update_covers (gpointer data)
{
  KoboldSettings *self = data;
  kobold_row_texts (self->cache, NULL, kobold_item_text (kobold_app_get_state (self->app, KOBOLD_TOPIC_COVERS), "cacheSize"));
}

static void
clear_clicked (KoboldSettings *self)
{
  kobold_app_clear_cover_cache (self->app);
}

static GtkWidget *
make_application (KoboldSettings *self)
{
  GtkWidget *page = page_new ("application", C_ ("@title", "Application"), "preferences-system-symbolic");
  GtkWidget *icons = kobold_group (C_ ("@title:group", "Application Icon"), _ ("The launcher and the dash may need a moment, or a new session, to show it."));
  const char *const names[] = { C_ ("@item:inlistbox application icon", "Peeking Kobold"), C_ ("@item:inlistbox application icon", "Sync"), C_ ("@item:inlistbox application icon", "Kobold") };
  g_autofree char *folder = kobold_icons_folder ();
  for (guint i = 0; i < G_N_ELEMENTS (icon_names); i++)
    {
      GtkWidget *row = adw_action_row_new ();
      kobold_row_texts (row, names[i], NULL);
      self->icons[i] = gtk_check_button_new ();
      if (i > 0)
        gtk_check_button_set_group (GTK_CHECK_BUTTON (self->icons[i]), GTK_CHECK_BUTTON (self->icons[0]));
      g_object_set_data (G_OBJECT (self->icons[i]), "kobold-icon", (gpointer) icon_names[i]);
      g_signal_connect_object (self->icons[i], "toggled", G_CALLBACK (icon_chosen), self, 0);
      g_autofree char *file = g_strdup_printf ("%s/kobold-%s.svg", folder, icon_names[i]);
      GtkWidget *picture = gtk_image_new_from_file (file);
      gtk_image_set_pixel_size (GTK_IMAGE (picture), 48);
      gtk_widget_set_margin_top (picture, 6);
      gtk_widget_set_margin_bottom (picture, 6);
      adw_action_row_add_prefix (ADW_ACTION_ROW (row), picture);
      adw_action_row_add_prefix (ADW_ACTION_ROW (row), self->icons[i]);
      adw_action_row_set_activatable_widget (ADW_ACTION_ROW (row), self->icons[i]);
      add_row (icons, row);
    }
  add_group (page, icons);
  GtkWidget *covers = kobold_group (C_ ("@title:group", "Covers"), _ ("Covers are downloaded again from Komga when needed."));
  self->cache = swapped_row (self, _ ("Size on disk"), "", C_ ("@action:button", "Clear Cover Cache"), G_CALLBACK (clear_clicked));
  add_row (covers, self->cache);
  add_group (page, covers);
  return page;
}

/* --- The dialog --- */

static void
happened (KoboldSettings *self, guint event, gboolean ok, const char *message)
{
  if (event != KOBOLD_EVENT_API_KEY)
    return;
  kobold_toast (GTK_WIDGET (self), message);
  if (ok)
    gtk_editable_set_text (GTK_EDITABLE (self->key), "");
}

static void
kobold_settings_dispose (GObject *object)
{
  KoboldSettings *self = KOBOLD_SETTINGS (object);
  g_clear_pointer (&self->kobo, kobo_page_free);
  g_clear_pointer (&self->kobo_rows, g_ptr_array_unref);
  g_clear_pointer (&self->shelf_rows, g_ptr_array_unref);
  g_clear_pointer (&self->genre_rows, g_ptr_array_unref);
  g_clear_pointer (&self->shown_url, g_free);
  g_clear_pointer (&self->shown_keywords, g_free);
  g_clear_object (&self->app);
  G_OBJECT_CLASS (kobold_settings_parent_class)->dispose (object);
}

static void
kobold_settings_class_init (KoboldSettingsClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = kobold_settings_dispose;
}

static void
kobold_settings_init (KoboldSettings *self)
{
  self->kobo_rows = g_ptr_array_new ();
  self->shelf_rows = g_ptr_array_new ();
  self->genre_rows = g_ptr_array_new ();
}

AdwDialog *
kobold_settings_new (KoboldApp *app, const char *page)
{
  KoboldSettings *self = g_object_new (KOBOLD_TYPE_SETTINGS, "title", _ ("Preferences"), "content-height", 680, NULL);
  self->app = g_object_ref (app);
  GtkWidget *pages[] = { make_komga (self), make_kobos (self), make_shelves (self), make_parental (self), make_application (self) };
  for (guint i = 0; i < G_N_ELEMENTS (pages); i++)
    adw_preferences_dialog_add (ADW_PREFERENCES_DIALOG (self), ADW_PREFERENCES_PAGE (pages[i]));

  const struct
  {
    KoboldTopic topic;
    void (*update) (gpointer);
  } topics[] = { { KOBOLD_TOPIC_KOMGA, update_komga },     { KOBOLD_TOPIC_KOMGA, update_state },       { KOBOLD_TOPIC_KOBOS, update_kobos },    { KOBOLD_TOPIC_KOBO, update_state },
                 { KOBOLD_TOPIC_SETTINGS, update_switches }, { KOBOLD_TOPIC_SHELVES, update_shelves }, { KOBOLD_TOPIC_SHELF_SCAN, update_scan }, { KOBOLD_TOPIC_EDITOR, update_editor },
                 { KOBOLD_TOPIC_PARENTAL, parental_changed }, { KOBOLD_TOPIC_GENRES, update_genres },  { KOBOLD_TOPIC_COVERS, update_covers } };
  for (guint i = 0; i < G_N_ELEMENTS (topics); i++)
    {
      kobold_watch (app, topics[i].topic, topics[i].update, self);
      topics[i].update (self);
    }
  kobold_watch_events (app, G_CALLBACK (happened), self);
  /* What is only read when it is about to be shown. */
  kobold_app_measure_covers (app);
  kobold_app_load_genres (app);
  kobold_app_load_comicvine_key (app);
  if (page != NULL)
    adw_preferences_dialog_set_visible_page_name (ADW_PREFERENCES_DIALOG (self), page);
  return ADW_DIALOG (self);
}
