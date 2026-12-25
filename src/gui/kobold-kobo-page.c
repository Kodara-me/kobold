/* SPDX-License-Identifier: MIT */

#include "kobold-kobo-page.h"
#include "kobold-list.h"

typedef enum
{
  SECTION_GROUPS,
  SECTION_BOOKS,
  SECTION_FILES,
  SECTION_KEPT,
  N_SECTIONS
} Section;

struct _KoboldKoboPage
{
  AdwBin parent_instance;
  KoboldApp *app;
  GtkWidget *header;
  GtkWidget *name;
  GtkWidget *kobos;
  GtkStringList *names;
  GPtrArray *serials;
  GtkWidget *state;
  GtkWidget *mount;
  GtkWidget *mount_unknown;
  GtkWidget *eject;
  GtkWidget *banner;
  GtkWidget *hidden;
  GtkWidget *error;
  GtkWidget *add;
  GListStore *sections[N_SECTIONS];
  GtkWidget *stack;
  GtkWidget *list;
  gboolean updating;
};

G_DEFINE_FINAL_TYPE (KoboldKoboPage, kobold_kobo_page, ADW_TYPE_BIN)

static guint opened;

static const KoboldItem *
kobo (KoboldKoboPage *self)
{
  return kobold_app_get_state (self->app, KOBOLD_TOPIC_KOBO);
}

/* --- What is selected --- */

static const char *
section_title (gpointer owner, int section)
{
  switch ((Section) section)
    {
    case SECTION_GROUPS:
      return C_ ("@title:group", "Followed");
    case SECTION_BOOKS:
      return C_ ("@title:group", "Books");
    case SECTION_FILES:
      return C_ ("@title:group", "Local Files");
    case SECTION_KEPT:
      return C_ ("@title:group", "Kept on the Kobo");
    case N_SECTIONS:
      break;
    }
  return "";
}

static void
show_row (gpointer owner, KoboldRow *row, KoboldRowView *view)
{
  KoboldKoboPage *self = owner;
  gboolean idle = !kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_OPERATION), "busy");
  const char *remove = C_ ("@action:button", "Remove from Selection");
  g_autofree char *cover = NULL;
  switch ((Section) kobold_row_get_section (row))
    {
    case SECTION_GROUPS:
      {
        const char *volumes = kobold_row_get_text (row, "volumes");
        gint64 count = kobold_item_number (kobold_row_get_item (row), "count");
        g_autoptr (GStrvBuilder) parts = g_strv_builder_new ();
        g_strv_builder_add (parts, kobold_row_get_text (row, "kindLabel"));
        if (*volumes != '\0')
          g_strv_builder_take (parts, kobold_format (_ ("volumes %1"), volumes, NULL));
        if (count >= 0)
          {
            g_autofree char *number = g_strdup_printf ("%" G_GINT64_FORMAT, count);
            g_strv_builder_take (parts, kobold_format (ngettext ("1 book", "%1 books", (gulong) count), number, NULL));
          }
        g_auto (GStrv) texts = g_strv_builder_end (parts);
        g_autofree char *details = g_strjoinv (" · ", texts);
        kobold_row_view_set_texts (view, kobold_row_get_text (row, "name"), details);
        if (g_str_equal (kobold_row_get_text (row, "kind"), "series"))
          cover = g_strconcat ("series/", kobold_row_get_text (row, "id"), NULL);
        remove = C_ ("@action:button", "Stop Following");
        break;
      }
    case SECTION_BOOKS:
      kobold_row_view_set_texts (view, kobold_row_get_text (row, "title"), kobold_row_get_text (row, "format"));
      cover = g_strconcat ("book/", kobold_row_get_text (row, "id"), NULL);
      break;
    case SECTION_FILES:
      kobold_row_view_set_texts (view, kobold_row_get_text (row, "name"), kobold_row_get_flag (row, "missing") ? _ ("Missing on the computer") : kobold_row_get_text (row, "path"));
      break;
    case SECTION_KEPT:
      kobold_row_view_set_texts (view, kobold_row_get_text (row, "label"), kobold_row_get_text (row, "reason"));
      remove = C_ ("@action:button", "Remove Now");
      break;
    case N_SECTIONS:
      break;
    }
  kobold_row_view_set_cover (view, cover);
  kobold_row_view_set_button (view, kobold_row_get_section (row) == SECTION_KEPT ? "user-trash-symbolic" : "list-remove-symbolic", remove, idle);
}

