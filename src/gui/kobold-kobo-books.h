/* SPDX-License-Identifier: MIT */

#pragma once

#include "kobold-ui.h"

G_BEGIN_DECLS

/* Every book of a connected Kobo, to hide, show, mark or delete them, with the history of the changes and the backups of
 * its database. */
void kobold_show_kobo_books (GtkWidget *parent, KoboldApp *app, const char *serial);

G_END_DECLS
