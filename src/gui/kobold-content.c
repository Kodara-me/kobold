/* SPDX-License-Identifier: MIT */

#include "kobold-content.h"
#include "kobold-cover.h"
#include "kobold-list.h"
#include "kobold-shelf-editor.h"

struct _KoboldContent
{
  AdwBin parent_instance;
  KoboldApp *app;
  GListStore *rows;
  GtkWidget *stack;
  GtkWidget *cover;
  GtkWidget *title;
  GtkWidget *details;
  GtkWidget *edit_buttons;
  GtkWidget *follow;
  GtkWidget *volumes;
  GtkWidget *books_stack;
  GtkWidget *list;
  char *shown_id;
  char *shown_volumes;
  gboolean updating;
};

G_DEFINE_FINAL_TYPE (KoboldContent, kobold_content, ADW_TYPE_BIN)

static gboolean
has_kobo (KoboldContent *self)
{
  return *kobold_item_text (kobold_app_get_state (self->app, KOBOLD_TOPIC_KOBO), "serial") != '\0';
}

/* --- The books --- */

static void
show_book (gpointer owner, KoboldRow *row, KoboldRowView *view)
{
  KoboldContent *self = owner;
  const char *id = kobold_row_get_text (row, "id");
  const char *selection = kobold_row_get_text (row, "selection");
  kobold_row_view_set_texts (view, kobold_row_get_text (row, "title"), kobold_row_get_text (row, "subtitle"));
  g_autofree char *cover = g_strconcat ("book/", id, NULL);
  kobold_row_view_set_cover (view, cover);
  /* A book followed with its series is not chosen one by one. */
  kobold_row_view_set_check (view, !g_str_equal (selection, "none"), has_kobo (self) && !g_str_equal (selection, "group"));
  gboolean on_shelf = kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_CONTENT), "onShelf") || g_str_has_prefix (id, "shelf:");
  kobold_row_view_set_button (view, on_shelf ? "document-edit-symbolic" : NULL, C_ ("@action:button", "Edit Book…"), TRUE);
}

static void
book_toggled (gpointer owner, KoboldRow *row, gboolean checked)
{
  KoboldContent *self = owner;
  kobold_app_select_book (self->app, kobold_row_get_text (row, "id"), checked, self, kobold_toast_error);
}

static void
book_activated (gpointer owner, KoboldRow *row)
{
  KoboldContent *self = owner;
  const char *selection = kobold_row_get_text (row, "selection");
  if (has_kobo (self) && !g_str_equal (selection, "group"))
    book_toggled (self, row, g_str_equal (selection, "none"));
}

static void
book_clicked (gpointer owner, KoboldRow *row)
{
  KoboldContent *self = owner;
  kobold_shelf_editor_open_book (GTK_WIDGET (self), self->app, kobold_row_get_text (row, "id"));
}

static const KoboldListHooks hooks = { .show = show_book, .activated = book_activated, .toggled = book_toggled, .clicked = book_clicked };

/* --- What is open --- */

static void
update_books_stack (KoboldContent *self)
{
  const char *page = g_list_model_get_n_items (G_LIST_MODEL (self->rows)) > 0                                           ? "list"
                     : kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_CONTENT), "loading") ? "loading"
                                                                                                                       : "empty";
  gtk_stack_set_visible_child_name (GTK_STACK (self->books_stack), page);
}

static void
update_books (gpointer data)
{
  KoboldContent *self = data;
  g_autoptr (KoboldList) list = kobold_app_get (self->app, KOBOLD_TOPIC_BOOKS);
  kobold_rows_update (self->rows, list, "id", 0);
  update_books_stack (self);
}