static void
activated (gpointer owner, KoboldRow *row)
{
  KoboldKoboPage *self = owner;
  if (kobold_row_get_section (row) != SECTION_GROUPS)
    return;
  kobold_app_open_item (self->app, kobold_row_get_text (row, "kind"), kobold_row_get_text (row, "id"));
  g_signal_emit (self, opened, 0);
}

static void
remove_kept (gpointer owner, const char *id)
{
  kobold_app_remove_kept_book (KOBOLD_KOBO_PAGE (owner)->app, id, owner, kobold_toast_error);
}

static void
clicked (gpointer owner, KoboldRow *row)
{
  KoboldKoboPage *self = owner;
  switch ((Section) kobold_row_get_section (row))
    {
    case SECTION_GROUPS:
      kobold_app_remove_selected (self->app, kobold_row_get_text (row, "kind"), kobold_row_get_text (row, "id"), self, kobold_toast_error);
      break;
    case SECTION_BOOKS:
      kobold_app_remove_selected (self->app, "book", kobold_row_get_text (row, "id"), self, kobold_toast_error);
      break;
    case SECTION_FILES:
      kobold_app_remove_local_file (self->app, kobold_row_get_text (row, "path"), self, kobold_toast_error);
      break;
    case SECTION_KEPT:
      {
        g_autofree char *body = kobold_format (_ ("%1 will be deleted from the Kobo now."), kobold_row_get_text (row, "label"), NULL);
        kobold_confirm (GTK_WIDGET (self), C_ ("@title:dialog", "Remove from the Kobo?"), body, C_ ("@action:button", "Remove"), TRUE, remove_kept, kobold_row_get_text (row, "bookId"));
        break;
      }
    case N_SECTIONS:
      break;
    }
}

static const KoboldListHooks hooks = { .show = show_row, .activated = activated, .clicked = clicked, .section_title = section_title };

static void
update_stack (KoboldKoboPage *self)
{
  guint rows = 0;
  for (int i = 0; i < N_SECTIONS; i++)
    rows += g_list_model_get_n_items (G_LIST_MODEL (self->sections[i]));
  gtk_stack_set_visible_child_name (GTK_STACK (self->stack), rows > 0 ? "list" : *kobold_item_text (kobo (self), "serial") == '\0' ? "none" : "empty");
}

static void
update_section (KoboldKoboPage *self, Section section, KoboldTopic topic, const char *key)
{
  g_autoptr (KoboldList) list = kobold_app_get (self->app, topic);
  kobold_rows_update (self->sections[section], list, key, section);
  update_stack (self);
}

static void
update_groups (gpointer data)
{
  update_section (data, SECTION_GROUPS, KOBOLD_TOPIC_SELECTION_GROUPS, "id");
}

static void
update_books (gpointer data)
{
  update_section (data, SECTION_BOOKS, KOBOLD_TOPIC_SELECTION_BOOKS, "id");
}

static void
update_files (gpointer data)
{
  update_section (data, SECTION_FILES, KOBOLD_TOPIC_LOCAL_FILES, "path");
}

static void
update_kept (gpointer data)
{
  update_section (data, SECTION_KEPT, KOBOLD_TOPIC_KEPT_BOOKS, "bookId");
}

