/* SPDX-License-Identifier: MIT */

#include "kobold-kobo-books.h"
#include "kobold-list.h"

#define KOBOLD_TYPE_KOBO_BOOKS (kobold_kobo_books_get_type ())
G_DECLARE_FINAL_TYPE (KoboldKoboBooks, kobold_kobo_books, KOBOLD, KOBO_BOOKS, AdwDialog)

struct _KoboldKoboBooks
{
  AdwDialog parent_instance;
  KoboldApp *app;
  GSimpleActionGroup *actions;
  GListStore *rows;
  GtkWidget *title;
  GtkWidget *spinner;
  GtkWidget *refresh;
  GtkWidget *error;
  GtkWidget *search;
  GtkWidget *origin;
  GtkWidget *visibility;
  GtkWidget *list_stack;
  GtkWidget *empty;
  GtkWidget *counts;
  GtkWidget *check_all;
  GtkWidget *uncheck;
  GtkWidget *change;
  GtkWidget *history;
  GPtrArray *history_rows;
  GtkWidget *history_stack;
  GtkWidget *backups;
  GPtrArray *backup_rows;
  GtkWidget *backups_stack;
  char *shown_message;
};

G_DEFINE_FINAL_TYPE (KoboldKoboBooks, kobold_kobo_books, ADW_TYPE_DIALOG)

/* What can be done with the checked books. */
static const struct
{
  const char *action;
  const char *label;
  const char *title;
} changes[] = {
  { "hide", NC_ ("@action:button", "Hide"), NC_ ("@title:dialog", "Hide") },
  { "show", NC_ ("@action:button", "Show"), NC_ ("@title:dialog", "Show") },
  { "markRead", NC_ ("@action:button", "Mark as Read"), NC_ ("@title:dialog", "Mark as Read") },
  { "markUnread", NC_ ("@action:button", "Mark as Unread"), NC_ ("@title:dialog", "Mark as Unread") },
  { "delete", NC_ ("@action:button", "Delete…"), NC_ ("@title:dialog", "Delete") },
};

static const KoboldItem *
state_of (KoboldKoboBooks *self)
{
  return kobold_app_get_state (self->app, KOBOLD_TOPIC_KOBO_BOOKS);
}

/* Nothing changes on the Kobo while something else uses it. */
static gboolean
can_change (KoboldKoboBooks *self)
{
  return !kobold_item_flag (state_of (self), "busy") && !kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_OPERATION), "busy");
}

/* --- The books --- */

static void
show_book (gpointer owner, KoboldRow *row, KoboldRowView *view)
{
  gboolean hidden = kobold_row_get_flag (row, "hidden");
  kobold_row_view_set_texts (view, kobold_row_get_text (row, "title"), kobold_row_get_text (row, "details"));
  kobold_row_view_set_check (view, kobold_row_get_flag (row, "marked"), TRUE);
  kobold_row_view_set_cover (view, kobold_row_get_text (row, "thumbnail"));
  kobold_row_view_set_note (view, kobold_row_get_text (row, "originLabel"));
  kobold_row_view_set_icon (view, hidden ? "view-conceal-symbolic" : NULL, C_ ("@info:tooltip", "Hidden on the Kobo"));
  kobold_row_view_set_dimmed (view, hidden);
}

static void
book_toggled (gpointer owner, KoboldRow *row, gboolean checked)
{
  kobold_app_check_kobo_book (KOBOLD_KOBO_BOOKS (owner)->app, kobold_row_get_text (row, "contentId"), checked);
}

static void
book_activated (gpointer owner, KoboldRow *row)
{
  book_toggled (owner, row, !kobold_row_get_flag (row, "marked"));
}

static const KoboldListHooks hooks = { .show = show_book, .activated = book_activated, .toggled = book_toggled };

