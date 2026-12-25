/* SPDX-License-Identifier: MIT */

#pragma once

#include "kobold-ui.h"

G_BEGIN_DECLS

/* The main window: the library, what is open in it, and the current Kobo. */
#define KOBOLD_TYPE_WINDOW (kobold_window_get_type ())
G_DECLARE_FINAL_TYPE (KoboldWindow, kobold_window, KOBOLD, WINDOW, AdwApplicationWindow)

GtkWidget *kobold_window_new (GtkApplication *application, KoboldApp *app);
/* The keys of the window's actions. */
void kobold_window_set_shortcuts (GtkApplication *application);

G_END_DECLS
