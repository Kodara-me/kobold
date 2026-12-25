/* SPDX-License-Identifier: MIT */

#include "kobold-cover.h"

/* Covers kept in memory, so that scrolling back shows them at once. */
#define MAX_KEPT 400

struct _KoboldCover
{
  AdwBin parent_instance;
  KoboldApp *app;
  GtkWidget *stack;
  GtkWidget *picture;
  int height;
  char *address;
  char *stamp;
  GCancellable *cancellable;
  gboolean early; /* Asked before Komga could answer. */
};

G_DEFINE_FINAL_TYPE (KoboldCover, kobold_cover, ADW_TYPE_BIN)

static GHashTable *
kept_covers (void)
{
  static GHashTable *covers = NULL;
  if (covers == NULL)
    covers = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, g_object_unref);
  return covers;
}

static char *
cover_key (KoboldCover *self)
{
  return g_strdup_printf ("%d %s %s", self->height * gtk_widget_get_scale_factor (GTK_WIDGET (self)), self->stamp, self->address);
}

static void
show_texture (KoboldCover *self, GdkPaintable *texture)
{
  gtk_picture_set_paintable (GTK_PICTURE (self->picture), texture);
  gtk_stack_set_visible_child_name (GTK_STACK (self->stack), texture != NULL ? "picture" : "missing");
}

static gboolean
komga_ready (KoboldCover *self)
{
  return g_str_equal (kobold_item_text (kobold_app_get_state (self->app, KOBOLD_TOPIC_KOMGA), "state"), "ready");
}

static void load (KoboldCover *self);

static void
loaded (gpointer owner, GBytes *pixels, int width, int height)
{
  KoboldCover *self = owner;
  g_clear_object (&self->cancellable);
  if (pixels == NULL)
    {
      /* Komga became ready while the empty answer was on its way. */
      if (self->early && komga_ready (self))
        load (self);
      return;
    }
  GdkTexture *texture = gdk_memory_texture_new (width, height, GDK_MEMORY_R8G8B8, pixels, (gsize) width * 3);
  GHashTable *kept = kept_covers ();
  if (g_hash_table_size (kept) >= MAX_KEPT)
    g_hash_table_remove_all (kept);
  g_hash_table_replace (kept, cover_key (self), texture);
  show_texture (self, GDK_PAINTABLE (texture));
}

static void
load (KoboldCover *self)
{
  if (self->cancellable != NULL)
    g_cancellable_cancel (self->cancellable);
  g_clear_object (&self->cancellable);
  g_autofree char *key = cover_key (self);
  GdkPaintable *kept = g_hash_table_lookup (kept_covers (), key);
  show_texture (self, kept);
  if (kept != NULL || *self->address == '\0')
    return;
  self->early = !komga_ready (self);
  self->cancellable = g_cancellable_new ();
  kobold_app_load_cover (self->app, self->address, self->height * gtk_widget_get_scale_factor (GTK_WIDGET (self)), self->cancellable, self, loaded);
}

void
kobold_cover_set_address (KoboldCover *self, const char *address)
{
  if (g_str_equal (self->address, address))
    return;
  g_set_str (&self->address, address);
  load (self);
}

static void
update_stamp (gpointer data)
{
  KoboldCover *self = data;
  const char *stamp = kobold_item_text (kobold_app_get_state (self->app, KOBOLD_TOPIC_COVERS), "stamp");
  if (g_set_str (&self->stamp, stamp) && *self->address != '\0')
    load (self);
}

/* What was asked before Komga could answer is asked again. */
static void
update_komga (gpointer data)
{
  KoboldCover *self = data;
  gboolean missing = self->cancellable == NULL && *self->address != '\0' && gtk_picture_get_paintable (GTK_PICTURE (self->picture)) == NULL;
  if (missing && komga_ready (self))
    load (self);
}

static void
kobold_cover_dispose (GObject *object)
{
  KoboldCover *self = KOBOLD_COVER (object);
  if (self->cancellable != NULL)
    g_cancellable_cancel (self->cancellable);
  g_clear_object (&self->cancellable);
  g_clear_object (&self->app);
  G_OBJECT_CLASS (kobold_cover_parent_class)->dispose (object);
}

static void
kobold_cover_finalize (GObject *object)
{
  KoboldCover *self = KOBOLD_COVER (object);
  g_free (self->address);
  g_free (self->stamp);
  G_OBJECT_CLASS (kobold_cover_parent_class)->finalize (object);
}

static void
kobold_cover_class_init (KoboldCoverClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = kobold_cover_dispose;
  G_OBJECT_CLASS (klass)->finalize = kobold_cover_finalize;
}

static void
kobold_cover_init (KoboldCover *self)
{
  self->address = g_strdup ("");
  self->stamp = g_strdup ("");
}

GtkWidget *
kobold_cover_new (KoboldApp *app, int width, int height)
{
  KoboldCover *self = g_object_new (KOBOLD_TYPE_COVER, "accessible-role", GTK_ACCESSIBLE_ROLE_PRESENTATION, "valign", GTK_ALIGN_CENTER, NULL);
  self->app = g_object_ref (app);
  self->height = height;
  self->picture = gtk_picture_new ();
  gtk_picture_set_can_shrink (GTK_PICTURE (self->picture), TRUE);
  gtk_widget_set_overflow (self->picture, GTK_OVERFLOW_HIDDEN);
  gtk_widget_add_css_class (self->picture, "kobold-cover");
  /* As wide as the picture, not as the place it has. */
  gtk_widget_set_halign (self->picture, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (self->picture, GTK_ALIGN_CENTER);
  GtkWidget *missing = gtk_image_new_from_icon_name ("x-office-document-symbolic");
  gtk_image_set_pixel_size (GTK_IMAGE (missing), MIN (width, 48) / 2);
  gtk_widget_add_css_class (missing, "dimmed");
  self->stack = gtk_stack_new ();
  gtk_stack_add_named (GTK_STACK (self->stack), missing, "missing");
  gtk_stack_add_named (GTK_STACK (self->stack), self->picture, "picture");
  gtk_widget_set_size_request (self->stack, width, height);
  gtk_widget_set_overflow (self->stack, GTK_OVERFLOW_HIDDEN);
  adw_bin_set_child (ADW_BIN (self), self->stack);
  kobold_watch (app, KOBOLD_TOPIC_COVERS, update_stamp, self);
  kobold_watch (app, KOBOLD_TOPIC_KOMGA, update_komga, self);
  g_set_str (&self->stamp, kobold_item_text (kobold_app_get_state (app, KOBOLD_TOPIC_COVERS), "stamp"));
  return GTK_WIDGET (self);
}
