/* SPDX-License-Identifier: MIT */

#include "kobold-shelf-editor.h"
#include "kobold-cover.h"

/* One value: its row and what the user types in. */
typedef struct
{
  char *field;
  GtkWidget *row;
  GtkWidget *label; /* Of a value of several lines only. */
  GtkWidget *text;  /* The same: the others are entries. */
  GtkWidget *revert;
  char *shown;
} Field;

/* What waits until the changes are saved. */
typedef enum
{
  NEXT_NOTHING,
  NEXT_LOOKUP,
  NEXT_VOLUMES,
} Next;

#define KOBOLD_TYPE_SHELF_EDITOR (kobold_shelf_editor_get_type ())
G_DECLARE_FINAL_TYPE (KoboldShelfEditor, kobold_shelf_editor, KOBOLD, SHELF_EDITOR, AdwDialog)

struct _KoboldShelfEditor
{
  AdwDialog parent_instance;
  KoboldApp *app;
  gboolean start_with_lookup;
  gboolean updating;
  Next next;

  GtkWidget *navigation;
  AdwNavigationPage *edit_page;
  GtkWidget *save;
  GtkWidget *cover_group;
  GtkWidget *cover;
  GtkWidget *cover_row;
  GtkWidget *cover_page;
  GtkWidget *reset_cover;
  GtkWidget *values;
  GPtrArray *fields;
  GtkWidget *actions;
  GtkWidget *volumes;

  GtkWidget *query;
  GtkWidget *results_stack;
  GtkWidget *results_status;
  GtkWidget *results;
  GPtrArray *result_rows;

  AdwNavigationPage *compare_page;
  GtkWidget *comparison;
  GPtrArray *comparison_rows;
  GtkWidget *to_volumes;
  GtkWidget *apply;
};

G_DEFINE_FINAL_TYPE (KoboldShelfEditor, kobold_shelf_editor, ADW_TYPE_DIALOG)

static const KoboldItem *
editor (KoboldShelfEditor *self)
{
  return kobold_app_get_state (self->app, KOBOLD_TOPIC_EDITOR);
}

/* --- The values --- */

static void
field_free (gpointer data)
{
  Field *field = data;
  g_free (field->field);
  g_free (field->shown);
  g_free (field);
}

static char *
field_text (Field *field)
{
  if (field->text == NULL)
    return g_strdup (gtk_editable_get_text (GTK_EDITABLE (field->row)));
  GtkTextBuffer *buffer = gtk_text_view_get_buffer (GTK_TEXT_VIEW (field->text));
  GtkTextIter start, end;
  gtk_text_buffer_get_bounds (buffer, &start, &end);
  return gtk_text_buffer_get_text (buffer, &start, &end, FALSE);
}

static gboolean
is_changed (Field *field)
{
  g_autofree char *text = field_text (field);
  return g_strcmp0 (text, field->shown) != 0;
}

static gboolean
is_dirty (KoboldShelfEditor *self)
{
  for (guint i = 0; i < self->fields->len; i++)
    if (is_changed (g_ptr_array_index (self->fields, i)))
      return TRUE;
  return FALSE;
}

static void
text_changed (KoboldShelfEditor *self)
{
  if (self->updating)
    return;
  gboolean dirty = is_dirty (self);
  gtk_widget_set_sensitive (self->save, dirty);
  adw_dialog_set_can_close (ADW_DIALOG (self), !dirty);
}

static void
revert_clicked (GtkButton *button, KoboldShelfEditor *self)
{
  kobold_app_clear_field (self->app, g_object_get_data (G_OBJECT (button), "kobold-field"), self, kobold_toast_error);
}

static void
field_show (KoboldShelfEditor *self, Field *field, const KoboldItem *item)
{
  const char *value = kobold_item_text (item, "value");
  const char *source = kobold_item_flag (item, "mixed") ? _ ("Several values") : kobold_item_text (item, "sourceLabel");
  g_autofree char *title = *source != '\0' ? g_strdup_printf ("%s · %s", kobold_item_text (item, "label"), source) : g_strdup (kobold_item_text (item, "label"));
  if (field->label != NULL)
    kobold_set_label (field->label, title);
  else
    adw_preferences_row_set_title (ADW_PREFERENCES_ROW (field->row), title);
  gtk_widget_set_visible (field->revert, kobold_item_flag (item, "manual"));
  /* What is typed and not saved stays. */
  if (g_strcmp0 (field->shown, value) == 0 || (field->shown != NULL && is_changed (field)))
    return;
  g_set_str (&field->shown, value);
  if (field->text != NULL)
    gtk_text_buffer_set_text (gtk_text_view_get_buffer (GTK_TEXT_VIEW (field->text)), value, -1);
  else
    gtk_editable_set_text (GTK_EDITABLE (field->row), value);
}