static void
update (gpointer data)
{
  KoboldContent *self = data;
  const KoboldItem *item = kobold_app_get_state (self->app, KOBOLD_TOPIC_CONTENT);
  const char *kind = kobold_item_text (item, "kind");
  if (*kind == '\0')
    {
      gtk_stack_set_visible_child_name (GTK_STACK (self->stack), "nothing");
      return;
    }
  gtk_stack_set_visible_child_name (GTK_STACK (self->stack), "item");
  gboolean series = g_str_equal (kind, "series");
  const char *cover = kobold_item_text (item, "cover");
  gtk_widget_set_visible (self->cover, *cover != '\0');
  kobold_cover_set_address (KOBOLD_COVER (self->cover), cover);
  kobold_set_label (self->title, kobold_item_text (item, "title"));
  kobold_set_label (self->details, kobold_item_text (item, "details"));
  gtk_widget_set_visible (self->edit_buttons, series && kobold_item_flag (item, "onShelf"));

  const char *kobo = kobold_item_text (kobold_app_get_state (self->app, KOBOLD_TOPIC_KOBO), "name");
  g_autofree char *follow = kobold_format (series ? C_ ("@option:check", "Follow this series on %1") : C_ ("@option:check", "Follow on %1"), kobo, NULL);
  gboolean can = has_kobo (self);
  kobold_row_texts (self->follow, can ? follow : _ ("Plug in a Kobo to choose its books"), NULL);
  self->updating = TRUE;
  kobold_set_switch (self->follow, kobold_item_flag (item, "followed"));
  /* What the user is typing stays, unless something else is shown. */
  const char *id = kobold_item_text (item, "id");
  const char *volumes = kobold_item_text (item, "volumes");
  if (g_strcmp0 (self->shown_id, id) != 0 || g_strcmp0 (self->shown_volumes, volumes) != 0)
    {
      gtk_editable_set_text (GTK_EDITABLE (self->volumes), volumes);
      /* Setting the text is not a change to apply. */
      adw_entry_row_set_show_apply_button (ADW_ENTRY_ROW (self->volumes), FALSE);
      adw_entry_row_set_show_apply_button (ADW_ENTRY_ROW (self->volumes), TRUE);
      gtk_widget_remove_css_class (self->volumes, "error");
      g_set_str (&self->shown_id, id);
      g_set_str (&self->shown_volumes, volumes);
    }
  self->updating = FALSE;
  gtk_widget_set_sensitive (self->follow, can);
  gtk_widget_set_sensitive (self->volumes, can);
  gtk_widget_set_visible (self->volumes, series);
  update_books_stack (self);
}

static void
kobo_changed (gpointer data)
{
  KoboldContent *self = data;
  update (self);
  kobold_list_view_refresh (self->list);
}

/* The switch goes back to what is when the change was refused. */
static void
follow_done (gpointer owner, const char *error)
{
  kobold_toast_error (owner, error);
  update (owner);
}

static void
follow_toggled (KoboldContent *self)
{
  if (self->updating)
    return;
  const KoboldItem *item = kobold_app_get_state (self->app, KOBOLD_TOPIC_CONTENT);
  gboolean wanted = adw_switch_row_get_active (ADW_SWITCH_ROW (self->follow));
  if (wanted != kobold_item_flag (item, "followed"))
    kobold_app_follow_current (self->app, wanted, gtk_editable_get_text (GTK_EDITABLE (self->volumes)), self, follow_done);
}

static void
volumes_changed (KoboldContent *self)
{
  g_autofree char *problem = kobold_check_volumes (gtk_editable_get_text (GTK_EDITABLE (self->volumes)));
  if (problem != NULL)
    gtk_widget_add_css_class (self->volumes, "error");
  else
    gtk_widget_remove_css_class (self->volumes, "error");
  gtk_widget_set_tooltip_text (self->volumes, problem != NULL ? problem : _ ("Leave empty for every volume, or enter a range such as 1-10 or 1-3,7,10-"));
}

static void
volumes_applied (KoboldContent *self)
{
  kobold_app_follow_current (self->app, TRUE, gtk_editable_get_text (GTK_EDITABLE (self->volumes)), self, follow_done);
}

