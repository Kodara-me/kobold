/* SPDX-License-Identifier: MIT */

#include "kobold-dialogs.h"

/* A dialog with a form: what is common to the questions. */
typedef struct
{
  KoboldApp *app;
  AdwDialog *dialog;
  GtkWidget *accept;
  GtkWidget *message;
  GtkWidget *group;
  GtkWidget *first;
  GtkWidget *second;
  int mode;
  gboolean waiting;
  gboolean answered;
} Form;

static void
form_free (gpointer data)
{
  Form *form = data;
  g_object_unref (form->app);
  g_free (form);
}

static void
close_dialog (AdwDialog *dialog)
{
  adw_dialog_close (dialog);
}

static Form *
form_new (KoboldApp *app, const char *title, const char *accept, const char *explanation, GCallback submit)
{
  Form *form = g_new0 (Form, 1);
  form->app = g_object_ref (app);
  form->dialog = adw_dialog_new ();
  g_object_set_data_full (G_OBJECT (form->dialog), "kobold-form", form, form_free);
  adw_dialog_set_title (form->dialog, title);
  adw_dialog_set_content_width (form->dialog, 420);

  GtkWidget *header = adw_header_bar_new ();
  adw_header_bar_set_show_start_title_buttons (ADW_HEADER_BAR (header), FALSE);
  adw_header_bar_set_show_end_title_buttons (ADW_HEADER_BAR (header), FALSE);
  GtkWidget *cancel = gtk_button_new_with_label (C_ ("@action:button", "Cancel"));
  g_signal_connect_object (cancel, "clicked", G_CALLBACK (close_dialog), form->dialog, G_CONNECT_SWAPPED);
  adw_header_bar_pack_start (ADW_HEADER_BAR (header), cancel);
  form->accept = gtk_button_new_with_label (accept);
  gtk_widget_add_css_class (form->accept, "suggested-action");
  g_signal_connect_object (form->accept, "clicked", submit, form->dialog, G_CONNECT_SWAPPED);
  adw_header_bar_pack_end (ADW_HEADER_BAR (header), form->accept);

  form->group = kobold_group (NULL, NULL);
  form->message = gtk_label_new ("");
  gtk_label_set_wrap (GTK_LABEL (form->message), TRUE);
  gtk_label_set_xalign (GTK_LABEL (form->message), 0);
  gtk_widget_add_css_class (form->message, "error");
  gtk_widget_set_visible (form->message, FALSE);
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 12);
  gtk_widget_set_margin_start (box, 18);
  gtk_widget_set_margin_end (box, 18);
  gtk_widget_set_margin_top (box, 6);
  gtk_widget_set_margin_bottom (box, 18);
  GtkWidget *text = kobold_note (explanation);
  gtk_widget_remove_css_class (text, "dimmed");
  gtk_box_append (GTK_BOX (box), text);
  gtk_box_append (GTK_BOX (box), form->group);
  gtk_box_append (GTK_BOX (box), form->message);

  GtkWidget *view = adw_toolbar_view_new ();
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), header);
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), box);
  adw_dialog_set_child (form->dialog, view);
  adw_dialog_set_default_widget (form->dialog, form->accept);
  return form;
}

static Form *
form_of (AdwDialog *dialog)
{
  return g_object_get_data (G_OBJECT (dialog), "kobold-form");
}

static GtkWidget *
form_row (Form *form, GtkWidget *row, const char *title, GCallback changed)
{
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), title);
  adw_entry_row_set_activates_default (ADW_ENTRY_ROW (row), TRUE);
  g_signal_connect_object (row, "changed", changed, form->dialog, G_CONNECT_SWAPPED);
  adw_preferences_group_add (ADW_PREFERENCES_GROUP (form->group), row);
  return row;
}

static const char *
typed (GtkWidget *row)
{
  return gtk_editable_get_text (GTK_EDITABLE (row));
}

/* --- The parental PIN --- */

static gboolean
is_pin (const char *text)
{
  gsize length = strlen (text);
  return length >= 4 && length <= 8 && strspn (text, "0123456789") == length;
}

static void
pin_changed (AdwDialog *dialog)
{
  Form *form = form_of (dialog);
  gboolean complete = is_pin (typed (form->first)) && (form->second == NULL || is_pin (typed (form->second)));
  gtk_widget_set_sensitive (form->accept, complete && !form->waiting);
}