static Field *
field_new (KoboldShelfEditor *self, const KoboldItem *item)
{
  Field *field = g_new0 (Field, 1);
  field->field = g_strdup (kobold_item_text (item, "field"));
  field->revert = kobold_icon_button ("edit-undo-symbolic", C_ ("@info:tooltip", "Clear the manual value: the next source shows again"));
  g_object_set_data (G_OBJECT (field->revert), "kobold-field", field->field);
  g_signal_connect_object (field->revert, "clicked", G_CALLBACK (revert_clicked), self, 0);
  if (!kobold_item_flag (item, "multiline"))
    {
      field->row = adw_entry_row_new ();
      adw_preferences_row_set_use_markup (ADW_PREFERENCES_ROW (field->row), FALSE);
      adw_entry_row_add_suffix (ADW_ENTRY_ROW (field->row), field->revert);
      g_signal_connect_object (field->row, "changed", G_CALLBACK (text_changed), self, G_CONNECT_SWAPPED);
    }
  else
    {
      field->row = adw_preferences_row_new ();
      gtk_list_box_row_set_activatable (GTK_LIST_BOX_ROW (field->row), FALSE);
      gtk_widget_set_focusable (field->row, FALSE);
      field->label = kobold_note ("");
      gtk_widget_add_css_class (field->label, "caption");
      gtk_widget_set_hexpand (field->label, TRUE);
      GtkWidget *top = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
      gtk_box_append (GTK_BOX (top), field->label);
      gtk_box_append (GTK_BOX (top), field->revert);
      field->text = gtk_text_view_new ();
      gtk_text_view_set_wrap_mode (GTK_TEXT_VIEW (field->text), GTK_WRAP_WORD_CHAR);
      gtk_text_view_set_accepts_tab (GTK_TEXT_VIEW (field->text), FALSE);
      gtk_widget_add_css_class (field->text, "kobold-text");
      gtk_accessible_update_property (GTK_ACCESSIBLE (field->text), GTK_ACCESSIBLE_PROPERTY_LABEL, kobold_item_text (item, "label"), -1);
      g_signal_connect_object (gtk_text_view_get_buffer (GTK_TEXT_VIEW (field->text)), "changed", G_CALLBACK (text_changed), self, G_CONNECT_SWAPPED);
      GtkWidget *scrolled = gtk_scrolled_window_new ();
      gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
      gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scrolled), field->text);
      gtk_widget_set_size_request (scrolled, -1, 110);
      GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 3);
      gtk_widget_set_margin_start (box, 12);
      gtk_widget_set_margin_end (box, 12);
      gtk_widget_set_margin_top (box, 9);
      gtk_widget_set_margin_bottom (box, 9);
      gtk_box_append (GTK_BOX (box), top);
      gtk_box_append (GTK_BOX (box), scrolled);
      gtk_list_box_row_set_child (GTK_LIST_BOX_ROW (field->row), box);
    }
  gtk_widget_set_name (field->row, field->field);
  return field;
}

static void
update_fields (gpointer data)
{
  KoboldShelfEditor *self = data;
  g_autoptr (KoboldList) list = kobold_app_get (self->app, KOBOLD_TOPIC_EDITOR_FIELDS);
  gboolean same = kobold_list_size (list) == self->fields->len;
  for (guint i = 0; same && i < self->fields->len; i++)
    same = g_str_equal (((Field *) g_ptr_array_index (self->fields, i))->field, kobold_item_text (kobold_list_get (list, i), "field"));
  self->updating = TRUE;
  if (!same)
    {
      for (guint i = 0; i < self->fields->len; i++)
        adw_preferences_group_remove (ADW_PREFERENCES_GROUP (self->values), ((Field *) g_ptr_array_index (self->fields, i))->row);
      g_ptr_array_set_size (self->fields, 0);
      for (guint i = 0; i < kobold_list_size (list); i++)
        {
          Field *field = field_new (self, kobold_list_get (list, i));
          adw_preferences_group_add (ADW_PREFERENCES_GROUP (self->values), field->row);
          g_ptr_array_add (self->fields, field);
        }
    }
  for (guint i = 0; i < self->fields->len; i++)
    field_show (self, g_ptr_array_index (self->fields, i), kobold_list_get (list, i));
  self->updating = FALSE;
  text_changed (self);
}

