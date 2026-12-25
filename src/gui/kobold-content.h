/* SPDX-License-Identifier: MIT */

#pragma once

#include "kobold-ui.h"

G_BEGIN_DECLS

/* The series, collection or read list that is open, and its books. */
#define KOBOLD_TYPE_CONTENT (kobold_content_get_type ())
G_DECLARE_FINAL_TYPE (KoboldContent, kobold_content, KOBOLD, CONTENT, AdwBin)

GtkWidget *kobold_content_new (KoboldApp *app);

G_END_DECLS