static void
pin_submit (AdwDialog *dialog)
{
  Form *form = form_of (dialog);
  const char *pin = typed (form->first);
  if (form->second != NULL && !g_str_equal (pin, typed (form->second)))
    {
      kobold_set_optional_label (form->message, _ ("The two PINs differ."));
      return;
    }
  form->waiting = TRUE;
  pin_changed (dialog);
  if (form->mode == KOBOLD_PIN_UNLOCK)
    kobold_app_unlock_parental (form->app, pin);
  else if (form->mode == KOBOLD_PIN_ENABLE)
    kobold_app_enable_parental (form->app, pin);
  else
    kobold_app_disable_parental (form->app, pin);
}

static void
pin_answered (AdwDialog *dialog, guint event, gboolean ok, const char *message)
{
  Form *form = form_of (dialog);
  if (event != KOBOLD_EVENT_PARENTAL || !form->waiting)
    return;
  form->waiting = FALSE;
  if (ok)
    {
      adw_dialog_force_close (dialog);
      return;
    }
  kobold_set_optional_label (form->message, message);
  gtk_editable_set_text (GTK_EDITABLE (form->first), "");
  if (form->second != NULL)
    gtk_editable_set_text (GTK_EDITABLE (form->second), "");
  gtk_widget_grab_focus (form->first);
  pin_changed (dialog);
}

void
kobold_ask_pin (GtkWidget *parent, KoboldApp *app, KoboldPinMode mode)
{
  static const char *const titles[] = { NC_ ("@title:dialog", "Unlock Adult Content"), NC_ ("@title:dialog", "Choose a Parental PIN"), NC_ ("@title:dialog", "Turn Off Parental Control") };
  static const char *const accepts[] = { NC_ ("@action:button", "Unlock"), NC_ ("@action:button", "Turn On"), NC_ ("@action:button", "Turn Off") };
  const char *explanation = mode == KOBOLD_PIN_ENABLE ? _ ("The PIN has 4 to 8 digits. It is needed to show adult content and to change these settings.") : _ ("Enter the parental PIN.");
  Form *form = form_new (app, g_dpgettext2 (NULL, "@title:dialog", titles[mode]), g_dpgettext2 (NULL, "@action:button", accepts[mode]), explanation, G_CALLBACK (pin_submit));
  form->mode = (int) mode;
  form->first = form_row (form, adw_password_entry_row_new (), C_ ("@info:placeholder", "PIN"), G_CALLBACK (pin_changed));
  gtk_widget_set_name (form->first, "pin");
  adw_entry_row_set_input_purpose (ADW_ENTRY_ROW (form->first), GTK_INPUT_PURPOSE_PIN);
  if (mode == KOBOLD_PIN_ENABLE)
    {
      form->second = form_row (form, adw_password_entry_row_new (), C_ ("@info:placeholder", "PIN again"), G_CALLBACK (pin_changed));
      gtk_widget_set_name (form->second, "pin-again");
      adw_entry_row_set_input_purpose (ADW_ENTRY_ROW (form->second), GTK_INPUT_PURPOSE_PIN);
    }
  gtk_widget_set_sensitive (form->accept, FALSE);
  kobold_watch_events (app, G_CALLBACK (pin_answered), form->dialog);
  adw_dialog_set_focus (form->dialog, form->first);
  adw_dialog_present (form->dialog, parent);
}

/* --- The Komga account --- */

static void
credentials_changed (AdwDialog *dialog)
{
  Form *form = form_of (dialog);
  gtk_widget_set_sensitive (form->accept, *typed (form->first) != '\0' && *typed (form->second) != '\0');
}

static void
credentials_submit (AdwDialog *dialog)
{
  Form *form = form_of (dialog);
  form->answered = TRUE;
  kobold_app_provide_credentials (form->app, typed (form->first), typed (form->second));
  gtk_editable_set_text (GTK_EDITABLE (form->second), "");
  adw_dialog_close (dialog);
}

static void
credentials_closed (AdwDialog *dialog)
{
  Form *form = form_of (dialog);
  gtk_editable_set_text (GTK_EDITABLE (form->second), "");
  if (!form->answered)
    kobold_app_cancel_credentials (form->app);
}

