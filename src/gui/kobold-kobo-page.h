/* SPDX-License-Identifier: MIT */

#pragma once

#include "kobold-ui.h"

G_BEGIN_DECLS

/* The current Kobo: its state, and what is selected for it. It is what the window opens on.
 * Signal: "opened", when the user opened a series. */
#define KOBOLD_TYPE_KOBO_PAGE (kobold_kobo_page_get_type ())
G_DECLARE_FINAL_TYPE (KoboldKoboPage, kobold_kobo_page, KOBOLD, KOBO_PAGE, AdwBin)

GtkWidget *kobold_kobo_page_new (KoboldApp *app);
/* What to say about the current Kobo in one line: whether it is connected, and how many books it is to have. */
char *kobold_kobo_summary (KoboldApp *app);

G_END_DECLS