static void
update_list_stack (KoboldKoboBooks *self)
{
  const KoboldItem *state = state_of (self);
  gboolean some = g_list_model_get_n_items (G_LIST_MODEL (self->rows)) > 0;
  adw_status_page_set_title (ADW_STATUS_PAGE (self->empty), kobold_item_flag (state, "busy") ? _ ("Loading books…") : kobold_item_number (state, "total") == 0 ? _ ("No books") : _ ("No book matches the filters"));
  gtk_stack_set_visible_child_name (GTK_STACK (self->list_stack), some ? "list" : "empty");
  gtk_widget_set_sensitive (self->check_all, some);
}

static void
update_books (gpointer data)
{
  KoboldKoboBooks *self = data;
  g_autoptr (KoboldList) list = kobold_app_get (self->app, KOBOLD_TOPIC_KOBO_BOOK_LIST);
  kobold_rows_update (self->rows, list, "contentId", 0);
  update_list_stack (self);
}

static void
filter (KoboldKoboBooks *self)
{
  static const char *const origins[] = { "", "store", "komga", "kobold", "other" };
  static const char *const visibilities[] = { "", "shown", "hidden" };
  guint origin = gtk_drop_down_get_selected (GTK_DROP_DOWN (self->origin));
  guint visibility = gtk_drop_down_get_selected (GTK_DROP_DOWN (self->visibility));
  kobold_app_filter_kobo_books (self->app, gtk_editable_get_text (GTK_EDITABLE (self->search)), origin < G_N_ELEMENTS (origins) ? origins[origin] : "", visibility < G_N_ELEMENTS (visibilities) ? visibilities[visibility] : "");
}

static void
check_all_clicked (KoboldKoboBooks *self)
{
  kobold_app_check_kobo_books (self->app, TRUE);
}

static void
uncheck_clicked (KoboldKoboBooks *self)
{
  kobold_app_check_kobo_books (self->app, FALSE);
}

static void
change_books (gpointer owner, const char *action)
{
  kobold_app_change_kobo_books (KOBOLD_KOBO_BOOKS (owner)->app, action);
}

static void
change_activated (GSimpleAction *action, GVariant *parameter, gpointer data)
{
  KoboldKoboBooks *self = data;
  const char *name = g_action_get_name (G_ACTION (action));
  gboolean delete = g_str_equal (name, "delete");
  g_autoptr (GString) body = g_string_new (kobold_item_text (state_of (self), name));
  g_string_append_printf (body, "\n%s", _ ("The Kobo's database is backed up first."));
  if (delete)
    g_string_append_printf (body, "\n\n%s", _ ("Kobo Store books are left out: the store would bring them back; hide them instead. Files are kept with the backup, so that Undo can bring them back. A book still selected in Kobold, or synced by Komga, comes back at the next sync."));
  const char *title = "";
  for (guint i = 0; i < G_N_ELEMENTS (changes); i++)
    if (g_str_equal (changes[i].action, name))
      title = g_dpgettext2 (NULL, "@title:dialog", changes[i].title);
  kobold_confirm (GTK_WIDGET (self), title, body->str, delete ? C_ ("@action:button", "Delete") : C_ ("@action:button", "Apply"), delete, change_books, name);
}

/* --- The history and the backups --- */

static void
undo_clicked (GtkButton *button, KoboldKoboBooks *self)
{
  kobold_app_undo_kobo_change (self->app, g_object_get_data (G_OBJECT (button), "kobold-key"));
}

static void
restore (gpointer owner, const char *path)
{
  kobold_app_restore_kobo_backup (KOBOLD_KOBO_BOOKS (owner)->app, path);
}

static void
restore_clicked (GtkButton *button, KoboldKoboBooks *self)
{
  g_autofree char *body = kobold_format (_ ("The Kobo's database will be replaced by the backup of %1. The current one is backed up first."), g_object_get_data (G_OBJECT (button), "kobold-date"), NULL);
  kobold_confirm (GTK_WIDGET (self), C_ ("@title:dialog", "Restore Backup"), body, C_ ("@action:button", "Restore"), TRUE, restore, g_object_get_data (G_OBJECT (button), "kobold-key"));
}