void
kobold_ask_credentials (GtkWidget *parent, KoboldApp *app)
{
  Form *form = form_new (app, C_ ("@title:dialog", "Sign In to Komga"), C_ ("@action:button", "Sign In"),
                         _ ("Komga needs your email and password to create the Kobo's key. They are used once and not kept."), G_CALLBACK (credentials_submit));
  form->first = form_row (form, adw_entry_row_new (), _ ("Email"), G_CALLBACK (credentials_changed));
  adw_entry_row_set_input_purpose (ADW_ENTRY_ROW (form->first), GTK_INPUT_PURPOSE_EMAIL);
  form->second = form_row (form, adw_password_entry_row_new (), _ ("Password"), G_CALLBACK (credentials_changed));
  gtk_widget_set_name (form->first, "email");
  gtk_widget_set_name (form->second, "password");
  gtk_editable_set_text (GTK_EDITABLE (form->first), kobold_item_text (kobold_app_get_state (app, KOBOLD_TOPIC_KOMGA), "email"));
  credentials_changed (form->dialog);
  g_signal_connect (form->dialog, "closed", G_CALLBACK (credentials_closed), NULL);
  adw_dialog_set_focus (form->dialog, *typed (form->first) != '\0' ? form->second : form->first);
  adw_dialog_present (form->dialog, parent);
}

/* --- The books a sync would remove --- */

typedef struct
{
  KoboldApp *app;
  KoboldList *questions;
  GPtrArray *checks; /* One for each question, at the same place. */
  gboolean answered;
} Removals;

static void
removals_free (gpointer data)
{
  Removals *removals = data;
  g_object_unref (removals->app);
  kobold_list_unref (removals->questions);
  g_ptr_array_unref (removals->checks);
  g_free (removals);
}

static void
removals_accept (AdwDialog *dialog)
{
  Removals *removals = g_object_get_data (G_OBJECT (dialog), "kobold-removals");
  g_autoptr (GStrvBuilder) removed = g_strv_builder_new ();
  for (guint i = 0; i < removals->checks->len; i++)
    if (g_ptr_array_index (removals->checks, i) != NULL && gtk_check_button_get_active (g_ptr_array_index (removals->checks, i)))
      g_strv_builder_add (removed, kobold_item_text (kobold_list_get (removals->questions, i), "bookId"));
  g_auto (GStrv) ids = g_strv_builder_end (removed);
  removals->answered = TRUE;
  kobold_app_answer_removals (removals->app, (const char *const *) ids);
  adw_dialog_close (dialog);
}

static void
removals_closed (AdwDialog *dialog)
{
  Removals *removals = g_object_get_data (G_OBJECT (dialog), "kobold-removals");
  if (!removals->answered)
    kobold_app_cancel_removals (removals->app);
}

/* Why the books of a kind would go, and where they still are. */
static const char *
removal_reason (gint64 kind)
{
  switch (kind)
    {
    case 1:
      return _ ("These books left the selection. Komga still has them.");
    case 2:
      return _ ("These local files left the selection. The computer still has them.");
    case 3:
      return _ ("Their library (Komga or a shelf) no longer has these books. The copy on the Kobo is the only one left.");
    default:
      return _ ("These local files are gone from the computer. The copy on the Kobo is the only one left.");
    }
}

void
kobold_ask_removals (GtkWidget *parent, KoboldApp *app)
{
  Removals *removals = g_new0 (Removals, 1);
  removals->app = g_object_ref (app);
  removals->questions = kobold_app_get (app, KOBOLD_TOPIC_REMOVAL_QUESTIONS);
  removals->checks = g_ptr_array_new ();
  g_ptr_array_set_size (removals->checks, (int) kobold_list_size (removals->questions));
  AdwDialog *dialog = adw_dialog_new ();
  g_object_set_data_full (G_OBJECT (dialog), "kobold-removals", removals, removals_free);
  adw_dialog_set_title (dialog, C_ ("@title:dialog", "Remove Books from the Kobo?"));
  adw_dialog_set_content_width (dialog, 480);
  adw_dialog_set_content_height (dialog, 520);

  GtkWidget *page = adw_preferences_page_new ();
  adw_preferences_page_set_description (ADW_PREFERENCES_PAGE (page), _ ("The checked books are removed. The others stay on the Kobo, and are not asked about again."));
  for (gint64 kind = 1; kind <= 4; kind++)
    {
      GtkWidget *group = NULL;
      for (guint i = 0; i < kobold_list_size (removals->questions); i++)
        {
          const KoboldItem *question = kobold_list_get (removals->questions, i);
          if (kobold_item_number (question, "kind") != kind)
            continue;
          if (group == NULL)
            {
              group = kobold_group (NULL, removal_reason (kind));
              adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group));
            }
          GtkWidget *row = adw_action_row_new ();
          kobold_row_texts (row, kobold_item_text (question, "label"), kobold_item_text (question, "size"));
          GtkWidget *check = gtk_check_button_new ();
          gtk_check_button_set_active (GTK_CHECK_BUTTON (check), kobold_item_flag (question, "removeByDefault"));
          adw_action_row_add_prefix (ADW_ACTION_ROW (row), check);
          adw_action_row_set_activatable_widget (ADW_ACTION_ROW (row), check);
          adw_preferences_group_add (ADW_PREFERENCES_GROUP (group), row);
          g_ptr_array_index (removals->checks, i) = check;
        }
    }
  GtkWidget *header = adw_header_bar_new ();
  adw_header_bar_set_show_start_title_buttons (ADW_HEADER_BAR (header), FALSE);
  adw_header_bar_set_show_end_title_buttons (ADW_HEADER_BAR (header), FALSE);
  GtkWidget *cancel = gtk_button_new_with_label (C_ ("@action:button", "Cancel Sync"));
  g_signal_connect_object (cancel, "clicked", G_CALLBACK (close_dialog), dialog, G_CONNECT_SWAPPED);
  adw_header_bar_pack_start (ADW_HEADER_BAR (header), cancel);
  GtkWidget *accept = gtk_button_new_with_label (C_ ("@action:button", "Continue"));
  gtk_widget_add_css_class (accept, "suggested-action");
  g_signal_connect_object (accept, "clicked", G_CALLBACK (removals_accept), dialog, G_CONNECT_SWAPPED);
  adw_header_bar_pack_end (ADW_HEADER_BAR (header), accept);
  GtkWidget *view = adw_toolbar_view_new ();
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), header);
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), page);
  adw_dialog_set_child (dialog, view);
  g_signal_connect (dialog, "closed", G_CALLBACK (removals_closed), NULL);
  adw_dialog_present (dialog, parent);
}

