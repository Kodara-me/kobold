/* SPDX-License-Identifier: MIT */

#pragma once

#include "kobold-ui.h"

G_BEGIN_DECLS

/* The libraries with their series, the collections and the read lists, as sections that fold, and a search.
 * Signal: "opened", when the user opened something. */
#define KOBOLD_TYPE_LIBRARY (kobold_library_get_type ())
G_DECLARE_FINAL_TYPE (KoboldLibrary, kobold_library, KOBOLD, LIBRARY, AdwBin)

GtkWidget *kobold_library_new (KoboldApp *app);
void kobold_library_focus_search (KoboldLibrary *self);

G_END_DECLS
