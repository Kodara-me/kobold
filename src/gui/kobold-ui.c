/* SPDX-License-Identifier: MIT */

#include "kobold-ui.h"

/* A widget that was destroyed can outlive its parts, while something still holds it. */
static void
unwatch (GtkWidget *widget, KoboldApp *app)
{
  g_signal_handlers_disconnect_by_data (app, widget);
}

static void
watch (KoboldApp *app, const char *signal, GCallback callback, gpointer widget)
{
  g_signal_connect_object (app, signal, callback, widget, G_CONNECT_SWAPPED);
  if (g_signal_handler_find (widget, G_SIGNAL_MATCH_FUNC, 0, 0, NULL, unwatch, NULL) == 0)
    g_signal_connect_object (widget, "destroy", G_CALLBACK (unwatch), app, 0);
}

void
kobold_watch (KoboldApp *app, KoboldTopic topic, void (*callback) (gpointer), gpointer widget)
{
  g_autofree char *signal = g_strconcat ("changed::", kobold_topic_name (topic), NULL);
  watch (app, signal, G_CALLBACK (callback), widget);
}

void
kobold_watch_events (KoboldApp *app, GCallback callback, gpointer widget)
{
  watch (app, "event", callback, widget);
}

void
kobold_name_widget (GtkWidget *widget, const char *name)
{
  gtk_widget_set_tooltip_text (widget, name);
  gtk_accessible_update_property (GTK_ACCESSIBLE (widget), GTK_ACCESSIBLE_PROPERTY_LABEL, name, -1);
}

GtkWidget *
kobold_icon_button (const char *icon, const char *name)
{
  GtkWidget *button = gtk_button_new_from_icon_name (icon);
  gtk_widget_add_css_class (button, "flat");
  gtk_widget_set_valign (button, GTK_ALIGN_CENTER);
  kobold_name_widget (button, name);
  return button;
}

GtkWidget *
kobold_note (const char *text)
{
  GtkWidget *label = gtk_label_new (text);
  gtk_label_set_wrap (GTK_LABEL (label), TRUE);
  gtk_label_set_wrap_mode (GTK_LABEL (label), PANGO_WRAP_WORD_CHAR);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_widget_add_css_class (label, "dimmed");
  return label;
}

void
kobold_set_label (GtkWidget *label, const char *text)
{
  if (!g_str_equal (gtk_label_get_text (GTK_LABEL (label)), text))
    gtk_label_set_text (GTK_LABEL (label), text);
}

void
kobold_set_optional_label (GtkWidget *label, const char *text)
{
  kobold_set_label (label, text);
  gtk_widget_set_visible (label, *text != '\0');
}

void
kobold_toast (GtkWidget *widget, const char *text)
{
  AdwToast *toast = adw_toast_new (text);
  adw_toast_set_use_markup (toast, FALSE);
  GtkWidget *preferences = gtk_widget_get_ancestor (widget, ADW_TYPE_PREFERENCES_DIALOG);
  if (preferences != NULL)
    {
      adw_preferences_dialog_add_toast (ADW_PREFERENCES_DIALOG (preferences), toast);
      return;
    }
  GtkWidget *overlay = ADW_IS_TOAST_OVERLAY (widget) ? widget : gtk_widget_get_ancestor (widget, ADW_TYPE_TOAST_OVERLAY);
  if (overlay == NULL)
    {
      /* A window or a dialog: its overlay is just inside. */
      GtkWidget *child = ADW_IS_DIALOG (widget)               ? adw_dialog_get_child (ADW_DIALOG (widget))
                         : ADW_IS_APPLICATION_WINDOW (widget) ? adw_application_window_get_content (ADW_APPLICATION_WINDOW (widget))
                                                              : NULL;
      overlay = child != NULL && ADW_IS_TOAST_OVERLAY (child) ? child : NULL;
    }
  if (overlay == NULL)
    {
      g_critical ("nothing can show “%s”", text);
      g_object_unref (toast);
      return;
    }
  adw_toast_overlay_add_toast (ADW_TOAST_OVERLAY (overlay), toast);
}

void
kobold_toast_error (gpointer widget, const char *error)
{
  /* A dialog closed since has nothing to show it on. */
  if (error != NULL && gtk_widget_get_root (GTK_WIDGET (widget)) != NULL)
    kobold_toast (GTK_WIDGET (widget), error);
}

typedef struct
{
  GWeakRef owner;
  KoboldConfirmed confirmed;
  char *data;
} Question;

static void
question_free (gpointer data, GClosure *closure)
{
  Question *question = data;
  g_weak_ref_clear (&question->owner);
  g_free (question->data);
  g_free (question);
}

