/* SPDX-License-Identifier: MIT */

/* What every part of the interface uses. */

#pragma once

#include "kobold-app.h"

#include <adwaita.h>
#include <glib/gi18n.h>

G_BEGIN_DECLS

/* The two forms of a text that depends on a number, to translate later with ngettext (). */
#define NN_(Singular, Plural) (Singular), (Plural)

/* What the application adds to the look of libadwaita. */
void kobold_gui_add_style (void);

/* Calls callback (widget) each time the topic changes, until the widget is destroyed. */
void kobold_watch (KoboldApp *app, KoboldTopic topic, void (*callback) (gpointer), gpointer widget);
/* The same for what happens: callback (widget, KoboldEvent event, gboolean ok, const char *message). */
void kobold_watch_events (KoboldApp *app, GCallback callback, gpointer widget);

/* A button with an icon only: its name is its tooltip, and what a screen reader says. */
GtkWidget *kobold_icon_button (const char *icon, const char *name);
void kobold_name_widget (GtkWidget *widget, const char *name);
/* A dimmed text of several lines. */
GtkWidget *kobold_note (const char *text);
void kobold_set_label (GtkWidget *label, const char *text);
/* The same, and hides the label when the text is empty. */
void kobold_set_optional_label (GtkWidget *label, const char *text);

/* Shows a message for a moment, over the closest part of the interface that can. */
void kobold_toast (GtkWidget *widget, const char *text);
/* A KoboldReply that shows the error; the owner is a widget. */
void kobold_toast_error (gpointer widget, const char *error);

/* Asks before doing something; confirmed (owner, data) is called when the user accepts. */
typedef void (*KoboldConfirmed) (gpointer owner, const char *data);
void kobold_confirm (GtkWidget *owner, const char *heading, const char *body, const char *accept, gboolean destructive, KoboldConfirmed confirmed, const char *data);

/* Keeps a page readable on a wide window. */
GtkWidget *kobold_clamp (GtkWidget *child);

/* A titled group of rows. */
GtkWidget *kobold_group (const char *title, const char *description);
/* A row that does something: a title, a description and a button. clicked may be NULL, to connect made instead. */
GtkWidget *kobold_action_row (const char *title, const char *subtitle, const char *button, GCallback clicked, gpointer data, GtkWidget **made);
/* Rows show their texts as they are, without markup. */
void kobold_row_texts (GtkWidget *row, const char *title, const char *subtitle);
void kobold_set_switch (GtkWidget *row, gboolean active);

G_END_DECLS