static void
update_selection (gpointer data)
{
  KoboldKoboPage *self = data;
  const KoboldItem *selection = kobold_app_get_state (self->app, KOBOLD_TOPIC_SELECTION);
  gint64 hidden = kobold_item_number (selection, "hidden");
  g_autofree char *hidden_number = g_strdup_printf ("%" G_GINT64_FORMAT, hidden);
  g_autofree char *summary = kobold_kobo_summary (self->app);
  g_autofree char *hidden_text = kobold_format (ngettext ("1 item hidden", "%1 items hidden", (gulong) hidden), hidden_number, NULL);
  gboolean known = *kobold_item_text (kobo (self), "serial") != '\0';
  kobold_set_label (self->state, summary);
  kobold_set_optional_label (self->hidden, hidden > 0 ? hidden_text : "");
  /* Without a Kobo, the empty list already says what to do. */
  kobold_set_optional_label (self->error, known ? kobold_item_text (selection, "error") : "");
}

/* --- The Kobo --- */

char *
kobold_kobo_summary (KoboldApp *app)
{
  const KoboldItem *item = kobold_app_get_state (app, KOBOLD_TOPIC_KOBO);
  const char *state = kobold_item_flag (item, "connected") ? _ ("Connected") : kobold_item_flag (item, "mountable") ? _ ("Plugged in, not mounted") : _ ("Not connected");
  gint64 count = kobold_item_number (kobold_app_get_state (app, KOBOLD_TOPIC_SELECTION), "count");
  g_autofree char *number = g_strdup_printf ("%" G_GINT64_FORMAT, count);
  g_autofree char *books = kobold_format (ngettext ("1 book", "%1 books", (gulong) count), number, NULL);
  return g_strjoin (" · ", state, books, NULL);
}

static void
update_kobo (gpointer data)
{
  KoboldKoboPage *self = data;
  const KoboldItem *item = kobo (self);
  const char *serial = kobold_item_text (item, "serial");
  gboolean connected = kobold_item_flag (item, "connected");
  gboolean mountable = kobold_item_flag (item, "mountable");
  gboolean idle = !kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_OPERATION), "busy");
  gtk_widget_set_visible (self->header, *serial != '\0');
  kobold_set_label (self->name, kobold_item_text (item, "name"));
  gtk_widget_set_visible (self->mount, mountable);
  gtk_widget_set_visible (self->mount_unknown, kobold_item_number (item, "unknownUnmounted") > 0);
  gtk_widget_set_sensitive (self->mount_unknown, idle);
  gtk_widget_set_visible (self->eject, connected);
  gtk_widget_set_sensitive (self->mount, idle);
  gtk_widget_set_sensitive (self->add, *serial != '\0');

  self->updating = TRUE;
  guint position = 0;
  if (g_ptr_array_find_with_equal_func (self->serials, serial, g_str_equal, &position))
    gtk_drop_down_set_selected (GTK_DROP_DOWN (self->kobos), position);
  self->updating = FALSE;
  gtk_widget_set_sensitive (self->kobos, idle);
  /* There is something to choose with several Kobos only. */
  gtk_widget_set_visible (self->kobos, self->serials->len > 1);
  gtk_widget_set_visible (self->name, self->serials->len <= 1);

  const char *message = kobold_item_text (item, "syncMessage");
  gboolean reinstall = g_str_equal (kobold_item_text (item, "syncFix"), "reinstall");
  adw_banner_set_title (ADW_BANNER (self->banner), message);
  adw_banner_set_button_label (ADW_BANNER (self->banner), !connected || kobold_item_flag (item, "syncBusy") ? NULL
                                                          : reinstall                                          ? C_ ("@action:button", "Reinstall")
                                                                                                               : C_ ("@action:button", "Change Key…"));
  adw_banner_set_revealed (ADW_BANNER (self->banner), *message != '\0');
  update_selection (self);
  update_stack (self);
}