/* --- The operation that runs --- */

typedef struct
{
  KoboldApp *app;
  AdwDialog *dialog;
  GtkWidget *running;
  GtkWidget *step;
  GtkWidget *bar;
  GtkWidget *position;
  GtkWidget *result;
  GtkWidget *result_icon;
  GtkWidget *result_text;
  GtkWidget *steps;
  GtkWidget *step_texts[3];
  GtkWidget *eject;
  GtkWidget *hide_steps;
  GtkWidget *details;
  GtkWidget *log;
  GtkWidget *close;
  gint64 number;
  guint lines;
  guint pulse;
  gboolean ended;
} Operation;

static void
operation_free (gpointer data)
{
  Operation *operation = data;
  g_clear_handle_id (&operation->pulse, g_source_remove);
  g_object_unref (operation->app);
  g_free (operation);
}

static gboolean
pulse (gpointer data)
{
  gtk_progress_bar_pulse (GTK_PROGRESS_BAR (((Operation *) data)->bar));
  return G_SOURCE_CONTINUE;
}

/* Only the new lines are added; the operation never changes the others. */
static void
update_log (gpointer dialog)
{
  Operation *operation = g_object_get_data (G_OBJECT (dialog), "kobold-operation");
  g_autoptr (KoboldList) list = kobold_app_get (operation->app, KOBOLD_TOPIC_LOG);
  GtkTextBuffer *buffer = gtk_text_view_get_buffer (GTK_TEXT_VIEW (operation->log));
  if (kobold_list_size (list) < operation->lines)
    {
      gtk_text_buffer_set_text (buffer, "", 0);
      operation->lines = 0;
    }
  for (guint i = operation->lines; i < kobold_list_size (list); i++)
    {
      const KoboldItem *line = kobold_list_get (list, i);
      const char *kind = kobold_item_text (line, "kind");
      GtkTextIter end;
      gtk_text_buffer_get_end_iter (buffer, &end);
      if (gtk_text_buffer_get_char_count (buffer) > 0)
        gtk_text_buffer_insert (buffer, &end, "\n", 1);
      gtk_text_buffer_insert_with_tags_by_name (buffer, &end, kobold_item_text (line, "message"), -1,
                                                g_str_equal (kind, "line") ? "line" : g_str_equal (kind, "header") ? "header" : g_str_equal (kind, "warning") ? "warning" : "error", NULL);
    }
  if (kobold_list_size (list) == operation->lines)
    return;
  operation->lines = kobold_list_size (list);
  GtkTextIter end;
  gtk_text_buffer_get_end_iter (buffer, &end);
  gtk_text_buffer_place_cursor (buffer, &end);
  gtk_text_view_scroll_mark_onscreen (GTK_TEXT_VIEW (operation->log), gtk_text_buffer_get_insert (buffer));
}