static void
question_answered (AdwAlertDialog *dialog, const char *response, gpointer data)
{
  Question *question = data;
  g_autoptr (GObject) owner = g_weak_ref_get (&question->owner);
  if (owner != NULL && g_str_equal (response, "accept"))
    question->confirmed (owner, question->data);
}

void
kobold_confirm (GtkWidget *owner, const char *heading, const char *body, const char *accept, gboolean destructive, KoboldConfirmed confirmed, const char *data)
{
  AdwAlertDialog *dialog = ADW_ALERT_DIALOG (adw_alert_dialog_new (heading, body));
  adw_alert_dialog_add_responses (dialog, "cancel", C_ ("@action:button", "Cancel"), "accept", accept, NULL);
  adw_alert_dialog_set_response_appearance (dialog, "accept", destructive ? ADW_RESPONSE_DESTRUCTIVE : ADW_RESPONSE_SUGGESTED);
  adw_alert_dialog_set_default_response (dialog, destructive ? "cancel" : "accept");
  adw_alert_dialog_set_close_response (dialog, "cancel");
  Question *question = g_new0 (Question, 1);
  g_weak_ref_init (&question->owner, owner);
  question->confirmed = confirmed;
  question->data = g_strdup (data);
  g_signal_connect_data (dialog, "response", G_CALLBACK (question_answered), question, question_free, 0);
  adw_dialog_present (ADW_DIALOG (dialog), owner);
}

GtkWidget *
kobold_group (const char *title, const char *description)
{
  GtkWidget *group = adw_preferences_group_new ();
  if (title != NULL)
    {
      g_autofree char *escaped = g_markup_escape_text (title, -1);
      adw_preferences_group_set_title (ADW_PREFERENCES_GROUP (group), escaped);
    }
  if (description != NULL)
    {
      g_autofree char *escaped = g_markup_escape_text (description, -1);
      adw_preferences_group_set_description (ADW_PREFERENCES_GROUP (group), escaped);
    }
  return group;
}

void
kobold_row_texts (GtkWidget *row, const char *title, const char *subtitle)
{
  adw_preferences_row_set_use_markup (ADW_PREFERENCES_ROW (row), FALSE);
  if (title != NULL)
    adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), title);
  if (subtitle != NULL)
    adw_action_row_set_subtitle (ADW_ACTION_ROW (row), subtitle);
}

GtkWidget *
kobold_action_row (const char *title, const char *subtitle, const char *button, GCallback clicked, gpointer data, GtkWidget **made)
{
  GtkWidget *row = adw_action_row_new ();
  kobold_row_texts (row, title, subtitle);
  GtkWidget *widget = gtk_button_new_with_label (button);
  gtk_widget_set_valign (widget, GTK_ALIGN_CENTER);
  if (clicked != NULL)
    g_signal_connect_object (widget, "clicked", clicked, data, 0);
  adw_action_row_add_suffix (ADW_ACTION_ROW (row), widget);
  adw_action_row_set_activatable_widget (ADW_ACTION_ROW (row), widget);
  if (made != NULL)
    *made = widget;
  return row;
}

void
kobold_set_switch (GtkWidget *row, gboolean active)
{
  if (adw_switch_row_get_active (ADW_SWITCH_ROW (row)) != active)
    adw_switch_row_set_active (ADW_SWITCH_ROW (row), active);
}

/* The window's look, on top of libadwaita's. */
GtkWidget *
kobold_clamp (GtkWidget *child)
{
  /* A list has to stay the one that scrolls, to make only the rows on the screen. */
  GtkWidget *clamp = GTK_IS_SCROLLABLE (child) ? adw_clamp_scrollable_new () : adw_clamp_new ();
  g_object_set (clamp, "maximum-size", 760, "tightening-threshold", 700, "child", child, NULL);
  return clamp;
}

static const char style[] = ".kobold-list row { padding: 0; }"
                            ".kobold-row { padding: 6px 9px; border-radius: 9px; }"
                            ".kobold-row.current { background-color: alpha(currentColor, 0.1); }"
                            ".kobold-kobo { margin: 0 6px 6px 6px; padding: 9px; border-radius: 9px; }"
                            ".kobold-kobo.current { background-color: alpha(currentColor, 0.1); }"
                            ".kobold-row .heading { margin-top: 3px; margin-bottom: 3px; }"
                            ".kobold-cover { border-radius: 4px; }"
                            ".kobold-text, .kobold-text text { background: none; }";

void
kobold_gui_add_style (void)
{
  g_autoptr (GtkCssProvider) provider = gtk_css_provider_new ();
  gtk_css_provider_load_from_string (provider, style);
  gtk_style_context_add_provider_for_display (gdk_display_get_default (), GTK_STYLE_PROVIDER (provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
}
