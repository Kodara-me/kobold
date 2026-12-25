/* SPDX-License-Identifier: MIT */

#include "kobold-list.h"
#include "kobold-cover.h"

/* --- Rows --- */

struct _KoboldRow
{
  GObject parent_instance;
  KoboldItem *item;
  int section;
};

G_DEFINE_FINAL_TYPE (KoboldRow, kobold_row, G_TYPE_OBJECT)

static guint row_changed;

static void
kobold_row_finalize (GObject *object)
{
  g_clear_pointer (&KOBOLD_ROW (object)->item, kobold_item_unref);
  G_OBJECT_CLASS (kobold_row_parent_class)->finalize (object);
}

static void
kobold_row_class_init (KoboldRowClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = kobold_row_finalize;
  row_changed = g_signal_new ("changed", KOBOLD_TYPE_ROW, G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void
kobold_row_init (KoboldRow *self)
{
}

static KoboldRow *
row_new (const KoboldItem *item, int section)
{
  KoboldRow *self = g_object_new (KOBOLD_TYPE_ROW, NULL);
  self->item = kobold_item_ref (item);
  self->section = section;
  return self;
}

static void
row_set_item (KoboldRow *self, const KoboldItem *item)
{
  if (self->item == item)
    return;
  kobold_item_unref (self->item);
  self->item = kobold_item_ref (item);
  g_signal_emit (self, row_changed, 0);
}

const KoboldItem *
kobold_row_get_item (KoboldRow *self)
{
  return self->item;
}

const char *
kobold_row_get_text (KoboldRow *self, const char *name)
{
  return kobold_item_text (self->item, name);
}

gboolean
kobold_row_get_flag (KoboldRow *self, const char *name)
{
  return kobold_item_flag (self->item, name);
}

int
kobold_row_get_section (KoboldRow *self)
{
  return self->section;
}

/* Whether the row at that place shows the item, maybe with other values. */
static gboolean
is_same (GListStore *store, guint position, const KoboldItem *item, const char *key)
{
  g_autoptr (KoboldRow) row = g_list_model_get_item (G_LIST_MODEL (store), position);
  return row->item == item || g_str_equal (kobold_item_text (row->item, key), kobold_item_text (item, key));
}

static void
renew (GListStore *store, guint position, const KoboldItem *item)
{
  g_autoptr (KoboldRow) row = g_list_model_get_item (G_LIST_MODEL (store), position);
  row_set_item (row, item);
}

void
kobold_rows_update (GListStore *store, KoboldList *list, const char *key, int section)
{
  guint former = g_list_model_get_n_items (G_LIST_MODEL (store));
  guint size = kobold_list_size (list);
  guint start = 0;
  while (start < former && start < size && is_same (store, start, kobold_list_get (list, start), key))
    start++;
  guint end = 0;
  while (end < former - start && end < size - start && is_same (store, former - 1 - end, kobold_list_get (list, size - 1 - end), key))
    end++;

  guint added = size - start - end;
  if (former != start + end || added > 0)
    {
      g_autoptr (GPtrArray) rows = g_ptr_array_new_full (added, g_object_unref);
      for (guint i = 0; i < added; i++)
        g_ptr_array_add (rows, row_new (kobold_list_get (list, start + i), section));
      g_list_store_splice (store, start, former - start - end, rows->pdata, added);
    }
  for (guint i = 0; i < start; i++)
    renew (store, i, kobold_list_get (list, i));
  for (guint i = size - end; i < size; i++)
    renew (store, i, kobold_list_get (list, i));
}

/* --- What a row looks like --- */

typedef struct
{
  KoboldApp *app;
  const KoboldListHooks *hooks;
  gpointer owner; /* Holds the list, and lives longer than it. */
  int cover_height;
} ListData;

struct _KoboldRowView
{
  GtkBox parent_instance;
  GtkWidget *arrow;
  GtkWidget *check;
  GtkWidget *cover;
  GtkWidget *texts;
  GtkWidget *title;
  GtkWidget *subtitle;
  GtkWidget *note;
  GtkWidget *icon;
  GtkWidget *button;

  ListData *data;
  GtkListItem *list_item;
  KoboldRow *row;
  gulong changed;
  gboolean updating;
  gboolean checked;
};

G_DEFINE_FINAL_TYPE (KoboldRowView, kobold_row_view, GTK_TYPE_BOX)

static void
check_toggled (KoboldRowView *self)
{
  if (self->updating || self->row == NULL)
    return;
  gboolean wanted = gtk_check_button_get_active (GTK_CHECK_BUTTON (self->check));
  /* Shows what is, not what was asked for: the answer changes the row. */
  self->updating = TRUE;
  gtk_check_button_set_active (GTK_CHECK_BUTTON (self->check), self->checked);
  self->updating = FALSE;
  if (self->data->hooks->toggled != NULL)
    self->data->hooks->toggled (self->data->owner, self->row, wanted);
}

static void
button_clicked (KoboldRowView *self)
{
  if (self->row != NULL && self->data->hooks->clicked != NULL)
    self->data->hooks->clicked (self->data->owner, self->row);
}

static GtkWidget *
text_label (const char *css_class)
{
  GtkWidget *label = gtk_label_new (NULL);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_label_set_ellipsize (GTK_LABEL (label), PANGO_ELLIPSIZE_END);
  if (css_class != NULL)
    {
      gtk_widget_add_css_class (label, css_class);
      gtk_widget_add_css_class (label, "dimmed");
    }
  return label;
}

static void
kobold_row_view_dispose (GObject *object)
{
  KoboldRowView *self = KOBOLD_ROW_VIEW (object);
  if (self->row != NULL)
    g_clear_signal_handler (&self->changed, self->row);
  g_clear_object (&self->row);
  G_OBJECT_CLASS (kobold_row_view_parent_class)->dispose (object);
}

static void
kobold_row_view_class_init (KoboldRowViewClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = kobold_row_view_dispose;
}

static void
kobold_row_view_init (KoboldRowView *self)
{
  gtk_box_set_spacing (GTK_BOX (self), 9);
  gtk_widget_add_css_class (GTK_WIDGET (self), "kobold-row");
  self->arrow = gtk_image_new ();
  self->check = gtk_check_button_new ();
  gtk_widget_set_valign (self->check, GTK_ALIGN_CENTER);
  g_signal_connect_swapped (self->check, "toggled", G_CALLBACK (check_toggled), self);
  self->title = text_label (NULL);
  self->subtitle = text_label ("caption");
  self->texts = gtk_box_new (GTK_ORIENTATION_VERTICAL, 2);
  gtk_widget_set_hexpand (self->texts, TRUE);
  gtk_widget_set_valign (self->texts, GTK_ALIGN_CENTER);
  gtk_box_append (GTK_BOX (self->texts), self->title);
  gtk_box_append (GTK_BOX (self->texts), self->subtitle);
  self->note = text_label ("caption");
  self->icon = gtk_image_new ();
  self->button = kobold_icon_button ("list-remove-symbolic", "");
  g_signal_connect_swapped (self->button, "clicked", G_CALLBACK (button_clicked), self);
  GtkWidget *children[] = { self->arrow, self->check, self->texts, self->note, self->icon, self->button };
  for (guint i = 0; i < G_N_ELEMENTS (children); i++)
    gtk_box_append (GTK_BOX (self), children[i]);
}

void
kobold_row_view_set_texts (KoboldRowView *self, const char *title, const char *subtitle)
{
  kobold_set_label (self->title, title);
  kobold_set_optional_label (self->subtitle, subtitle);
  /* A title cut short is read in full in the tooltip. */
  gtk_widget_set_tooltip_text (self->title, title);
  g_autofree char *name = *subtitle != '\0' ? g_strdup_printf ("%s, %s", title, subtitle) : g_strdup (title);
  if (self->list_item != NULL)
    gtk_list_item_set_accessible_label (self->list_item, name);
  gtk_accessible_update_property (GTK_ACCESSIBLE (self->check), GTK_ACCESSIBLE_PROPERTY_LABEL, title, -1);
}

void
kobold_row_view_set_heading (KoboldRowView *self, gboolean heading, gboolean expanded)
{
  gtk_widget_set_visible (self->arrow, heading);
  gtk_image_set_from_icon_name (GTK_IMAGE (self->arrow), expanded ? "pan-down-symbolic" : "pan-end-symbolic");
  if (heading)
    gtk_widget_add_css_class (self->title, "heading");
  else
    gtk_widget_remove_css_class (self->title, "heading");
  if (self->list_item != NULL)
    gtk_list_item_set_accessible_description (self->list_item, !heading ? "" : expanded ? _ ("Expanded") : _ ("Collapsed"));
}

void
kobold_row_view_set_current (KoboldRowView *self, gboolean current)
{
  if (current)
    gtk_widget_add_css_class (GTK_WIDGET (self), "current");
  else
    gtk_widget_remove_css_class (GTK_WIDGET (self), "current");
}

void
kobold_row_view_set_check (KoboldRowView *self, gboolean checked, gboolean sensitive)
{
  self->checked = checked;
  self->updating = TRUE;
  gtk_check_button_set_active (GTK_CHECK_BUTTON (self->check), checked);
  self->updating = FALSE;
  gtk_widget_set_visible (self->check, TRUE);
  gtk_widget_set_sensitive (self->check, sensitive);
}

void
kobold_row_view_set_cover (KoboldRowView *self, const char *address)
{
  gtk_widget_set_visible (self->cover, address != NULL);
  kobold_cover_set_address (KOBOLD_COVER (self->cover), address != NULL ? address : "");
}

void
kobold_row_view_set_note (KoboldRowView *self, const char *note)
{
  kobold_set_optional_label (self->note, note);
}

void
kobold_row_view_set_icon (KoboldRowView *self, const char *icon, const char *name)
{
  gtk_widget_set_visible (self->icon, icon != NULL);
  if (icon == NULL)
    return;
  gtk_image_set_from_icon_name (GTK_IMAGE (self->icon), icon);
  kobold_name_widget (self->icon, name);
}

void
kobold_row_view_set_button (KoboldRowView *self, const char *icon, const char *name, gboolean sensitive)
{
  gtk_widget_set_visible (self->button, icon != NULL);
  if (icon == NULL)
    return;
  gtk_button_set_icon_name (GTK_BUTTON (self->button), icon);
  kobold_name_widget (self->button, name);
  gtk_widget_set_sensitive (self->button, sensitive);
}

void
kobold_row_view_set_dimmed (KoboldRowView *self, gboolean dimmed)
{
  GtkWidget *parts[] = { self->cover, self->title };
  for (guint i = 0; i < G_N_ELEMENTS (parts); i++)
    {
      if (dimmed)
        gtk_widget_add_css_class (parts[i], "dimmed");
      else
        gtk_widget_remove_css_class (parts[i], "dimmed");
    }
}

/* --- The list --- */

static void
show_row (KoboldRowView *self)
{
  if (self->row == NULL)
    return;
  self->data->hooks->show (self->data->owner, self->row, self);
}

static void
set_up (GtkSignalListItemFactory *factory, GtkListItem *item, ListData *data)
{
  KoboldRowView *view = g_object_new (KOBOLD_TYPE_ROW_VIEW, NULL);
  view->data = data;
  view->list_item = item;
  view->cover = kobold_cover_new (data->app, data->cover_height * 2 / 3, data->cover_height);
  gtk_box_insert_child_after (GTK_BOX (view), view->cover, view->check);
  GtkWidget *optional[] = { view->arrow, view->check, view->cover, view->note, view->icon, view->button };
  for (guint i = 0; i < G_N_ELEMENTS (optional); i++)
    gtk_widget_set_visible (optional[i], FALSE);
  gtk_list_item_set_child (item, GTK_WIDGET (view));
}

static void
tear_down (GtkSignalListItemFactory *factory, GtkListItem *item, ListData *data)
{
  KoboldRowView *view = KOBOLD_ROW_VIEW (gtk_list_item_get_child (item));
  if (view == NULL)
    return;
  view->list_item = NULL;
  gtk_list_item_set_child (item, NULL);
}

static void
bind (GtkSignalListItemFactory *factory, GtkListItem *item, ListData *data)
{
  KoboldRowView *view = KOBOLD_ROW_VIEW (gtk_list_item_get_child (item));
  view->row = g_object_ref (gtk_list_item_get_item (item));
  view->changed = g_signal_connect_object (view->row, "changed", G_CALLBACK (show_row), view, G_CONNECT_SWAPPED);
  show_row (view);
}

static void
unbind (GtkSignalListItemFactory *factory, GtkListItem *item, ListData *data)
{
  KoboldRowView *view = KOBOLD_ROW_VIEW (gtk_list_item_get_child (item));
  if (view == NULL || view->row == NULL)
    return;
  g_clear_signal_handler (&view->changed, view->row);
  g_clear_object (&view->row);
}

static void
activated (GtkListView *view, guint position, ListData *data)
{
  g_autoptr (KoboldRow) row = g_list_model_get_item (G_LIST_MODEL (gtk_list_view_get_model (view)), position);
  if (row != NULL && data->hooks->activated != NULL)
    data->hooks->activated (data->owner, row);
}

static void
set_up_header (GtkSignalListItemFactory *factory, GtkListHeader *header, ListData *data)
{
  GtkWidget *label = gtk_label_new (NULL);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_widget_add_css_class (label, "heading");
  gtk_widget_set_margin_start (label, 12);
  gtk_list_header_set_child (header, label);
}

static void
bind_header (GtkSignalListItemFactory *factory, GtkListHeader *header, ListData *data)
{
  KoboldRow *row = gtk_list_header_get_item (header);
  gtk_label_set_text (GTK_LABEL (gtk_list_header_get_child (header)), data->hooks->section_title (data->owner, row->section));
}

static void
list_data_free (gpointer pointer)
{
  ListData *data = pointer;
  g_object_unref (data->app);
  g_free (data);
}

GtkWidget *
kobold_list_view_new (KoboldApp *app, GListModel *model, const KoboldListHooks *hooks, gpointer owner, int cover_height)
{
  ListData *data = g_new0 (ListData, 1);
  data->app = g_object_ref (app);
  data->hooks = hooks;
  data->owner = owner;
  data->cover_height = cover_height;

  GtkListItemFactory *factory = gtk_signal_list_item_factory_new ();
  g_signal_connect (factory, "setup", G_CALLBACK (set_up), data);
  g_signal_connect (factory, "teardown", G_CALLBACK (tear_down), data);
  g_signal_connect (factory, "bind", G_CALLBACK (bind), data);
  g_signal_connect (factory, "unbind", G_CALLBACK (unbind), data);
  GtkWidget *view = gtk_list_view_new (GTK_SELECTION_MODEL (gtk_no_selection_new (g_object_ref (model))), factory);
  gtk_list_view_set_single_click_activate (GTK_LIST_VIEW (view), hooks->activated != NULL);
  gtk_list_view_set_tab_behavior (GTK_LIST_VIEW (view), GTK_LIST_TAB_ITEM);
  gtk_widget_add_css_class (view, "navigation-sidebar");
  gtk_widget_add_css_class (view, "kobold-list");
  if (hooks->section_title != NULL)
    {
      GtkListItemFactory *headers = gtk_signal_list_item_factory_new ();
      g_signal_connect (headers, "setup", G_CALLBACK (set_up_header), data);
      g_signal_connect (headers, "bind", G_CALLBACK (bind_header), data);
      gtk_list_view_set_header_factory (GTK_LIST_VIEW (view), headers);
      g_object_unref (headers);
    }
  g_signal_connect (view, "activate", G_CALLBACK (activated), data);
  /* Freed after the rows, which the list takes down when it ends. */
  g_object_set_data_full (G_OBJECT (factory), "kobold-list", data, list_data_free);
  return view;
}

void
kobold_list_view_refresh (GtkWidget *view)
{
  /* Only the rows that are on the screen listen. */
  GListModel *model = G_LIST_MODEL (gtk_list_view_get_model (GTK_LIST_VIEW (view)));
  for (guint i = 0; i < g_list_model_get_n_items (model); i++)
    {
      g_autoptr (KoboldRow) row = g_list_model_get_item (model, i);
      g_signal_emit (row, row_changed, 0);
    }
}