/* --- What is edited --- */

static void
update_editor (gpointer data)
{
  KoboldShelfEditor *self = data;
  const KoboldItem *state = editor (self);
  const char *kind = kobold_item_text (state, "kind");
  gboolean series = g_str_equal (kind, "series");
  gboolean books = g_str_equal (kind, "books");
  g_autofree char *several = kobold_format (C_ ("@title:dialog", "Edit %1"), kobold_item_text (state, "title"), NULL);
  const char *title = series ? C_ ("@title:dialog", "Edit Series") : books ? several : C_ ("@title:dialog", "Edit Book");
  adw_navigation_page_set_title (self->edit_page, title);
  adw_dialog_set_title (ADW_DIALOG (self), title);

  gtk_widget_set_visible (self->cover_group, !books);
  gtk_widget_set_visible (self->actions, !books);
  gtk_widget_set_visible (self->volumes, series);
  gtk_widget_set_visible (self->to_volumes, series);
  kobold_cover_set_address (KOBOLD_COVER (self->cover), books ? "" : kobold_item_text (state, "cover"));
  const char *choice = kobold_item_text (state, "coverChoice");
  g_autofree char *number = g_strdup_printf ("%" G_GINT64_FORMAT, kobold_item_number (state, "coverPage") + 1);
  g_autofree char *page = kobold_format (_ ("Cover: page %1"), number, NULL);
  kobold_row_texts (self->cover_row, g_str_equal (choice, "image") ? _ ("Cover: a chosen image") : g_str_equal (choice, "page") ? page : _ ("Cover: from the file"), NULL);
  gint64 pages = kobold_item_number (state, "pageCount");
  gtk_widget_set_visible (self->cover_page, pages > 1);
  if (pages > 1)
    {
      GtkAdjustment *adjustment = adw_spin_row_get_adjustment (ADW_SPIN_ROW (self->cover_page));
      if (gtk_adjustment_get_upper (adjustment) != (double) pages)
        gtk_adjustment_configure (adjustment, MAX (1, (double) kobold_item_number (state, "coverPage") + 1), 1, (double) pages, 1, 10, 0);
    }
  gtk_widget_set_visible (self->reset_cover, !g_str_equal (choice, "file") && *choice != '\0');
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (self->reset_cover), series ? C_ ("@action:button", "First Book's Cover") : C_ ("@action:button", "File's Cover"));

  gboolean busy = kobold_item_flag (state, "busy");
  const char *error = kobold_item_text (state, "error");
  gtk_widget_set_sensitive (self->apply, !busy);
  adw_status_page_set_title (ADW_STATUS_PAGE (self->results_status), *error != '\0' ? _ ("The Lookup Failed") : _ ("No Results"));
  adw_status_page_set_description (ADW_STATUS_PAGE (self->results_status), *error != '\0' ? error : _ ("Try with other words."));
  gtk_stack_set_visible_child_name (GTK_STACK (self->results_stack), busy ? "busy" : self->result_rows->len > 0 ? "results" : "status");
}

static void go_on (KoboldShelfEditor *self);

static void
saved (gpointer owner, const char *error)
{
  KoboldShelfEditor *self = owner;
  if (error != NULL)
    {
      self->next = NEXT_NOTHING;
      kobold_toast (GTK_WIDGET (self), error);
      return;
    }
  /* The values shown are the ones saved, even when they were tidied. */
  self->updating = TRUE;
  g_autoptr (KoboldList) list = kobold_app_get (self->app, KOBOLD_TOPIC_EDITOR_FIELDS);
  for (guint i = 0; i < self->fields->len && i < kobold_list_size (list); i++)
    {
      Field *field = g_ptr_array_index (self->fields, i);
      g_clear_pointer (&field->shown, g_free);
      field_show (self, field, kobold_list_get (list, i));
    }
  self->updating = FALSE;
  text_changed (self);
  go_on (self);
}

