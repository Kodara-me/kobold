/* SPDX-License-Identifier: MIT */

#include "kobold-library.h"
#include "kobold-kobo-page.h"
#include "kobold-list.h"

struct _KoboldLibrary
{
  AdwBin parent_instance;
  KoboldApp *app;
  GListStore *rows;
  GtkWidget *kobo;
  GtkWidget *kobo_name;
  GtkWidget *kobo_state;
  gboolean kobo_shown;
  GtkWidget *search_bar;
  GtkWidget *search;
  GtkWidget *stack;
  GtkWidget *status;
  GtkWidget *list;
};

G_DEFINE_FINAL_TYPE (KoboldLibrary, kobold_library, ADW_TYPE_BIN)

static guint opened;
static guint kobo_opened;

static gboolean
is_header (KoboldRow *row)
{
  return g_str_equal (kobold_row_get_text (row, "kind"), "header");
}

static void
show_row (gpointer owner, KoboldRow *row, KoboldRowView *view)
{
  KoboldLibrary *self = owner;
  const char *title = kobold_row_get_text (row, "title");
  gboolean header = is_header (row);
  gboolean series = g_str_equal (kobold_row_get_text (row, "kind"), "series");
  gboolean followed = kobold_row_get_flag (row, "followed");
  kobold_row_view_set_texts (view, title, header ? "" : kobold_row_get_text (row, "subtitle"));
  kobold_row_view_set_heading (view, header, kobold_row_get_flag (row, "expanded"));
  kobold_row_view_set_note (view, header ? kobold_row_get_text (row, "subtitle") : "");
  kobold_row_view_set_current (view, !self->kobo_shown && kobold_row_get_flag (row, "current"));
  g_autofree char *cover = series ? g_strconcat ("series/", kobold_row_get_text (row, "id"), NULL) : NULL;
  kobold_row_view_set_cover (view, cover);
  /* A collection or a read list is followed from its own page. */
  kobold_row_view_set_icon (view, !header && !series && followed ? "object-select-symbolic" : NULL, _ ("Following"));
  if (series)
    {
      const KoboldItem *kobo = kobold_app_get_state (self->app, KOBOLD_TOPIC_KOBO);
      const char *format = followed ? C_ ("@action:button", "Stop Following %1 on %2") : C_ ("@action:button", "Follow %1 on %2");
      g_autofree char *name = kobold_format (format, title, kobold_item_text (kobo, "name"), NULL);
      gboolean can = *kobold_item_text (kobo, "serial") != '\0' && !kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_OPERATION), "busy");
      kobold_row_view_set_button (view, followed ? "starred-symbolic" : "non-starred-symbolic", name, can);
    }
  else
    kobold_row_view_set_button (view, NULL, NULL, FALSE);
}

static void
activated (gpointer owner, KoboldRow *row)
{
  KoboldLibrary *self = owner;
  if (is_header (row))
    {
      kobold_app_toggle_section (self->app, kobold_row_get_text (row, "id"));
      return;
    }
  kobold_app_open_item (self->app, kobold_row_get_text (row, "kind"), kobold_row_get_text (row, "id"));
  g_signal_emit (self, opened, 0);
}

static void
clicked (gpointer owner, KoboldRow *row)
{
  KoboldLibrary *self = owner;
  kobold_app_follow_series (self->app, kobold_row_get_text (row, "id"), !kobold_row_get_flag (row, "followed"), self, kobold_toast_error);
}

static const KoboldListHooks hooks = { .show = show_row, .activated = activated, .clicked = clicked };

static void
update_status (gpointer data)
{
  KoboldLibrary *self = data;
  if (g_list_model_get_n_items (G_LIST_MODEL (self->rows)) > 0)
    {
      gtk_stack_set_visible_child_name (GTK_STACK (self->stack), "list");
      return;
    }
  const KoboldItem *komga = kobold_app_get_state (self->app, KOBOLD_TOPIC_KOMGA);
  const char *state = kobold_item_text (komga, "state");
  gboolean loading = kobold_item_flag (kobold_app_get_state (self->app, KOBOLD_TOPIC_LIBRARY), "loading");
  gboolean searching = *gtk_editable_get_text (GTK_EDITABLE (self->search)) != '\0';
  if (loading || g_str_equal (state, "connecting"))
    {
      gtk_stack_set_visible_child_name (GTK_STACK (self->stack), "loading");
      return;
    }
  AdwStatusPage *status = ADW_STATUS_PAGE (self->status);
  adw_status_page_set_icon_name (status, searching ? "system-search-symbolic" : "folder-documents-symbolic");
  adw_status_page_set_title (status, searching ? _ ("No Results") : _ ("No series"));
  gtk_stack_set_visible_child_name (GTK_STACK (self->stack), "status");
}

