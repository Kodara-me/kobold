/* SPDX-License-Identifier: MIT */

#pragma once

#include "kobold-ui.h"

G_BEGIN_DECLS

/* The current Kobo, then the libraries with their series, the collections and the read lists, as sections that fold, and a search.
 * Signals: "opened", when the user opened something, and "kobo-opened". */
#define KOBOLD_TYPE_LIBRARY (kobold_library_get_type ())
G_DECLARE_FINAL_TYPE (KoboldLibrary, kobold_library, KOBOLD, LIBRARY, AdwBin)

GtkWidget *kobold_library_new (KoboldApp *app);
/* Whether the page of the Kobo is the one on the screen. */
void kobold_library_set_kobo_shown (KoboldLibrary *self, gboolean shown);
/* Shows the search while the button is down. */
void kobold_library_bind_search (KoboldLibrary *self, GtkWidget *toggle);
void kobold_library_focus_search (KoboldLibrary *self);

G_END_DECLS