static void
save (KoboldShelfEditor *self)
{
  g_autoptr (GStrvBuilder) names = g_strv_builder_new ();
  g_autoptr (GStrvBuilder) values = g_strv_builder_new ();
  for (guint i = 0; i < self->fields->len; i++)
    {
      Field *field = g_ptr_array_index (self->fields, i);
      if (!is_changed (field))
        continue;
      g_strv_builder_add (names, field->field);
      g_strv_builder_take (values, field_text (field));
    }
  g_auto (GStrv) name_list = g_strv_builder_end (names);
  g_auto (GStrv) value_list = g_strv_builder_end (values);
  kobold_app_save_fields (self->app, (const char *const *) name_list, (const char *const *) value_list, self, saved);
}

static void
save_clicked (KoboldShelfEditor *self)
{
  self->next = NEXT_NOTHING;
  save (self);
}

static void
start_lookup (KoboldShelfEditor *self)
{
  const char *text = kobold_item_text (editor (self), "lookupText");
  gtk_editable_set_text (GTK_EDITABLE (self->query), text);
  adw_navigation_view_push_by_tag (ADW_NAVIGATION_VIEW (self->navigation), "lookup");
  kobold_app_load_comicvine_key (self->app);
  kobold_app_lookup (self->app, text);
}

static void
go_on (KoboldShelfEditor *self)
{
  Next next = self->next;
  self->next = NEXT_NOTHING;
  if (next == NEXT_LOOKUP)
    start_lookup (self);
  else if (next == NEXT_VOLUMES)
    kobold_app_edit_volumes (self->app, self, kobold_toast_error);
}

static void
save_then (KoboldShelfEditor *self, Next next)
{
  self->next = next;
  if (is_dirty (self))
    save (self);
  else
    go_on (self);
}

static void
find_clicked (KoboldShelfEditor *self)
{
  save_then (self, NEXT_LOOKUP);
}

static void
volumes_clicked (KoboldShelfEditor *self)
{
  save_then (self, NEXT_VOLUMES);
}

/* --- The cover --- */

static void
page_clicked (KoboldShelfEditor *self)
{
  kobold_app_set_cover_page (self->app, (int) adw_spin_row_get_value (ADW_SPIN_ROW (self->cover_page)) - 1, self, kobold_toast_error);
}

static void
reset_clicked (KoboldShelfEditor *self)
{
  kobold_app_reset_cover (self->app, self, kobold_toast_error);
}

static void
image_chosen (GObject *source, GAsyncResult *result, gpointer data)
{
  g_autoptr (KoboldShelfEditor) self = data;
  g_autoptr (GFile) file = gtk_file_dialog_open_finish (GTK_FILE_DIALOG (source), result, NULL);
  g_autofree char *path = file != NULL ? g_file_get_path (file) : NULL;
  if (path != NULL && self->app != NULL)
    kobold_app_set_cover_image (self->app, path, self, kobold_toast_error);
}

static void
image_clicked (KoboldShelfEditor *self)
{
  g_autoptr (GtkFileDialog) dialog = gtk_file_dialog_new ();
  gtk_file_dialog_set_title (dialog, C_ ("@title:window", "Choose the Cover"));
  g_autoptr (GtkFileFilter) filter = gtk_file_filter_new ();
  gtk_file_filter_set_name (filter, _ ("Images (JPEG, PNG, WebP)"));
  const char *const suffixes[] = { "jpg", "jpeg", "png", "webp" };
  for (guint i = 0; i < G_N_ELEMENTS (suffixes); i++)
    gtk_file_filter_add_suffix (filter, suffixes[i]);
  gtk_file_dialog_set_default_filter (dialog, filter);
  gtk_file_dialog_open (dialog, GTK_WINDOW (gtk_widget_get_root (GTK_WIDGET (self))), NULL, image_chosen, g_object_ref (self));
}

/* --- The lookup --- */

static void
search (KoboldShelfEditor *self)
{
  const char *text = gtk_editable_get_text (GTK_EDITABLE (self->query));
  if (*text != '\0')
    kobold_app_lookup (self->app, text);
}

