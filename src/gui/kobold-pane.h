/* SPDX-License-Identifier: MIT */

#pragma once

#include "kobold-ui.h"

G_BEGIN_DECLS

/* The current Kobo: its state, what a sync does, and what is selected for it.
 * Signal: "opened", when the user opened a series. */
#define KOBOLD_TYPE_PANE (kobold_pane_get_type ())
G_DECLARE_FINAL_TYPE (KoboldPane, kobold_pane, KOBOLD, PANE, AdwBin)

GtkWidget *kobold_pane_new (KoboldApp *app);

G_END_DECLS