/* The dialog does not grow by itself with what it holds. */
static void
details_toggled (AdwDialog *dialog)
{
  Operation *operation = g_object_get_data (G_OBJECT (dialog), "kobold-operation");
  gboolean tall = gtk_widget_get_visible (operation->steps) || gtk_expander_get_expanded (GTK_EXPANDER (operation->details));
  adw_dialog_set_content_height (dialog, tall ? 460 : -1);
}

static void
show_result (Operation *operation, const KoboldItem *state)
{
  gboolean preview = kobold_item_flag (state, "dryRun");
  const char *failures = kobold_item_text (state, "failures");
  gint64 failed = kobold_item_number (state, "failureCount");
  gboolean good = failed == 0 && kobold_item_number (state, "exitCode") == 0;
  gboolean eject_after = kobold_item_flag (kobold_app_get_state (operation->app, KOBOLD_TOPIC_SETTINGS), "ejectAfterSync");
  gboolean steps = !preview && kobold_item_number (state, "seriesPending") > 0 && kobold_item_flag (kobold_app_get_state (operation->app, KOBOLD_TOPIC_SETTINGS), "showSeriesSteps");
  gboolean wrote = kobold_item_flag (state, "wrote");
  const char *text = _ ("Finished.");
  if (!good)
    text = failed > 0 ? failures : _ ("The operation did not finish.");
  else if (preview)
    text = _ ("Preview finished. Nothing was changed on the Kobo.");
  else if (wrote && !steps && !eject_after)
    text = _ ("Sync finished. Eject the Kobo so that it indexes the changes.");
  kobold_set_label (operation->result_text, text);
  gtk_image_set_from_icon_name (GTK_IMAGE (operation->result_icon), good ? "object-select-symbolic" : "dialog-error-symbolic");
  gtk_widget_remove_css_class (operation->result_icon, good ? "error" : "success");
  gtk_widget_add_css_class (operation->result_icon, good ? "success" : "error");
  gtk_widget_set_visible (operation->steps, steps);
  gboolean on_connect = kobold_item_flag (kobold_app_get_state (operation->app, KOBOLD_TOPIC_SETTINGS), "seriesOnConnect");
  kobold_set_label (operation->step_texts[0], eject_after ? _ ("1. Kobold ejects the Kobo. It adds the new books to its library.") : _ ("1. Eject the Kobo. It adds the new books to its library."));
  kobold_set_label (operation->step_texts[1], _ ("2. When it has finished, connect it again."));
  kobold_set_label (operation->step_texts[2], on_connect ? _ ("3. Kobold then sets their series by itself. Eject the Kobo once more: the series are grouped.")
                                                         : _ ("3. Sync it again, then eject it once more: the series are grouped."));
  gboolean connected = kobold_item_flag (kobold_app_get_state (operation->app, KOBOLD_TOPIC_KOBO), "connected");
  gtk_widget_set_visible (operation->eject, wrote && !eject_after && connected);
  if (!operation->ended)
    /* A preview is its list of changes; a failure needs its lines. */
    gtk_expander_set_expanded (GTK_EXPANDER (operation->details), preview || !good);
  details_toggled (operation->dialog);
  operation->ended = TRUE;
}

static void
update_operation (gpointer dialog)
{
  Operation *operation = g_object_get_data (G_OBJECT (dialog), "kobold-operation");
  const KoboldItem *state = kobold_app_get_state (operation->app, KOBOLD_TOPIC_OPERATION);
  gboolean busy = kobold_item_flag (state, "busy");
  if (operation->number != kobold_item_number (state, "number"))
    {
      operation->number = kobold_item_number (state, "number");
      operation->ended = FALSE;
      operation->lines = 0;
      gtk_text_buffer_set_text (gtk_text_view_get_buffer (GTK_TEXT_VIEW (operation->log)), "", 0);
      update_log (dialog);
    }
  adw_dialog_set_title (operation->dialog, kobold_item_text (state, "title"));
  adw_dialog_set_can_close (operation->dialog, !busy);
  gtk_widget_set_sensitive (operation->close, !busy);
  gtk_widget_set_visible (operation->running, busy);
  gtk_widget_set_visible (operation->result, !busy);
  if (!busy)
    {
      g_clear_handle_id (&operation->pulse, g_source_remove);
      show_result (operation, state);
      return;
    }
  gtk_widget_set_visible (operation->steps, FALSE);
  gtk_widget_set_visible (operation->eject, FALSE);
  const char *step = kobold_item_text (state, "step");
  kobold_set_label (operation->step, *step != '\0' ? step : _ ("Starting…"));
  gint64 total = kobold_item_number (state, "total");
  gint64 done = kobold_item_number (state, "done");
  if (total > 0)
    {
      g_clear_handle_id (&operation->pulse, g_source_remove);
      gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR (operation->bar), CLAMP ((double) done / (double) total, 0, 1));
      g_autofree char *current = g_strdup_printf ("%" G_GINT64_FORMAT, MIN (done + 1, total));
      g_autofree char *last = g_strdup_printf ("%" G_GINT64_FORMAT, total);
      g_autofree char *position = kobold_format (C_ ("@info progress", "Step %1 of %2"), current, last, NULL);
      kobold_set_optional_label (operation->position, position);
    }
  else
    {
      if (operation->pulse == 0)
        operation->pulse = g_timeout_add (120, pulse, operation);
      kobold_set_optional_label (operation->position, "");
    }
}

