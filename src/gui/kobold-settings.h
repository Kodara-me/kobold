/* SPDX-License-Identifier: MIT */

#pragma once

#include "kobold-ui.h"

G_BEGIN_DECLS

/* The settings: Komga, the Kobos, the shelves, parental control, and the application itself. */
#define KOBOLD_TYPE_SETTINGS (kobold_settings_get_type ())
G_DECLARE_FINAL_TYPE (KoboldSettings, kobold_settings, KOBOLD, SETTINGS, AdwPreferencesDialog)

/* page: "komga", "kobos", "shelves", "parental", "application", or NULL. */
AdwDialog *kobold_settings_new (KoboldApp *app, const char *page);

G_END_DECLS