static void
edit_series (KoboldContent *self)
{
  kobold_shelf_editor_open_series (GTK_WIDGET (self), self->app, kobold_item_text (kobold_app_get_state (self->app, KOBOLD_TOPIC_CONTENT), "id"), FALSE);
}

static void
find_metadata (KoboldContent *self)
{
  kobold_shelf_editor_open_series (GTK_WIDGET (self), self->app, kobold_item_text (kobold_app_get_state (self->app, KOBOLD_TOPIC_CONTENT), "id"), TRUE);
}

static void
kobold_content_dispose (GObject *object)
{
  KoboldContent *self = KOBOLD_CONTENT (object);
  adw_bin_set_child (ADW_BIN (self), NULL);
  g_clear_object (&self->rows);
  g_clear_object (&self->app);
  g_clear_pointer (&self->shown_id, g_free);
  g_clear_pointer (&self->shown_volumes, g_free);
  G_OBJECT_CLASS (kobold_content_parent_class)->dispose (object);
}

static void
kobold_content_class_init (KoboldContentClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = kobold_content_dispose;
}

static void
kobold_content_init (KoboldContent *self)
{
}

static GtkWidget *
make_header (KoboldContent *self)
{
  self->cover = kobold_cover_new (self->app, 96, 144);
  gtk_widget_set_valign (self->cover, GTK_ALIGN_START);
  self->title = gtk_label_new (NULL);
  gtk_label_set_wrap (GTK_LABEL (self->title), TRUE);
  gtk_label_set_wrap_mode (GTK_LABEL (self->title), PANGO_WRAP_WORD_CHAR);
  gtk_label_set_xalign (GTK_LABEL (self->title), 0);
  gtk_widget_add_css_class (self->title, "title-2");
  self->details = kobold_note ("");

  self->edit_buttons = adw_wrap_box_new ();
  adw_wrap_box_set_child_spacing (ADW_WRAP_BOX (self->edit_buttons), 6);
  adw_wrap_box_set_line_spacing (ADW_WRAP_BOX (self->edit_buttons), 6);
  GtkWidget *edit = gtk_button_new_with_label (C_ ("@action:button", "Edit Series…"));
  g_signal_connect_object (edit, "clicked", G_CALLBACK (edit_series), self, G_CONNECT_SWAPPED);
  GtkWidget *find = gtk_button_new_with_label (C_ ("@action:button", "Find Metadata…"));
  g_signal_connect_object (find, "clicked", G_CALLBACK (find_metadata), self, G_CONNECT_SWAPPED);
  adw_wrap_box_append (ADW_WRAP_BOX (self->edit_buttons), edit);
  adw_wrap_box_append (ADW_WRAP_BOX (self->edit_buttons), find);

  GtkWidget *texts = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_hexpand (texts, TRUE);
  gtk_widget_set_valign (texts, GTK_ALIGN_CENTER);
  gtk_box_append (GTK_BOX (texts), self->title);
  gtk_box_append (GTK_BOX (texts), self->details);
  gtk_box_append (GTK_BOX (texts), self->edit_buttons);
  GtkWidget *top = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 18);
  gtk_box_append (GTK_BOX (top), self->cover);
  gtk_box_append (GTK_BOX (top), texts);

  self->follow = adw_switch_row_new ();
  gtk_widget_set_name (self->follow, "follow");
  adw_action_row_set_title_lines (ADW_ACTION_ROW (self->follow), 2);
  g_signal_connect_object (self->follow, "notify::active", G_CALLBACK (follow_toggled), self, G_CONNECT_SWAPPED);
  self->volumes = adw_entry_row_new ();
  gtk_widget_set_name (self->volumes, "volumes");
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (self->volumes), _ ("Volumes, such as 1-3,7 (all when empty)"));
  g_signal_connect_object (self->volumes, "changed", G_CALLBACK (volumes_changed), self, G_CONNECT_SWAPPED);
  g_signal_connect_object (self->volumes, "apply", G_CALLBACK (volumes_applied), self, G_CONNECT_SWAPPED);
  GtkWidget *choices = gtk_list_box_new ();
  gtk_list_box_set_selection_mode (GTK_LIST_BOX (choices), GTK_SELECTION_NONE);
  gtk_widget_add_css_class (choices, "boxed-list");
  gtk_list_box_append (GTK_LIST_BOX (choices), self->follow);
  gtk_list_box_append (GTK_LIST_BOX (choices), self->volumes);

  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 12);
  gtk_widget_set_margin_start (box, 12);
  gtk_widget_set_margin_end (box, 12);
  gtk_widget_set_margin_top (box, 6);
  gtk_widget_set_margin_bottom (box, 12);
  gtk_box_append (GTK_BOX (box), top);
  gtk_box_append (GTK_BOX (box), choices);
  return box;
}