static GtkWidget *
row_button (const char *label, const char *key, GCallback clicked, KoboldKoboBooks *self, gboolean sensitive)
{
  GtkWidget *button = gtk_button_new_with_label (label);
  gtk_widget_set_valign (button, GTK_ALIGN_CENTER);
  gtk_widget_set_sensitive (button, sensitive);
  g_object_set_data_full (G_OBJECT (button), "kobold-key", g_strdup (key), g_free);
  g_signal_connect_object (button, "clicked", clicked, self, 0);
  return button;
}

static void
clear_rows (GtkWidget *group, GPtrArray *rows)
{
  for (guint i = 0; i < rows->len; i++)
    adw_preferences_group_remove (ADW_PREFERENCES_GROUP (group), g_ptr_array_index (rows, i));
  g_ptr_array_set_size (rows, 0);
}

static void
update_history (gpointer data)
{
  KoboldKoboBooks *self = data;
  clear_rows (self->history, self->history_rows);
  g_autoptr (KoboldList) list = kobold_app_get (self->app, KOBOLD_TOPIC_KOBO_HISTORY);
  gboolean possible = can_change (self);
  for (guint i = 0; i < kobold_list_size (list); i++)
    {
      const KoboldItem *change = kobold_list_get (list, i);
      gboolean undo = kobold_item_flag (change, "isUndo");
      gboolean undone = kobold_item_flag (change, "undone");
      const char *date = kobold_item_text (change, "date");
      g_autofree char *title = undo ? kobold_format (C_ ("@info date, undo", "%1 · undo"), date, NULL) : undone ? kobold_format (C_ ("@info date, undone", "%1 · undone"), date, NULL) : g_strdup (date);
      GtkWidget *row = adw_action_row_new ();
      kobold_row_texts (row, title, kobold_item_text (change, "lines"));
      if (!undo)
        adw_action_row_add_suffix (ADW_ACTION_ROW (row), row_button (C_ ("@action:button", "Undo"), kobold_item_text (change, "batch"), G_CALLBACK (undo_clicked), self, !undone && possible));
      adw_preferences_group_add (ADW_PREFERENCES_GROUP (self->history), row);
      g_ptr_array_add (self->history_rows, row);
    }
  gtk_stack_set_visible_child_name (GTK_STACK (self->history_stack), self->history_rows->len > 0 ? "list" : "empty");
}

static void
update_backups (gpointer data)
{
  KoboldKoboBooks *self = data;
  clear_rows (self->backups, self->backup_rows);
  g_autoptr (KoboldList) list = kobold_app_get (self->app, KOBOLD_TOPIC_KOBO_BACKUPS);
  gboolean possible = can_change (self);
  for (guint i = 0; i < kobold_list_size (list); i++)
    {
      const KoboldItem *backup = kobold_list_get (list, i);
      GtkWidget *row = adw_action_row_new ();
      kobold_row_texts (row, kobold_item_text (backup, "date"), NULL);
      GtkWidget *button = row_button (C_ ("@action:button", "Restore…"), kobold_item_text (backup, "path"), G_CALLBACK (restore_clicked), self, possible);
      g_object_set_data_full (G_OBJECT (button), "kobold-date", g_strdup (kobold_item_text (backup, "date")), g_free);
      adw_action_row_add_suffix (ADW_ACTION_ROW (row), button);
      adw_preferences_group_add (ADW_PREFERENCES_GROUP (self->backups), row);
      g_ptr_array_add (self->backup_rows, row);
    }
  gtk_stack_set_visible_child_name (GTK_STACK (self->backups_stack), self->backup_rows->len > 0 ? "list" : "empty");
}

/* --- What is common --- */

static char *
counted (const char *singular, const char *plural, gint64 count)
{
  g_autofree char *number = g_strdup_printf ("%" G_GINT64_FORMAT, count);
  return kobold_format (ngettext (singular, plural, (gulong) count), number, NULL);
}

static void
eject_clicked (KoboldKoboBooks *self)
{
  kobold_app_eject_kobo (self->app, kobold_item_text (state_of (self), "serial"));
  adw_dialog_close (ADW_DIALOG (self));
}