static void
result_activated (GtkWidget *row, KoboldShelfEditor *self)
{
  guint position = 0;
  if (!g_ptr_array_find (self->result_rows, row, &position))
    return;
  kobold_app_choose_result (self->app, position);
  adw_navigation_view_push_by_tag (ADW_NAVIGATION_VIEW (self->navigation), "compare");
}

static void
clear_rows (GtkWidget *group, GPtrArray *rows)
{
  for (guint i = 0; i < rows->len; i++)
    adw_preferences_group_remove (ADW_PREFERENCES_GROUP (group), g_ptr_array_index (rows, i));
  g_ptr_array_set_size (rows, 0);
}

static void
update_results (gpointer data)
{
  KoboldShelfEditor *self = data;
  clear_rows (self->results, self->result_rows);
  g_autoptr (KoboldList) list = kobold_app_get (self->app, KOBOLD_TOPIC_LOOKUP_RESULTS);
  for (guint i = 0; i < kobold_list_size (list); i++)
    {
      const KoboldItem *result = kobold_list_get (list, i);
      GtkWidget *row = adw_action_row_new ();
      kobold_row_texts (row, kobold_item_text (result, "label"), NULL);
      adw_action_row_set_title_lines (ADW_ACTION_ROW (row), 0);
      GtkWidget *cover = kobold_cover_new (self->app, 40, 60);
      gtk_widget_set_margin_top (cover, 6);
      gtk_widget_set_margin_bottom (cover, 6);
      kobold_cover_set_address (KOBOLD_COVER (cover), kobold_item_text (result, "coverUrl"));
      adw_action_row_add_prefix (ADW_ACTION_ROW (row), cover);
      adw_action_row_add_suffix (ADW_ACTION_ROW (row), gtk_image_new_from_icon_name ("go-next-symbolic"));
      gtk_list_box_row_set_activatable (GTK_LIST_BOX_ROW (row), TRUE);
      g_signal_connect_object (row, "activated", G_CALLBACK (result_activated), self, 0);
      adw_preferences_group_add (ADW_PREFERENCES_GROUP (self->results), row);
      g_ptr_array_add (self->result_rows, row);
    }
  update_editor (self);
}

static void
field_checked (GtkCheckButton *check, KoboldShelfEditor *self)
{
  if (!self->updating)
    kobold_app_check_field (self->app, g_object_get_data (G_OBJECT (check), "kobold-field"), gtk_check_button_get_active (check));
}

static void
update_comparison (gpointer data)
{
  KoboldShelfEditor *self = data;
  g_autoptr (KoboldList) list = kobold_app_get (self->app, KOBOLD_TOPIC_LOOKUP_COMPARISON);
  self->updating = TRUE;
  /* The same fields: only their checks changed. */
  gboolean same = kobold_list_size (list) == self->comparison_rows->len;
  for (guint i = 0; same && i < kobold_list_size (list); i++)
    same = kobold_list_get (list, i) == g_object_get_data (g_ptr_array_index (self->comparison_rows, i), "kobold-item")
           || g_str_equal (kobold_item_text (g_object_get_data (g_ptr_array_index (self->comparison_rows, i), "kobold-item"), "found"), kobold_item_text (kobold_list_get (list, i), "found"));
  if (!same)
    clear_rows (self->comparison, self->comparison_rows);
  for (guint i = 0; i < kobold_list_size (list); i++)
    {
      const KoboldItem *item = kobold_list_get (list, i);
      if (same)
        {
          GtkWidget *check = adw_action_row_get_activatable_widget (g_ptr_array_index (self->comparison_rows, i));
          gtk_check_button_set_active (GTK_CHECK_BUTTON (check), kobold_item_flag (item, "checked"));
          continue;
        }
      GtkWidget *row = adw_action_row_new ();
      const char *current = kobold_item_text (item, "current");
      g_autofree char *now = kobold_format (C_ ("@info current value", "Now: %1"), *current != '\0' ? current : "—", NULL);
      g_autofree char *found = kobold_format (C_ ("@info found value", "Found: %1"), kobold_item_text (item, "found"), NULL);
      g_autofree char *texts = g_strdup_printf ("%s\n%s", now, found);
      kobold_row_texts (row, kobold_item_text (item, "label"), texts);
      adw_action_row_set_subtitle_lines (ADW_ACTION_ROW (row), 6);
      GtkWidget *check = gtk_check_button_new ();
      gtk_check_button_set_active (GTK_CHECK_BUTTON (check), kobold_item_flag (item, "checked"));
      g_object_set_data_full (G_OBJECT (check), "kobold-field", g_strdup (kobold_item_text (item, "field")), g_free);
      g_signal_connect_object (check, "toggled", G_CALLBACK (field_checked), self, 0);
      adw_action_row_add_prefix (ADW_ACTION_ROW (row), check);
      adw_action_row_set_activatable_widget (ADW_ACTION_ROW (row), check);
      g_object_set_data_full (G_OBJECT (row), "kobold-item", kobold_item_ref (item), (GDestroyNotify) kobold_item_unref);
      adw_preferences_group_add (ADW_PREFERENCES_GROUP (self->comparison), row);
      g_ptr_array_add (self->comparison_rows, row);
    }
  self->updating = FALSE;
}