static void
update_rows (gpointer data)
{
  KoboldLibrary *self = data;
  g_autoptr (KoboldList) list = kobold_app_get (self->app, KOBOLD_TOPIC_SIDEBAR);
  kobold_rows_update (self->rows, list, "id", 0);
  update_status (self);
}

static void
update_kobo (gpointer data)
{
  KoboldLibrary *self = data;
  const KoboldItem *kobo = kobold_app_get_state (self->app, KOBOLD_TOPIC_KOBO);
  if (*kobold_item_text (kobo, "serial") == '\0')
    {
      kobold_set_label (self->kobo_name, _ ("No Kobo"));
      kobold_set_label (self->kobo_state, _ ("Plug in a Kobo"));
      return;
    }
  g_autofree char *summary = kobold_kobo_summary (self->app);
  /* The page of the Kobo tells what is wrong, and mends it. */
  gboolean wrong = *kobold_item_text (kobo, "syncMessage") != '\0';
  kobold_set_label (self->kobo_name, kobold_item_text (kobo, "name"));
  kobold_set_label (self->kobo_state, wrong ? _ ("Needs attention") : summary);
}

static void
refresh (gpointer data)
{
  update_kobo (data);
  kobold_list_view_refresh (KOBOLD_LIBRARY (data)->list);
}

void
kobold_library_set_kobo_shown (KoboldLibrary *self, gboolean shown)
{
  if (self->kobo_shown == shown)
    return;
  self->kobo_shown = shown;
  if (shown)
    gtk_widget_add_css_class (self->kobo, "current");
  else
    gtk_widget_remove_css_class (self->kobo, "current");
  kobold_list_view_refresh (self->list);
}

static void
kobo_clicked (KoboldLibrary *self)
{
  g_signal_emit (self, kobo_opened, 0);
}

static void
search_changed (KoboldLibrary *self)
{
  kobold_app_search (self->app, gtk_editable_get_text (GTK_EDITABLE (self->search)));
}

void
kobold_library_focus_search (KoboldLibrary *self)
{
  gtk_search_bar_set_search_mode (GTK_SEARCH_BAR (self->search_bar), TRUE);
  gtk_widget_grab_focus (self->search);
}

void
kobold_library_bind_search (KoboldLibrary *self, GtkWidget *toggle)
{
  g_object_bind_property (self->search_bar, "search-mode-enabled", toggle, "active", G_BINDING_BIDIRECTIONAL | G_BINDING_SYNC_CREATE);
}

static void
kobold_library_dispose (GObject *object)
{
  KoboldLibrary *self = KOBOLD_LIBRARY (object);
  /* The rows go first: they use this object. */
  adw_bin_set_child (ADW_BIN (self), NULL);
  g_clear_object (&self->rows);
  g_clear_object (&self->app);
  G_OBJECT_CLASS (kobold_library_parent_class)->dispose (object);
}