static void
update_kobos (gpointer data)
{
  KoboldKoboPage *self = data;
  g_autoptr (KoboldList) list = kobold_app_get (self->app, KOBOLD_TOPIC_KOBOS);
  self->updating = TRUE;
  g_autoptr (GStrvBuilder) names = g_strv_builder_new ();
  g_ptr_array_set_size (self->serials, 0);
  for (guint i = 0; i < kobold_list_size (list); i++)
    {
      const KoboldItem *item = kobold_list_get (list, i);
      g_ptr_array_add (self->serials, g_strdup (kobold_item_text (item, "serial")));
      g_strv_builder_add (names, kobold_item_text (item, "name"));
    }
  g_auto (GStrv) texts = g_strv_builder_end (names);
  gtk_string_list_splice (self->names, 0, g_list_model_get_n_items (G_LIST_MODEL (self->names)), (const char *const *) texts);
  self->updating = FALSE;
  update_kobo (self);
}

static void
update_operation (gpointer data)
{
  update_kobo (data);
  kobold_list_view_refresh (KOBOLD_KOBO_PAGE (data)->list);
}

static void
kobo_chosen (KoboldKoboPage *self)
{
  guint position = gtk_drop_down_get_selected (GTK_DROP_DOWN (self->kobos));
  if (!self->updating && position < self->serials->len)
    kobold_app_set_current_kobo (self->app, g_ptr_array_index (self->serials, position));
}

static void
mount_clicked (KoboldKoboPage *self)
{
  const KoboldItem *item = kobo (self);
  kobold_app_mount_kobo (self->app, kobold_item_flag (item, "mountable") ? kobold_item_text (item, "serial") : "");
}

static void
banner_clicked (KoboldKoboPage *self)
{
  const KoboldItem *item = kobo (self);
  kobold_app_run_kobo_sync (self->app, kobold_item_text (item, "serial"), kobold_item_text (item, "syncFix"));
}

/* --- Local files --- */

static void
files_chosen (GObject *source, GAsyncResult *result, gpointer data)
{
  g_autoptr (KoboldKoboPage) self = data;
  g_autoptr (GListModel) files = gtk_file_dialog_open_multiple_finish (GTK_FILE_DIALOG (source), result, NULL);
  if (files == NULL || self->app == NULL)
    return;
  g_autoptr (GStrvBuilder) paths = g_strv_builder_new ();
  for (guint i = 0; i < g_list_model_get_n_items (files); i++)
    {
      g_autoptr (GFile) file = g_list_model_get_item (files, i);
      g_autofree char *path = g_file_get_path (file);
      if (path != NULL)
        g_strv_builder_add (paths, path);
    }
  g_auto (GStrv) list = g_strv_builder_end (paths);
  if (*list != NULL)
    kobold_app_add_local_files (self->app, (const char *const *) list, self, kobold_toast_error);
}

static void
add_clicked (KoboldKoboPage *self)
{
  g_autoptr (GtkFileDialog) dialog = gtk_file_dialog_new ();
  gtk_file_dialog_set_title (dialog, C_ ("@title:window", "Add Files to the Selection"));
  g_autoptr (GtkFileFilter) filter = gtk_file_filter_new ();
  gtk_file_filter_set_name (filter, _ ("Books (EPUB, PDF, CBZ, CBR)"));
  const char *const suffixes[] = { "epub", "pdf", "cbz", "cbr" };
  for (guint i = 0; i < G_N_ELEMENTS (suffixes); i++)
    gtk_file_filter_add_suffix (filter, suffixes[i]);
  gtk_file_dialog_set_default_filter (dialog, filter);
  gtk_file_dialog_open_multiple (dialog, GTK_WINDOW (gtk_widget_get_root (GTK_WIDGET (self))), NULL, files_chosen, g_object_ref (self));
}

/* --- The widget --- */

static void
kobold_kobo_page_dispose (GObject *object)
{
  KoboldKoboPage *self = KOBOLD_KOBO_PAGE (object);
  adw_bin_set_child (ADW_BIN (self), NULL);
  for (int i = 0; i < N_SECTIONS; i++)
    g_clear_object (&self->sections[i]);
  g_clear_pointer (&self->serials, g_ptr_array_unref);
  g_clear_object (&self->app);
  G_OBJECT_CLASS (kobold_kobo_page_parent_class)->dispose (object);
}

