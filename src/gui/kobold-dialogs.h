/* SPDX-License-Identifier: MIT */

/* The questions Kobold asks. */

#pragma once

#include "kobold-ui.h"

G_BEGIN_DECLS

typedef enum
{
  KOBOLD_PIN_UNLOCK,
  KOBOLD_PIN_ENABLE,
  KOBOLD_PIN_DISABLE,
} KoboldPinMode;

/* Asks for the parental PIN, twice to choose it, and closes once it is accepted. */
void kobold_ask_pin (GtkWidget *parent, KoboldApp *app, KoboldPinMode mode);

/* Asks for the Komga email and password that create the key of a Kobo. Nothing typed is kept. */
void kobold_ask_credentials (GtkWidget *parent, KoboldApp *app);

/* Asks which books a sync removes from the Kobo. Closing it cancels the sync. */
void kobold_ask_removals (GtkWidget *parent, KoboldApp *app);

/* Shows the operation that runs, then how it ended; the same dialog shows the next one while it stays open. */
AdwDialog *kobold_show_operation (GtkWidget *parent, KoboldApp *app);

/* The checks of "kobold doctor", and what each one advises. */
void kobold_show_diagnostics (GtkWidget *parent, KoboldApp *app);

G_END_DECLS
