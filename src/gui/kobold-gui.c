/* SPDX-License-Identifier: MIT */

#include "kobold-window.h"

#include <stdlib.h>

static void
start_up (GtkApplication *application, gpointer data)
{
  kobold_gui_add_style ();
  kobold_window_set_shortcuts (application);
}

static void
activate (GtkApplication *application, gpointer data)
{
  GtkWindow *window = gtk_application_get_active_window (application);
  if (window == NULL)
    {
      g_autofree char *icons = kobold_icons_folder ();
      g_autoptr (KoboldApp) app = kobold_app_new (icons);
      window = GTK_WINDOW (kobold_window_new (application, app));
      kobold_app_start (app);
    }
  gtk_window_present (window);
}

int
main (int argc, char **argv)
{
  kobold_translations_setup ();
  g_set_application_name (_ ("Kobold"));
  g_autoptr (AdwApplication) application = adw_application_new ("me.kodara.kobold", G_APPLICATION_DEFAULT_FLAGS);
  g_application_set_version (G_APPLICATION (application), kobold_version ());
  g_signal_connect (application, "startup", G_CALLBACK (start_up), NULL);
  g_signal_connect (application, "activate", G_CALLBACK (activate), NULL);
  return g_application_run (G_APPLICATION (application), argc, argv);
}