static void
kobold_kobo_page_class_init (KoboldKoboPageClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = kobold_kobo_page_dispose;
  opened = g_signal_new ("opened", KOBOLD_TYPE_KOBO_PAGE, G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void
kobold_kobo_page_init (KoboldKoboPage *self)
{
}

static GtkWidget *
status_page (const char *icon, const char *title, const char *description)
{
  GtkWidget *page = adw_status_page_new ();
  adw_status_page_set_icon_name (ADW_STATUS_PAGE (page), icon);
  adw_status_page_set_title (ADW_STATUS_PAGE (page), title);
  adw_status_page_set_description (ADW_STATUS_PAGE (page), description);
  return page;
}

GtkWidget *
kobold_kobo_page_new (KoboldApp *app)
{
  KoboldKoboPage *self = g_object_new (KOBOLD_TYPE_KOBO_PAGE, NULL);
  self->app = g_object_ref (app);
  self->serials = g_ptr_array_new_with_free_func (g_free);

  self->names = gtk_string_list_new (NULL);
  self->kobos = gtk_drop_down_new (G_LIST_MODEL (self->names), NULL);
  gtk_widget_set_halign (self->kobos, GTK_ALIGN_START);
  gtk_widget_set_tooltip_text (self->kobos, _ ("The Kobo whose selection is shown and synced"));
  gtk_accessible_update_property (GTK_ACCESSIBLE (self->kobos), GTK_ACCESSIBLE_PROPERTY_LABEL, _ ("Current Kobo"), -1);
  g_signal_connect_object (self->kobos, "notify::selected", G_CALLBACK (kobo_chosen), self, G_CONNECT_SWAPPED);
  self->name = gtk_label_new (NULL);
  gtk_label_set_xalign (GTK_LABEL (self->name), 0);
  gtk_label_set_wrap (GTK_LABEL (self->name), TRUE);
  gtk_label_set_wrap_mode (GTK_LABEL (self->name), PANGO_WRAP_WORD_CHAR);
  gtk_widget_add_css_class (self->name, "title-2");

  self->state = kobold_note ("");
  self->hidden = kobold_note ("");
  self->error = kobold_note ("");
  gtk_widget_remove_css_class (self->error, "dimmed");
  gtk_widget_add_css_class (self->error, "error");
  GtkWidget *texts = gtk_box_new (GTK_ORIENTATION_VERTICAL, 3);
  gtk_widget_set_hexpand (texts, TRUE);
  gtk_widget_set_valign (texts, GTK_ALIGN_CENTER);
  GtkWidget *const lines[] = { self->name, self->kobos, self->state, self->hidden, self->error };
  for (guint i = 0; i < G_N_ELEMENTS (lines); i++)
    gtk_box_append (GTK_BOX (texts), lines[i]);

  self->mount = gtk_button_new_with_label (C_ ("@action:button", "Mount"));
  gtk_widget_set_valign (self->mount, GTK_ALIGN_CENTER);
  g_signal_connect_object (self->mount, "clicked", G_CALLBACK (mount_clicked), self, G_CONNECT_SWAPPED);
  self->add = kobold_icon_button ("list-add-symbolic", C_ ("@action:button", "Add Files…"));
  g_signal_connect_object (self->add, "clicked", G_CALLBACK (add_clicked), self, G_CONNECT_SWAPPED);
  self->eject = kobold_icon_button ("media-eject-symbolic", C_ ("@action:button", "Eject"));
  gtk_widget_set_tooltip_text (self->eject, _ ("Unmount and power off the Kobo, so that it indexes its books"));
  gtk_actionable_set_action_name (GTK_ACTIONABLE (self->eject), "win.eject");
  GtkWidget *top = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_set_margin_start (top, 12);
  gtk_widget_set_margin_end (top, 12);
  gtk_widget_set_margin_top (top, 6);
  gtk_widget_set_margin_bottom (top, 6);
  gtk_box_append (GTK_BOX (top), texts);
  gtk_box_append (GTK_BOX (top), self->mount);
  gtk_box_append (GTK_BOX (top), self->add);
  gtk_box_append (GTK_BOX (top), self->eject);
  self->header = kobold_clamp (top);

  GListStore *models = g_list_store_new (G_TYPE_LIST_MODEL);
  for (int i = 0; i < N_SECTIONS; i++)
    {
      self->sections[i] = g_list_store_new (KOBOLD_TYPE_ROW);
      g_list_store_append (models, self->sections[i]);
    }
  g_autoptr (GtkFlattenListModel) rows = gtk_flatten_list_model_new (G_LIST_MODEL (models));
  self->list = kobold_list_view_new (app, G_LIST_MODEL (rows), &hooks, self, 42);
  gtk_accessible_update_property (GTK_ACCESSIBLE (self->list), GTK_ACCESSIBLE_PROPERTY_LABEL, _ ("Selection"), -1);
  GtkWidget *scrolled = gtk_scrolled_window_new ();
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scrolled), kobold_clamp (self->list));
  self->stack = gtk_stack_new ();
  gtk_widget_set_vexpand (self->stack, TRUE);
  gtk_stack_add_named (GTK_STACK (self->stack), scrolled, "list");
  GtkWidget *none = status_page ("tablet-symbolic", _ ("No Kobo"), _ ("Plug in a Kobo to start."));
  self->mount_unknown = gtk_button_new_with_label (C_ ("@action:button", "Mount"));
  g_signal_connect_object (self->mount_unknown, "clicked", G_CALLBACK (mount_clicked), self, G_CONNECT_SWAPPED);
  GtkWidget *look = gtk_button_new_with_label (C_ ("@action:button", "Look for Kobos"));
  gtk_actionable_set_action_name (GTK_ACTIONABLE (look), "win.reload-kobos");
  GtkWidget *buttons = gtk_box_new (GTK_ORIENTATION_VERTICAL, 12);
  gtk_widget_set_halign (buttons, GTK_ALIGN_CENTER);
  gtk_widget_add_css_class (self->mount_unknown, "pill");
  gtk_widget_add_css_class (look, "pill");
  gtk_box_append (GTK_BOX (buttons), self->mount_unknown);
  gtk_box_append (GTK_BOX (buttons), look);
  adw_status_page_set_child (ADW_STATUS_PAGE (none), buttons);
  gtk_stack_add_named (GTK_STACK (self->stack), none, "none");
  gtk_stack_add_named (GTK_STACK (self->stack), status_page ("folder-documents-symbolic", _ ("Nothing selected yet"), _ ("Open a series in the library, then follow it or check its books.")), "empty");

  self->banner = adw_banner_new ("");
  adw_banner_set_use_markup (ADW_BANNER (self->banner), FALSE);
  g_signal_connect_object (self->banner, "button-clicked", G_CALLBACK (banner_clicked), self, G_CONNECT_SWAPPED);
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_box_append (GTK_BOX (box), self->banner);
  gtk_box_append (GTK_BOX (box), self->header);
  gtk_box_append (GTK_BOX (box), self->stack);
  adw_bin_set_child (ADW_BIN (self), box);

  kobold_watch (app, KOBOLD_TOPIC_KOBOS, update_kobos, self);
  kobold_watch (app, KOBOLD_TOPIC_KOBO, update_kobo, self);
  kobold_watch (app, KOBOLD_TOPIC_OPERATION, update_operation, self);
  kobold_watch (app, KOBOLD_TOPIC_SELECTION, update_selection, self);
  kobold_watch (app, KOBOLD_TOPIC_SELECTION_GROUPS, update_groups, self);
  kobold_watch (app, KOBOLD_TOPIC_SELECTION_BOOKS, update_books, self);
  kobold_watch (app, KOBOLD_TOPIC_LOCAL_FILES, update_files, self);
  kobold_watch (app, KOBOLD_TOPIC_KEPT_BOOKS, update_kept, self);
  update_groups (self);
  update_books (self);
  update_files (self);
  update_kept (self);
  update_kobos (self);
  return GTK_WIDGET (self);
}