static void
apply_clicked (KoboldShelfEditor *self)
{
  kobold_app_apply_lookup (self->app, gtk_widget_get_visible (self->to_volumes) && adw_switch_row_get_active (ADW_SWITCH_ROW (self->to_volumes)));
}

static void
happened (KoboldShelfEditor *self, guint event, gboolean ok, const char *message)
{
  if (event != KOBOLD_EVENT_LOOKUP || adw_navigation_view_get_visible_page (ADW_NAVIGATION_VIEW (self->navigation)) != self->compare_page)
    return;
  if (!ok)
    {
      kobold_toast (GTK_WIDGET (self), message);
      return;
    }
  adw_navigation_view_pop_to_tag (ADW_NAVIGATION_VIEW (self->navigation), "edit");
}

/* --- The dialog --- */

static void
discard (gpointer owner, const char *data)
{
  adw_dialog_force_close (ADW_DIALOG (owner));
}

static void
close_attempt (KoboldShelfEditor *self)
{
  kobold_confirm (GTK_WIDGET (self), C_ ("@title:dialog", "Discard Changes?"), _ ("The changes that were not saved will be lost."), C_ ("@action:button", "Discard"), TRUE, discard, NULL);
}

static void
kobold_shelf_editor_dispose (GObject *object)
{
  KoboldShelfEditor *self = KOBOLD_SHELF_EDITOR (object);
  g_clear_pointer (&self->fields, g_ptr_array_unref);
  g_clear_pointer (&self->result_rows, g_ptr_array_unref);
  g_clear_pointer (&self->comparison_rows, g_ptr_array_unref);
  g_clear_object (&self->app);
  G_OBJECT_CLASS (kobold_shelf_editor_parent_class)->dispose (object);
}

static void
kobold_shelf_editor_class_init (KoboldShelfEditorClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = kobold_shelf_editor_dispose;
}

static void
kobold_shelf_editor_init (KoboldShelfEditor *self)
{
  self->fields = g_ptr_array_new_with_free_func (field_free);
  self->result_rows = g_ptr_array_new ();
  self->comparison_rows = g_ptr_array_new ();
}

static GtkWidget *
button_row (KoboldShelfEditor *self, const char *title, GCallback clicked)
{
  GtkWidget *row = adw_button_row_new ();
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), title);
  g_signal_connect_object (row, "activated", clicked, self, G_CONNECT_SWAPPED);
  return row;
}

static AdwNavigationPage *
navigation_page (KoboldShelfEditor *self, const char *tag, const char *title, GtkWidget *content, GtkWidget *button)
{
  GtkWidget *header = adw_header_bar_new ();
  if (button != NULL)
    adw_header_bar_pack_end (ADW_HEADER_BAR (header), button);
  GtkWidget *view = adw_toolbar_view_new ();
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), header);
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), content);
  AdwNavigationPage *page = adw_navigation_page_new_with_tag (view, title, tag);
  adw_navigation_view_add (ADW_NAVIGATION_VIEW (self->navigation), page);
  return page;
}

