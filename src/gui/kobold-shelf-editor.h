/* SPDX-License-Identifier: MIT */

#pragma once

#include "kobold-ui.h"

G_BEGIN_DECLS

/* Edits what is known of the books of a shelf: one book, a series, or every book of a series; each value says where it
 * comes from. An online lookup can fill it. */
void kobold_shelf_editor_open_book (GtkWidget *parent, KoboldApp *app, const char *id);
/* lookup: goes straight to the online lookup. */
void kobold_shelf_editor_open_series (GtkWidget *parent, KoboldApp *app, const char *id, gboolean lookup);

G_END_DECLS