static void
steps_toggled (AdwDialog *dialog)
{
  Operation *operation = g_object_get_data (G_OBJECT (dialog), "kobold-operation");
  kobold_app_set_show_series_steps (operation->app, !gtk_check_button_get_active (GTK_CHECK_BUTTON (operation->hide_steps)));
}

static void
eject_clicked (AdwDialog *dialog)
{
  Operation *operation = g_object_get_data (G_OBJECT (dialog), "kobold-operation");
  kobold_app_eject_kobo (operation->app, kobold_item_text (kobold_app_get_state (operation->app, KOBOLD_TOPIC_KOBO), "serial"));
  adw_dialog_close (dialog);
}

static GtkWidget *
make_log (Operation *operation)
{
  operation->log = gtk_text_view_new ();
  gtk_text_view_set_editable (GTK_TEXT_VIEW (operation->log), FALSE);
  gtk_text_view_set_cursor_visible (GTK_TEXT_VIEW (operation->log), FALSE);
  gtk_text_view_set_wrap_mode (GTK_TEXT_VIEW (operation->log), GTK_WRAP_WORD_CHAR);
  gtk_text_view_set_left_margin (GTK_TEXT_VIEW (operation->log), 9);
  gtk_text_view_set_right_margin (GTK_TEXT_VIEW (operation->log), 9);
  gtk_text_view_set_top_margin (GTK_TEXT_VIEW (operation->log), 9);
  gtk_text_view_set_bottom_margin (GTK_TEXT_VIEW (operation->log), 9);
  gtk_text_view_set_accepts_tab (GTK_TEXT_VIEW (operation->log), FALSE);
  gtk_accessible_update_property (GTK_ACCESSIBLE (operation->log), GTK_ACCESSIBLE_PROPERTY_LABEL, C_ ("@action:button", "Details"), -1);
  GtkTextBuffer *buffer = gtk_text_view_get_buffer (GTK_TEXT_VIEW (operation->log));
  gtk_text_buffer_create_tag (buffer, "line", NULL);
  gtk_text_buffer_create_tag (buffer, "header", "weight", PANGO_WEIGHT_BOLD, NULL);
  gtk_text_buffer_create_tag (buffer, "warning", "style", PANGO_STYLE_ITALIC, NULL);
  gtk_text_buffer_create_tag (buffer, "error", "weight", PANGO_WEIGHT_BOLD, "style", PANGO_STYLE_ITALIC, NULL);
  GtkWidget *scrolled = gtk_scrolled_window_new ();
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scrolled), operation->log);
  gtk_widget_set_size_request (scrolled, -1, 220);
  gtk_widget_set_margin_top (scrolled, 6);
  gtk_widget_add_css_class (scrolled, "card");
  gtk_widget_set_overflow (scrolled, GTK_OVERFLOW_HIDDEN);
  return scrolled;
}