GtkWidget *
kobold_content_new (KoboldApp *app)
{
  KoboldContent *self = g_object_new (KOBOLD_TYPE_CONTENT, NULL);
  self->app = g_object_ref (app);
  self->rows = g_list_store_new (KOBOLD_TYPE_ROW);

  self->list = kobold_list_view_new (app, G_LIST_MODEL (self->rows), &hooks, self, 48);
  gtk_accessible_update_property (GTK_ACCESSIBLE (self->list), GTK_ACCESSIBLE_PROPERTY_LABEL, C_ ("@title:group", "Books"), -1);
  GtkWidget *scrolled = gtk_scrolled_window_new ();
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scrolled), self->list);
  GtkWidget *spinner = adw_spinner_new ();
  gtk_widget_set_size_request (spinner, 32, 32);
  gtk_widget_set_halign (spinner, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (spinner, GTK_ALIGN_CENTER);
  gtk_accessible_update_property (GTK_ACCESSIBLE (spinner), GTK_ACCESSIBLE_PROPERTY_LABEL, _ ("Loading books…"), -1);
  GtkWidget *empty = adw_status_page_new ();
  adw_status_page_set_title (ADW_STATUS_PAGE (empty), _ ("No books"));
  gtk_widget_add_css_class (empty, "compact");
  self->books_stack = gtk_stack_new ();
  gtk_widget_set_vexpand (self->books_stack, TRUE);
  gtk_stack_add_named (GTK_STACK (self->books_stack), scrolled, "list");
  gtk_stack_add_named (GTK_STACK (self->books_stack), spinner, "loading");
  gtk_stack_add_named (GTK_STACK (self->books_stack), empty, "empty");

  GtkWidget *item = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_box_append (GTK_BOX (item), make_header (self));
  gtk_box_append (GTK_BOX (item), self->books_stack);

  GtkWidget *nothing = adw_status_page_new ();
  adw_status_page_set_icon_name (ADW_STATUS_PAGE (nothing), "folder-documents-symbolic");
  adw_status_page_set_title (ADW_STATUS_PAGE (nothing), _ ("Choose a series in the sidebar"));
  adw_status_page_set_description (ADW_STATUS_PAGE (nothing), _ ("Check books, or follow the whole series, to put them on the current Kobo."));
  self->stack = gtk_stack_new ();
  gtk_stack_add_named (GTK_STACK (self->stack), nothing, "nothing");
  gtk_stack_add_named (GTK_STACK (self->stack), item, "item");
  adw_bin_set_child (ADW_BIN (self), self->stack);

  kobold_watch (app, KOBOLD_TOPIC_CONTENT, update, self);
  kobold_watch (app, KOBOLD_TOPIC_BOOKS, update_books, self);
  kobold_watch (app, KOBOLD_TOPIC_KOBO, kobo_changed, self);
  volumes_changed (self);
  update_books (self);
  update (self);
  return GTK_WIDGET (self);
}