static void
update_state (gpointer data)
{
  KoboldKoboBooks *self = data;
  const KoboldItem *state = state_of (self);
  gboolean busy = kobold_item_flag (state, "busy");
  gboolean possible = can_change (self);
  gint64 checked = kobold_item_number (state, "checked");
  gint64 adult = kobold_item_number (state, "adult");
  g_autofree char *title = kobold_format (C_ ("@title:window", "Books on %1"), kobold_item_text (state, "name"), NULL);
  adw_dialog_set_title (ADW_DIALOG (self), title);
  gtk_widget_set_visible (self->spinner, busy);
  gtk_widget_set_sensitive (self->refresh, !busy);
  const char *error = kobold_item_text (state, "error");
  adw_banner_set_title (ADW_BANNER (self->error), error);
  adw_banner_set_revealed (ADW_BANNER (self->error), *error != '\0');

  g_autoptr (GStrvBuilder) parts = g_strv_builder_new ();
  g_strv_builder_take (parts, counted (NN_ ("1 book", "%1 books"), kobold_item_number (state, "total")));
  g_strv_builder_take (parts, counted (NN_ ("1 hidden", "%1 hidden"), kobold_item_number (state, "hidden")));
  g_strv_builder_take (parts, counted (NN_ ("1 checked", "%1 checked"), checked));
  if (adult > 0)
    g_strv_builder_take (parts, counted (NN_ ("1 left out by parental control", "%1 left out by parental control"), adult));
  g_auto (GStrv) texts = g_strv_builder_end (parts);
  g_autofree char *counts = g_strjoinv (" · ", texts);
  kobold_set_label (self->counts, counts);

  for (guint i = 0; i < G_N_ELEMENTS (changes); i++)
    g_simple_action_set_enabled (G_SIMPLE_ACTION (g_action_map_lookup_action (G_ACTION_MAP (self->actions), changes[i].action)), possible && checked > 0 && *kobold_item_text (state, changes[i].action) != '\0');
  gtk_widget_set_sensitive (self->change, possible && checked > 0);
  gtk_widget_set_sensitive (self->uncheck, checked > 0);
  update_list_stack (self);
  update_history (self);
  update_backups (self);

  const char *message = kobold_item_text (state, "message");
  if (g_set_str (&self->shown_message, message) && *message != '\0')
    {
      AdwToast *toast = adw_toast_new (message);
      adw_toast_set_use_markup (toast, FALSE);
      adw_toast_set_button_label (toast, C_ ("@action:button", "Eject Now"));
      g_signal_connect_object (toast, "button-clicked", G_CALLBACK (eject_clicked), self, G_CONNECT_SWAPPED);
      adw_toast_overlay_add_toast (ADW_TOAST_OVERLAY (adw_dialog_get_child (ADW_DIALOG (self))), toast);
    }
}

static void
refresh_clicked (KoboldKoboBooks *self)
{
  kobold_app_reload_kobo_books (self->app);
}

static void
kobold_kobo_books_dispose (GObject *object)
{
  KoboldKoboBooks *self = KOBOLD_KOBO_BOOKS (object);
  adw_dialog_set_child (ADW_DIALOG (self), NULL);
  g_clear_object (&self->rows);
  g_clear_object (&self->actions);
  g_clear_pointer (&self->history_rows, g_ptr_array_unref);
  g_clear_pointer (&self->backup_rows, g_ptr_array_unref);
  g_clear_pointer (&self->shown_message, g_free);
  g_clear_object (&self->app);
  G_OBJECT_CLASS (kobold_kobo_books_parent_class)->dispose (object);
}

static void
kobold_kobo_books_class_init (KoboldKoboBooksClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = kobold_kobo_books_dispose;
}

static void
kobold_kobo_books_init (KoboldKoboBooks *self)
{
  self->history_rows = g_ptr_array_new ();
  self->backup_rows = g_ptr_array_new ();
}