AdwDialog *
kobold_show_operation (GtkWidget *parent, KoboldApp *app)
{
  Operation *operation = g_new0 (Operation, 1);
  operation->app = g_object_ref (app);
  operation->dialog = adw_dialog_new ();
  g_object_set_data_full (G_OBJECT (operation->dialog), "kobold-operation", operation, operation_free);
  adw_dialog_set_content_width (operation->dialog, 520);

  operation->step = gtk_label_new (NULL);
  gtk_label_set_xalign (GTK_LABEL (operation->step), 0);
  gtk_label_set_ellipsize (GTK_LABEL (operation->step), PANGO_ELLIPSIZE_MIDDLE);
  operation->bar = gtk_progress_bar_new ();
  gtk_accessible_update_relation (GTK_ACCESSIBLE (operation->bar), GTK_ACCESSIBLE_RELATION_LABELLED_BY, operation->step, NULL, -1);
  operation->position = kobold_note ("");
  gtk_widget_add_css_class (operation->position, "caption");
  operation->running = gtk_box_new (GTK_ORIENTATION_VERTICAL, 9);
  gtk_box_append (GTK_BOX (operation->running), operation->step);
  gtk_box_append (GTK_BOX (operation->running), operation->bar);
  gtk_box_append (GTK_BOX (operation->running), operation->position);

  operation->result_icon = gtk_image_new ();
  gtk_widget_set_valign (operation->result_icon, GTK_ALIGN_START);
  operation->result_text = kobold_note ("");
  gtk_widget_remove_css_class (operation->result_text, "dimmed");
  gtk_label_set_selectable (GTK_LABEL (operation->result_text), TRUE);
  gtk_widget_set_hexpand (operation->result_text, TRUE);
  operation->result = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_box_append (GTK_BOX (operation->result), operation->result_icon);
  gtk_box_append (GTK_BOX (operation->result), operation->result_text);

  /* The Kobo groups books by series only once it has imported them, after it is ejected. */
  operation->steps = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  GtkWidget *heading = kobold_note (_ ("One more step to group the new books by series"));
  gtk_widget_remove_css_class (heading, "dimmed");
  gtk_widget_add_css_class (heading, "heading");
  gtk_box_append (GTK_BOX (operation->steps), heading);
  gtk_box_append (GTK_BOX (operation->steps), kobold_note (_ ("The Kobo sorts books into series only after adding them to its library, which it does once ejected.")));
  for (guint i = 0; i < G_N_ELEMENTS (operation->step_texts); i++)
    {
      operation->step_texts[i] = kobold_note ("");
      gtk_widget_remove_css_class (operation->step_texts[i], "dimmed");
      gtk_box_append (GTK_BOX (operation->steps), operation->step_texts[i]);
    }
  operation->hide_steps = gtk_check_button_new_with_label (C_ ("@option:check", "Do not show these steps again"));
  g_signal_connect_object (operation->hide_steps, "toggled", G_CALLBACK (steps_toggled), operation->dialog, G_CONNECT_SWAPPED);
  gtk_box_append (GTK_BOX (operation->steps), operation->hide_steps);

  operation->details = gtk_expander_new (C_ ("@action:button", "Details"));
  gtk_expander_set_child (GTK_EXPANDER (operation->details), make_log (operation));
  g_signal_connect_object (operation->details, "notify::expanded", G_CALLBACK (details_toggled), operation->dialog, G_CONNECT_SWAPPED);

  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 18);
  gtk_widget_set_margin_start (box, 18);
  gtk_widget_set_margin_end (box, 18);
  gtk_widget_set_margin_top (box, 6);
  gtk_widget_set_margin_bottom (box, 18);
  gtk_box_append (GTK_BOX (box), operation->running);
  gtk_box_append (GTK_BOX (box), operation->result);
  gtk_box_append (GTK_BOX (box), operation->steps);
  gtk_box_append (GTK_BOX (box), operation->details);
  GtkWidget *scrolled = gtk_scrolled_window_new ();
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_propagate_natural_height (GTK_SCROLLED_WINDOW (scrolled), TRUE);
  gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scrolled), box);

  GtkWidget *header = adw_header_bar_new ();
  adw_header_bar_set_show_start_title_buttons (ADW_HEADER_BAR (header), FALSE);
  adw_header_bar_set_show_end_title_buttons (ADW_HEADER_BAR (header), FALSE);
  operation->close = gtk_button_new_with_label (C_ ("@action:button", "Close"));
  g_signal_connect_object (operation->close, "clicked", G_CALLBACK (close_dialog), operation->dialog, G_CONNECT_SWAPPED);
  adw_header_bar_pack_end (ADW_HEADER_BAR (header), operation->close);
  operation->eject = gtk_button_new_with_label (C_ ("@action:button", "Eject Now"));
  g_signal_connect_object (operation->eject, "clicked", G_CALLBACK (eject_clicked), operation->dialog, G_CONNECT_SWAPPED);
  adw_header_bar_pack_start (ADW_HEADER_BAR (header), operation->eject);
  GtkWidget *view = adw_toolbar_view_new ();
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), header);
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), scrolled);
  adw_dialog_set_child (operation->dialog, view);

  kobold_watch (app, KOBOLD_TOPIC_OPERATION, update_operation, operation->dialog);
  kobold_watch (app, KOBOLD_TOPIC_LOG, update_log, operation->dialog);
  update_log (operation->dialog);
  update_operation (operation->dialog);
  adw_dialog_present (operation->dialog, parent);
  return operation->dialog;
}