static void
make_edit_page (KoboldShelfEditor *self)
{
  GtkWidget *content = adw_preferences_page_new ();
  self->cover_group = kobold_group (NULL, NULL);
  self->cover_row = adw_action_row_new ();
  self->cover = kobold_cover_new (self->app, 72, 108);
  gtk_widget_set_margin_top (self->cover, 9);
  gtk_widget_set_margin_bottom (self->cover, 9);
  adw_action_row_add_prefix (ADW_ACTION_ROW (self->cover_row), self->cover);
  GtkWidget *image = gtk_button_new_with_label (C_ ("@action:button", "Image…"));
  gtk_widget_set_valign (image, GTK_ALIGN_CENTER);
  g_signal_connect_object (image, "clicked", G_CALLBACK (image_clicked), self, G_CONNECT_SWAPPED);
  adw_action_row_add_suffix (ADW_ACTION_ROW (self->cover_row), image);
  adw_preferences_group_add (ADW_PREFERENCES_GROUP (self->cover_group), self->cover_row);
  self->cover_page = adw_spin_row_new_with_range (1, 1, 1);
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (self->cover_page), _ ("Page"));
  GtkWidget *use = gtk_button_new_with_label (C_ ("@action:button", "Use Page"));
  gtk_widget_set_valign (use, GTK_ALIGN_CENTER);
  g_signal_connect_object (use, "clicked", G_CALLBACK (page_clicked), self, G_CONNECT_SWAPPED);
  adw_action_row_add_suffix (ADW_ACTION_ROW (self->cover_page), use);
  adw_preferences_group_add (ADW_PREFERENCES_GROUP (self->cover_group), self->cover_page);
  self->reset_cover = button_row (self, "", G_CALLBACK (reset_clicked));
  adw_preferences_group_add (ADW_PREFERENCES_GROUP (self->cover_group), self->reset_cover);
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (content), ADW_PREFERENCES_GROUP (self->cover_group));

  self->values = kobold_group (NULL, NULL);
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (content), ADW_PREFERENCES_GROUP (self->values));
  self->actions = kobold_group (NULL, NULL);
  adw_preferences_group_add (ADW_PREFERENCES_GROUP (self->actions), button_row (self, C_ ("@action:button", "Find Metadata…"), G_CALLBACK (find_clicked)));
  self->volumes = button_row (self, C_ ("@action:button", "Edit Every Volume…"), G_CALLBACK (volumes_clicked));
  adw_preferences_group_add (ADW_PREFERENCES_GROUP (self->actions), self->volumes);
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (content), ADW_PREFERENCES_GROUP (self->actions));

  self->save = gtk_button_new_with_label (C_ ("@action:button", "Save"));
  gtk_widget_add_css_class (self->save, "suggested-action");
  gtk_widget_set_sensitive (self->save, FALSE);
  g_signal_connect_object (self->save, "clicked", G_CALLBACK (save_clicked), self, G_CONNECT_SWAPPED);
  self->edit_page = navigation_page (self, "edit", " ", content, self->save);
}

static void
make_lookup_page (KoboldShelfEditor *self)
{
  GtkWidget *busy = adw_spinner_new ();
  gtk_widget_set_size_request (busy, 32, 32);
  gtk_widget_set_halign (busy, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (busy, GTK_ALIGN_CENTER);
  self->results = kobold_group (NULL, NULL);
  GtkWidget *page = adw_preferences_page_new ();
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (self->results));
  self->results_status = adw_status_page_new ();
  adw_status_page_set_icon_name (ADW_STATUS_PAGE (self->results_status), "system-search-symbolic");
  gtk_widget_add_css_class (self->results_status, "compact");
  self->results_stack = gtk_stack_new ();
  gtk_widget_set_vexpand (self->results_stack, TRUE);
  gtk_stack_add_named (GTK_STACK (self->results_stack), busy, "busy");
  gtk_stack_add_named (GTK_STACK (self->results_stack), page, "results");
  gtk_stack_add_named (GTK_STACK (self->results_stack), self->results_status, "status");

  self->query = gtk_search_entry_new ();
  gtk_accessible_update_property (GTK_ACCESSIBLE (self->query), GTK_ACCESSIBLE_PROPERTY_LABEL, _ ("What to look for"), -1);
  gtk_widget_set_hexpand (self->query, TRUE);
  g_signal_connect_object (self->query, "activate", G_CALLBACK (search), self, G_CONNECT_SWAPPED);
  GtkWidget *button = gtk_button_new_with_label (C_ ("@action:button", "Search"));
  g_signal_connect_object (button, "clicked", G_CALLBACK (search), self, G_CONNECT_SWAPPED);
  GtkWidget *bar = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_box_append (GTK_BOX (bar), self->query);
  gtk_box_append (GTK_BOX (bar), button);
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 9);
  gtk_widget_set_margin_start (box, 12);
  gtk_widget_set_margin_end (box, 12);
  gtk_box_append (GTK_BOX (box), bar);
  gtk_box_append (GTK_BOX (box), kobold_note (_ ("Searches Open Library and Google Books, and ComicVine for comics when its key is set. Nothing is changed until you apply fields.")));
  gtk_box_append (GTK_BOX (box), self->results_stack);
  navigation_page (self, "lookup", C_ ("@title:dialog", "Find Metadata"), box, NULL);
}