static void
kobold_library_class_init (KoboldLibraryClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = kobold_library_dispose;
  kobo_opened = g_signal_new ("kobo-opened", KOBOLD_TYPE_LIBRARY, G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 0);
  opened = g_signal_new ("opened", KOBOLD_TYPE_LIBRARY, G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void
kobold_library_init (KoboldLibrary *self)
{
}

static GtkWidget *
make_line (const char *style)
{
  GtkWidget *label = gtk_label_new (NULL);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_label_set_ellipsize (GTK_LABEL (label), PANGO_ELLIPSIZE_END);
  gtk_widget_add_css_class (label, style);
  return label;
}

/* The Kobo comes before the library: it is a place to go to, as a series is. */
static GtkWidget *
make_kobo (KoboldLibrary *self)
{
  self->kobo_name = make_line ("heading");
  self->kobo_state = make_line ("caption");
  gtk_widget_add_css_class (self->kobo_state, "dimmed");
  GtkWidget *texts = gtk_box_new (GTK_ORIENTATION_VERTICAL, 2);
  gtk_box_append (GTK_BOX (texts), self->kobo_name);
  gtk_box_append (GTK_BOX (texts), self->kobo_state);
  GtkWidget *icon = gtk_image_new_from_icon_name ("tablet-symbolic");
  gtk_image_set_pixel_size (GTK_IMAGE (icon), 24);
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_box_append (GTK_BOX (box), icon);
  gtk_box_append (GTK_BOX (box), texts);
  self->kobo = gtk_button_new ();
  gtk_button_set_child (GTK_BUTTON (self->kobo), box);
  gtk_widget_set_name (self->kobo, "kobo");
  gtk_widget_add_css_class (self->kobo, "flat");
  gtk_widget_add_css_class (self->kobo, "kobold-kobo");
  g_signal_connect_object (self->kobo, "clicked", G_CALLBACK (kobo_clicked), self, G_CONNECT_SWAPPED);
  return self->kobo;
}

GtkWidget *
kobold_library_new (KoboldApp *app)
{
  KoboldLibrary *self = g_object_new (KOBOLD_TYPE_LIBRARY, NULL);
  self->app = g_object_ref (app);
  self->rows = g_list_store_new (KOBOLD_TYPE_ROW);

  self->search = gtk_search_entry_new ();
  gtk_search_entry_set_placeholder_text (GTK_SEARCH_ENTRY (self->search), _ ("Search series"));
  gtk_accessible_update_property (GTK_ACCESSIBLE (self->search), GTK_ACCESSIBLE_PROPERTY_LABEL, _ ("Search series"), -1);
  gtk_widget_set_hexpand (self->search, TRUE);
  self->search_bar = gtk_search_bar_new ();
  gtk_search_bar_set_child (GTK_SEARCH_BAR (self->search_bar), self->search);
  gtk_search_bar_connect_entry (GTK_SEARCH_BAR (self->search_bar), GTK_EDITABLE (self->search));
  g_signal_connect_object (self->search, "search-changed", G_CALLBACK (search_changed), self, G_CONNECT_SWAPPED);

  self->list = kobold_list_view_new (app, G_LIST_MODEL (self->rows), &hooks, self, 42);
  gtk_accessible_update_property (GTK_ACCESSIBLE (self->list), GTK_ACCESSIBLE_PROPERTY_LABEL, _ ("Library"), -1);
  GtkWidget *scrolled = gtk_scrolled_window_new ();
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scrolled), self->list);

  GtkWidget *spinner = adw_spinner_new ();
  gtk_widget_set_size_request (spinner, 32, 32);
  gtk_widget_set_halign (spinner, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (spinner, GTK_ALIGN_CENTER);
  gtk_accessible_update_property (GTK_ACCESSIBLE (spinner), GTK_ACCESSIBLE_PROPERTY_LABEL, _ ("Loading the library…"), -1);
  self->status = adw_status_page_new ();
  gtk_widget_add_css_class (self->status, "compact");
  self->stack = gtk_stack_new ();
  gtk_widget_set_vexpand (self->stack, TRUE);
  gtk_stack_add_named (GTK_STACK (self->stack), spinner, "loading");
  gtk_stack_add_named (GTK_STACK (self->stack), scrolled, "list");
  gtk_stack_add_named (GTK_STACK (self->stack), self->status, "status");

  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_box_append (GTK_BOX (box), self->search_bar);
  gtk_box_append (GTK_BOX (box), make_kobo (self));
  gtk_box_append (GTK_BOX (box), self->stack);
  adw_bin_set_child (ADW_BIN (self), box);

  kobold_watch (app, KOBOLD_TOPIC_SIDEBAR, update_rows, self);
  kobold_watch (app, KOBOLD_TOPIC_LIBRARY, update_status, self);
  kobold_watch (app, KOBOLD_TOPIC_KOMGA, update_status, self);
  /* What the star of a series says and allows. */
  kobold_watch (app, KOBOLD_TOPIC_KOBO, refresh, self);
  kobold_watch (app, KOBOLD_TOPIC_OPERATION, refresh, self);
  kobold_watch (app, KOBOLD_TOPIC_SELECTION, update_kobo, self);
  update_kobo (self);
  update_rows (self);
  return GTK_WIDGET (self);
}