/* --- The checks --- */

typedef struct
{
  KoboldApp *app;
  GtkWidget *group;
  GPtrArray *rows;
  GtkWidget *again;
  GtkWidget *spinner;
} Checks;

static void
checks_free (gpointer data)
{
  Checks *checks = data;
  g_object_unref (checks->app);
  g_ptr_array_unref (checks->rows);
  g_free (checks);
}

static void
update_checks (gpointer dialog)
{
  static const char *const icons[] = { "object-select-symbolic", "dialog-warning-symbolic", "dialog-error-symbolic" };
  static const char *const classes[] = { "success", "warning", "error" };
  Checks *checks = g_object_get_data (G_OBJECT (dialog), "kobold-checks");
  gboolean running = kobold_item_flag (kobold_app_get_state (checks->app, KOBOLD_TOPIC_CHECKS), "running");
  gtk_widget_set_sensitive (checks->again, !running);
  gtk_widget_set_visible (checks->spinner, running);
  for (guint i = 0; i < checks->rows->len; i++)
    adw_preferences_group_remove (ADW_PREFERENCES_GROUP (checks->group), g_ptr_array_index (checks->rows, i));
  g_ptr_array_set_size (checks->rows, 0);
  const char *const levels[] = { _ ("Good"), _ ("Warning"), _ ("Problem") };
  g_autoptr (KoboldList) list = kobold_app_get (checks->app, KOBOLD_TOPIC_DIAGNOSTICS);
  for (guint i = 0; i < kobold_list_size (list); i++)
    {
      const KoboldItem *check = kobold_list_get (list, i);
      gint64 level = CLAMP (kobold_item_number (check, "level"), 0, 2);
      GtkWidget *row = adw_action_row_new ();
      kobold_row_texts (row, kobold_item_text (check, "message"), kobold_item_text (check, "hint"));
      adw_action_row_set_title_lines (ADW_ACTION_ROW (row), 0);
      adw_action_row_set_subtitle_selectable (ADW_ACTION_ROW (row), TRUE);
      GtkWidget *icon = gtk_image_new_from_icon_name (icons[level]);
      gtk_widget_add_css_class (icon, classes[level]);
      kobold_name_widget (icon, levels[level]);
      adw_action_row_add_prefix (ADW_ACTION_ROW (row), icon);
      adw_preferences_group_add (ADW_PREFERENCES_GROUP (checks->group), row);
      g_ptr_array_add (checks->rows, row);
    }
}

static void
again_clicked (AdwDialog *dialog)
{
  kobold_app_run_checks (((Checks *) g_object_get_data (G_OBJECT (dialog), "kobold-checks"))->app);
}

void
kobold_show_diagnostics (GtkWidget *parent, KoboldApp *app)
{
  Checks *checks = g_new0 (Checks, 1);
  checks->app = g_object_ref (app);
  checks->rows = g_ptr_array_new ();
  AdwDialog *dialog = adw_dialog_new ();
  g_object_set_data_full (G_OBJECT (dialog), "kobold-checks", checks, checks_free);
  adw_dialog_set_title (dialog, C_ ("@title", "Diagnostics"));
  adw_dialog_set_content_width (dialog, 560);
  adw_dialog_set_content_height (dialog, 560);

  GtkWidget *header = adw_header_bar_new ();
  checks->again = kobold_icon_button ("view-refresh-symbolic", C_ ("@action:button", "Run Again"));
  g_signal_connect_object (checks->again, "clicked", G_CALLBACK (again_clicked), dialog, G_CONNECT_SWAPPED);
  adw_header_bar_pack_start (ADW_HEADER_BAR (header), checks->again);
  checks->spinner = adw_spinner_new ();
  gtk_accessible_update_property (GTK_ACCESSIBLE (checks->spinner), GTK_ACCESSIBLE_PROPERTY_LABEL, _ ("Checking…"), -1);
  adw_header_bar_pack_start (ADW_HEADER_BAR (header), checks->spinner);
  checks->group = kobold_group (NULL, NULL);
  GtkWidget *page = adw_preferences_page_new ();
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (checks->group));
  GtkWidget *view = adw_toolbar_view_new ();
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), header);
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), page);
  adw_dialog_set_child (dialog, view);

  kobold_watch (app, KOBOLD_TOPIC_DIAGNOSTICS, update_checks, dialog);
  kobold_watch (app, KOBOLD_TOPIC_CHECKS, update_checks, dialog);
  update_checks (dialog);
  kobold_app_run_checks (app);
  adw_dialog_present (dialog, parent);
}
