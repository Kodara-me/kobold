/* SPDX-License-Identifier: MIT */

#pragma once

#include "kobold-ui.h"

G_BEGIN_DECLS

/* The cover of a book or a series, loaded when it has an address. Always as large as asked for, so that nothing moves
 * when the picture comes. */
#define KOBOLD_TYPE_COVER (kobold_cover_get_type ())
G_DECLARE_FINAL_TYPE (KoboldCover, kobold_cover, KOBOLD, COVER, AdwBin)

GtkWidget *kobold_cover_new (KoboldApp *app, int width, int height);
/* See kobold_app_load_cover(); empty shows the place of a missing cover. */
void kobold_cover_set_address (KoboldCover *self, const char *address);

G_END_DECLS