static GtkWidget *
drop_down (KoboldKoboBooks *self, const char *name, const char *const *texts)
{
  GtkWidget *widget = gtk_drop_down_new_from_strings (texts);
  kobold_name_widget (widget, name);
  gtk_widget_set_hexpand (widget, TRUE);
  g_signal_connect_object (widget, "notify::selected", G_CALLBACK (filter), self, G_CONNECT_SWAPPED);
  return widget;
}

static GtkWidget *
make_books_page (KoboldKoboBooks *self)
{
  self->search = gtk_search_entry_new ();
  gtk_search_entry_set_placeholder_text (GTK_SEARCH_ENTRY (self->search), _ ("Search books"));
  gtk_accessible_update_property (GTK_ACCESSIBLE (self->search), GTK_ACCESSIBLE_PROPERTY_LABEL, _ ("Search books"), -1);
  gtk_widget_set_hexpand (self->search, TRUE);
  g_signal_connect_object (self->search, "search-changed", G_CALLBACK (filter), self, G_CONNECT_SWAPPED);
  const char *const origins[] = { C_ ("@item:inlistbox origin filter", "All origins"), C_ ("@info book origin", "Kobo Store"), C_ ("@info book origin", "Komga"), C_ ("@info book origin", "Kobold"), C_ ("@info book origin", "Other file"), NULL };
  const char *const visibilities[] = { C_ ("@item:inlistbox visibility filter", "Shown and hidden"), C_ ("@item:inlistbox visibility filter", "Shown"), C_ ("@item:inlistbox visibility filter", "Hidden"), NULL };
  self->origin = drop_down (self, _ ("Origin"), origins);
  self->visibility = drop_down (self, _ ("Visibility"), visibilities);
  /* One under the other when their texts do not fit side by side. */
  GtkWidget *drop_downs = adw_wrap_box_new ();
  adw_wrap_box_set_child_spacing (ADW_WRAP_BOX (drop_downs), 6);
  adw_wrap_box_set_line_spacing (ADW_WRAP_BOX (drop_downs), 6);
  adw_wrap_box_set_justify (ADW_WRAP_BOX (drop_downs), ADW_JUSTIFY_FILL);
  adw_wrap_box_set_justify_last_line (ADW_WRAP_BOX (drop_downs), TRUE);
  adw_wrap_box_append (ADW_WRAP_BOX (drop_downs), self->origin);
  adw_wrap_box_append (ADW_WRAP_BOX (drop_downs), self->visibility);
  GtkWidget *filters = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_margin_start (filters, 12);
  gtk_widget_set_margin_end (filters, 12);
  gtk_widget_set_margin_top (filters, 6);
  gtk_widget_set_margin_bottom (filters, 6);
  gtk_box_append (GTK_BOX (filters), self->search);
  gtk_box_append (GTK_BOX (filters), drop_downs);

  GtkWidget *list = kobold_list_view_new (self->app, G_LIST_MODEL (self->rows), &hooks, self, 48);
  gtk_accessible_update_property (GTK_ACCESSIBLE (list), GTK_ACCESSIBLE_PROPERTY_LABEL, C_ ("@title:tab", "Books"), -1);
  GtkWidget *scrolled = gtk_scrolled_window_new ();
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scrolled), list);
  self->empty = adw_status_page_new ();
  gtk_widget_add_css_class (self->empty, "compact");
  self->list_stack = gtk_stack_new ();
  gtk_widget_set_vexpand (self->list_stack, TRUE);
  gtk_stack_add_named (GTK_STACK (self->list_stack), scrolled, "list");
  gtk_stack_add_named (GTK_STACK (self->list_stack), self->empty, "empty");

  self->counts = kobold_note ("");
  self->check_all = gtk_button_new_with_label (C_ ("@action:button", "Check All Shown"));
  g_signal_connect_object (self->check_all, "clicked", G_CALLBACK (check_all_clicked), self, G_CONNECT_SWAPPED);
  self->uncheck = gtk_button_new_with_label (C_ ("@action:button", "Uncheck"));
  g_signal_connect_object (self->uncheck, "clicked", G_CALLBACK (uncheck_clicked), self, G_CONNECT_SWAPPED);
  g_autoptr (GMenu) menu = g_menu_new ();
  for (guint i = 0; i < G_N_ELEMENTS (changes); i++)
    {
      g_autofree char *action = g_strconcat ("books.", changes[i].action, NULL);
      g_menu_append (menu, g_dpgettext2 (NULL, "@action:button", changes[i].label), action);
    }
  self->change = gtk_menu_button_new ();
  gtk_menu_button_set_label (GTK_MENU_BUTTON (self->change), C_ ("@action:button", "Change"));
  gtk_menu_button_set_direction (GTK_MENU_BUTTON (self->change), GTK_ARROW_UP);
  gtk_menu_button_set_menu_model (GTK_MENU_BUTTON (self->change), G_MENU_MODEL (menu));
  gtk_widget_add_css_class (self->change, "suggested-action");
  GtkWidget *buttons = adw_wrap_box_new ();
  adw_wrap_box_set_child_spacing (ADW_WRAP_BOX (buttons), 6);
  adw_wrap_box_set_line_spacing (ADW_WRAP_BOX (buttons), 6);
  adw_wrap_box_append (ADW_WRAP_BOX (buttons), self->check_all);
  adw_wrap_box_append (ADW_WRAP_BOX (buttons), self->uncheck);
  adw_wrap_box_append (ADW_WRAP_BOX (buttons), self->change);
  GtkWidget *bottom = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_margin_start (bottom, 12);
  gtk_widget_set_margin_end (bottom, 12);
  gtk_widget_set_margin_top (bottom, 9);
  gtk_widget_set_margin_bottom (bottom, 9);
  gtk_box_append (GTK_BOX (bottom), self->counts);
  gtk_box_append (GTK_BOX (bottom), buttons);

  GtkWidget *page = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_box_append (GTK_BOX (page), filters);
  gtk_box_append (GTK_BOX (page), self->list_stack);
  gtk_box_append (GTK_BOX (page), gtk_separator_new (GTK_ORIENTATION_HORIZONTAL));
  gtk_box_append (GTK_BOX (page), bottom);
  return page;
}

