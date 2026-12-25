/* SPDX-License-Identifier: MIT */

/* Long lists: their rows, and what shows them. */

#pragma once

#include "kobold-ui.h"

G_BEGIN_DECLS

/* One row of a list. It stays the same object while what it shows changes, so that the list keeps its place and the
 * keyboard its focus. Signal: "changed". */
#define KOBOLD_TYPE_ROW (kobold_row_get_type ())
G_DECLARE_FINAL_TYPE (KoboldRow, kobold_row, KOBOLD, ROW, GObject)

const KoboldItem *kobold_row_get_item (KoboldRow *self);
const char *kobold_row_get_text (KoboldRow *self, const char *name);
gboolean kobold_row_get_flag (KoboldRow *self, const char *name);
/* A number that says which list it comes from. */
int kobold_row_get_section (KoboldRow *self);

/* Makes store show the list; key names the text that tells which row is which. */
void kobold_rows_update (GListStore *store, KoboldList *list, const char *key, int section);

/* What a row looks like: an arrow or a check box, a cover, a title and a subtitle, a note, an icon and a button, each one
 * only when it is set. */
#define KOBOLD_TYPE_ROW_VIEW (kobold_row_view_get_type ())
G_DECLARE_FINAL_TYPE (KoboldRowView, kobold_row_view, KOBOLD, ROW_VIEW, GtkBox)

void kobold_row_view_set_texts (KoboldRowView *self, const char *title, const char *subtitle);
void kobold_row_view_set_heading (KoboldRowView *self, gboolean heading, gboolean expanded);
void kobold_row_view_set_current (KoboldRowView *self, gboolean current);
void kobold_row_view_set_check (KoboldRowView *self, gboolean checked, gboolean sensitive);
/* NULL shows no place for a cover. */
void kobold_row_view_set_cover (KoboldRowView *self, const char *address);
void kobold_row_view_set_note (KoboldRowView *self, const char *note);
void kobold_row_view_set_icon (KoboldRowView *self, const char *icon, const char *name);
void kobold_row_view_set_button (KoboldRowView *self, const char *icon, const char *name, gboolean sensitive);
/* Dims what is not in use. */
void kobold_row_view_set_dimmed (KoboldRowView *self, gboolean dimmed);

/* What a list does; each function may be NULL, except show. */
typedef struct
{
  void (*show) (gpointer owner, KoboldRow *row, KoboldRowView *view);
  /* A click on the row, or Enter. */
  void (*activated) (gpointer owner, KoboldRow *row);
  void (*toggled) (gpointer owner, KoboldRow *row, gboolean checked);
  void (*clicked) (gpointer owner, KoboldRow *row);
  /* The title of a section, for lists that have several. */
  const char *(*section_title) (gpointer owner, int section);
} KoboldListHooks;

/* The owner is a widget that holds the list; hooks stay valid as long as it does. */
GtkWidget *kobold_list_view_new (KoboldApp *app, GListModel *model, const KoboldListHooks *hooks, gpointer owner, int cover_height);
/* Shows every row again: something else than the rows changed. */
void kobold_list_view_refresh (GtkWidget *view);

G_END_DECLS