static void
make_compare_page (KoboldShelfEditor *self)
{
  GtkWidget *page = adw_preferences_page_new ();
  self->comparison = kobold_group (NULL, _ ("Only the checked fields are applied."));
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (self->comparison));
  self->to_volumes = adw_switch_row_new ();
  kobold_row_texts (self->to_volumes, C_ ("@option:check", "Also give the genres and age to every volume"), NULL);
  GtkWidget *group = kobold_group (NULL, NULL);
  adw_preferences_group_add (ADW_PREFERENCES_GROUP (group), self->to_volumes);
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group));
  self->apply = gtk_button_new_with_label (C_ ("@action:button", "Apply"));
  gtk_widget_add_css_class (self->apply, "suggested-action");
  g_signal_connect_object (self->apply, "clicked", G_CALLBACK (apply_clicked), self, G_CONNECT_SWAPPED);
  self->compare_page = navigation_page (self, "compare", C_ ("@title:dialog", "Compare"), page, self->apply);
}

static KoboldShelfEditor *
editor_new (KoboldApp *app, gboolean lookup)
{
  KoboldShelfEditor *self = g_object_new (KOBOLD_TYPE_SHELF_EDITOR, "content-width", 560, "content-height", 680, NULL);
  self->app = g_object_ref (app);
  self->start_with_lookup = lookup;
  self->navigation = adw_navigation_view_new ();
  make_edit_page (self);
  make_lookup_page (self);
  make_compare_page (self);
  GtkWidget *toasts = adw_toast_overlay_new ();
  adw_toast_overlay_set_child (ADW_TOAST_OVERLAY (toasts), self->navigation);
  adw_dialog_set_child (ADW_DIALOG (self), toasts);
  g_signal_connect (self, "close-attempt", G_CALLBACK (close_attempt), NULL);
  return self;
}

static void
editor_present (KoboldShelfEditor *self, GtkWidget *parent)
{
  kobold_watch (self->app, KOBOLD_TOPIC_EDITOR, update_editor, self);
  kobold_watch (self->app, KOBOLD_TOPIC_EDITOR_FIELDS, update_fields, self);
  kobold_watch (self->app, KOBOLD_TOPIC_LOOKUP_RESULTS, update_results, self);
  kobold_watch (self->app, KOBOLD_TOPIC_LOOKUP_COMPARISON, update_comparison, self);
  kobold_watch_events (self->app, G_CALLBACK (happened), self);
  update_editor (self);
  update_fields (self);
  if (self->start_with_lookup)
    start_lookup (self);
  adw_dialog_present (ADW_DIALOG (self), parent);
}

/* The parent holds the dialog until what it edits is known. */
static void
target_opened (gpointer owner, const char *error)
{
  g_autoptr (KoboldShelfEditor) self = g_object_steal_data (G_OBJECT (owner), "kobold-editor");
  kobold_toast_error (owner, error);
  if (error == NULL && self != NULL)
    editor_present (self, GTK_WIDGET (owner));
}

static void
hold (GtkWidget *parent, KoboldApp *app, gboolean lookup)
{
  g_object_set_data_full (G_OBJECT (parent), "kobold-editor", g_object_ref_sink (editor_new (app, lookup)), g_object_unref);
}

void
kobold_shelf_editor_open_book (GtkWidget *parent, KoboldApp *app, const char *id)
{
  hold (parent, app, FALSE);
  kobold_app_edit_book (app, id, parent, target_opened);
}

void
kobold_shelf_editor_open_series (GtkWidget *parent, KoboldApp *app, const char *id, gboolean lookup)
{
  hold (parent, app, lookup);
  kobold_app_edit_series (app, id, parent, target_opened);
}