static GtkWidget *
make_rows_page (GtkWidget **group, const char *icon, const char *title, const char *description)
{
  *group = kobold_group (NULL, NULL);
  GtkWidget *page = adw_preferences_page_new ();
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (*group));
  GtkWidget *empty = adw_status_page_new ();
  adw_status_page_set_icon_name (ADW_STATUS_PAGE (empty), icon);
  adw_status_page_set_title (ADW_STATUS_PAGE (empty), title);
  adw_status_page_set_description (ADW_STATUS_PAGE (empty), description);
  gtk_widget_add_css_class (empty, "compact");
  GtkWidget *stack = gtk_stack_new ();
  gtk_stack_add_named (GTK_STACK (stack), page, "list");
  gtk_stack_add_named (GTK_STACK (stack), empty, "empty");
  return stack;
}

void
kobold_show_kobo_books (GtkWidget *parent, KoboldApp *app, const char *serial)
{
  KoboldKoboBooks *self = g_object_new (KOBOLD_TYPE_KOBO_BOOKS, "content-width", 720, "content-height", 680, "width-request", 340, "height-request", 300, NULL);
  self->app = g_object_ref (app);
  self->rows = g_list_store_new (KOBOLD_TYPE_ROW);
  self->actions = g_simple_action_group_new ();
  for (guint i = 0; i < G_N_ELEMENTS (changes); i++)
    {
      const GActionEntry entry = { .name = changes[i].action, .activate = change_activated };
      g_action_map_add_action_entries (G_ACTION_MAP (self->actions), &entry, 1, self);
    }
  gtk_widget_insert_action_group (GTK_WIDGET (self), "books", G_ACTION_GROUP (self->actions));

  AdwViewStack *stack = ADW_VIEW_STACK (adw_view_stack_new ());
  adw_view_stack_add_titled_with_icon (stack, make_books_page (self), "books", C_ ("@title:tab", "Books"), "folder-documents-symbolic");
  self->history_stack = make_rows_page (&self->history, "document-open-recent-symbolic", _ ("No change yet"), _ ("Changes made here are listed with a way to undo them."));
  adw_view_stack_add_titled_with_icon (stack, self->history_stack, "history", C_ ("@title:tab", "History"), "document-open-recent-symbolic");
  self->backups_stack = make_rows_page (&self->backups, "drive-harddisk-symbolic", _ ("No backup yet"), _ ("The Kobo's database is backed up before every change."));
  adw_view_stack_add_titled_with_icon (stack, self->backups_stack, "backups", C_ ("@title:tab", "Backups"), "drive-harddisk-symbolic");

  GtkWidget *switcher = adw_view_switcher_new ();
  adw_view_switcher_set_stack (ADW_VIEW_SWITCHER (switcher), stack);
  adw_view_switcher_set_policy (ADW_VIEW_SWITCHER (switcher), ADW_VIEW_SWITCHER_POLICY_WIDE);
  GtkWidget *header = adw_header_bar_new ();
  adw_header_bar_set_title_widget (ADW_HEADER_BAR (header), switcher);
  self->refresh = kobold_icon_button ("view-refresh-symbolic", C_ ("@action:button", "Refresh"));
  g_signal_connect_object (self->refresh, "clicked", G_CALLBACK (refresh_clicked), self, G_CONNECT_SWAPPED);
  adw_header_bar_pack_start (ADW_HEADER_BAR (header), self->refresh);
  self->spinner = adw_spinner_new ();
  adw_header_bar_pack_start (ADW_HEADER_BAR (header), self->spinner);
  self->error = adw_banner_new ("");
  adw_banner_set_use_markup (ADW_BANNER (self->error), FALSE);
  GtkWidget *bar = adw_view_switcher_bar_new ();
  adw_view_switcher_bar_set_stack (ADW_VIEW_SWITCHER_BAR (bar), stack);

  GtkWidget *view = adw_toolbar_view_new ();
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), header);
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), self->error);
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), GTK_WIDGET (stack));
  adw_toolbar_view_add_bottom_bar (ADW_TOOLBAR_VIEW (view), bar);
  GtkWidget *toasts = adw_toast_overlay_new ();
  adw_toast_overlay_set_child (ADW_TOAST_OVERLAY (toasts), view);
  adw_dialog_set_child (ADW_DIALOG (self), toasts);

  /* Too narrow for the tabs in the header: they go to the bottom. */
  AdwBreakpoint *breakpoint = adw_breakpoint_new (adw_breakpoint_condition_parse ("max-width: 560sp"));
  g_auto (GValue) yes = G_VALUE_INIT;
  g_value_init (&yes, G_TYPE_BOOLEAN);
  g_value_set_boolean (&yes, TRUE);
  adw_breakpoint_add_setter (breakpoint, G_OBJECT (bar), "reveal", &yes);
  g_auto (GValue) nothing = G_VALUE_INIT;
  g_value_init (&nothing, GTK_TYPE_WIDGET);
  adw_breakpoint_add_setter (breakpoint, G_OBJECT (header), "title-widget", &nothing);
  adw_dialog_add_breakpoint (ADW_DIALOG (self), breakpoint);

  /* What a former Kobo left goes away with the first answer. */
  kobold_app_open_kobo_books (app, serial);
  filter (self);
  self->shown_message = g_strdup (kobold_item_text (state_of (self), "message"));
  kobold_watch (app, KOBOLD_TOPIC_KOBO_BOOKS, update_state, self);
  kobold_watch (app, KOBOLD_TOPIC_OPERATION, update_state, self);
  kobold_watch (app, KOBOLD_TOPIC_KOBO_BOOK_LIST, update_books, self);
  kobold_watch (app, KOBOLD_TOPIC_KOBO_HISTORY, update_history, self);
  kobold_watch (app, KOBOLD_TOPIC_KOBO_BACKUPS, update_backups, self);
  update_books (self);
  update_state (self);
  adw_dialog_present (ADW_DIALOG (self), parent);
}
