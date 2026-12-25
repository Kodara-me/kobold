// SPDX-License-Identifier: MIT

#pragma once

#include "kobold-list.h"

#include <functional>
#include <string>

// Finds and uses the widgets of a window, as a user would.
namespace Kobold::Testing
{

// The first widget under root that matches, root included, among those that can be seen.
inline GtkWidget *findWidget(GtkWidget *root, const std::function<bool(GtkWidget *)> &matches)
{
    if (!root || !gtk_widget_get_visible(root)) {
        return nullptr;
    }
    if (matches(root)) {
        return root;
    }
    for (GtkWidget *child = gtk_widget_get_first_child(root); child; child = gtk_widget_get_next_sibling(child)) {
        if (GtkWidget *const found = findWidget(child, matches)) {
            return found;
        }
    }
    return nullptr;
}

inline GtkWidget *findNamed(GtkWidget *root, const std::string &name)
{
    return findWidget(root, [&name](GtkWidget *widget) {
        return name == gtk_widget_get_name(widget);
    });
}

// A button on the screen, by its text or by the tooltip that names it.
inline GtkWidget *findButton(GtkWidget *root, const std::string &name)
{
    return findWidget(root, [&name](GtkWidget *widget) {
        if (!GTK_IS_BUTTON(widget) || !gtk_widget_get_mapped(widget)) {
            return false;
        }
        const char *const tooltip = gtk_widget_get_tooltip_text(widget);
        return name == (tooltip ? tooltip : "") || findWidget(widget, [&name](GtkWidget *label) {
            return GTK_IS_LABEL(label) && name == gtk_label_get_text(GTK_LABEL(label));
        });
    });
}

// A row of a long list, by its title.
inline GtkWidget *findListRow(GtkWidget *root, const std::string &title)
{
    return findWidget(root, [&title](GtkWidget *widget) {
        return KOBOLD_IS_ROW_VIEW(widget) && findWidget(widget, [&title](GtkWidget *label) {
            return GTK_IS_LABEL(label) && title == gtk_label_get_text(GTK_LABEL(label));
        });
    });
}

inline GtkWidget *findLabel(GtkWidget *root, const std::string &text)
{
    return findWidget(root, [&text](GtkWidget *widget) {
        return GTK_IS_LABEL(widget) && std::string(gtk_label_get_text(GTK_LABEL(widget))).find(text) != std::string::npos;
    });
}

inline GtkWidget *findRow(GtkWidget *root, const std::string &title)
{
    return findWidget(root, [&title](GtkWidget *widget) {
        return ADW_IS_PREFERENCES_ROW(widget) && title == adw_preferences_row_get_title(ADW_PREFERENCES_ROW(widget));
    });
}

// False when it cannot be clicked.
inline bool click(GtkWidget *button)
{
    if (!button || !gtk_widget_is_sensitive(button)) {
        return false;
    }
    g_signal_emit_by_name(button, "clicked");
    return true;
}

// Saves what a window shows as a PNG file.
inline bool saveWindow(GtkWidget *window, const std::string &path)
{
    GdkPaintable *const paintable = gtk_widget_paintable_new(window);
    const int width = gtk_widget_get_width(window);
    const int height = gtk_widget_get_height(window);
    GtkSnapshot *const snapshot = gtk_snapshot_new();
    gdk_paintable_snapshot(paintable, GDK_SNAPSHOT(snapshot), width, height);
    GskRenderNode *const node = gtk_snapshot_free_to_node(snapshot);
    g_object_unref(paintable);
    if (!node) {
        return false;
    }
    const graphene_rect_t area = GRAPHENE_RECT_INIT(0, 0, float(width), float(height));
    GdkTexture *const texture = gsk_renderer_render_texture(gtk_native_get_renderer(GTK_NATIVE(window)), node, &area);
    const bool saved = gdk_texture_save_to_png(texture, path.c_str());
    g_object_unref(texture);
    gsk_render_node_unref(node);
    return saved;
}

} // namespace Kobold::Testing
