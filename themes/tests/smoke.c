#include <gtk/gtk.h>

typedef struct {
    GtkWidget *window;
    GtkWidget *popover;
    GMainLoop *loop;
    gboolean analog;
    gboolean atlas;
    gboolean passed;
} Check;

static gboolean has_signal(const guint8 *pixels, gsize stride, int width, int height, gboolean atlas) {
    for (int y = 0; y < height; y++) {
        const guint8 *pixel = pixels + y * stride;
        for (int x = 0; x < width; x++, pixel += 4) {
            if (pixel[0] == (atlas?0xc4:0x6c) && pixel[1] == (atlas?0xad:0xc3) && pixel[2] == (atlas?0x75:0xcc))
                return TRUE;
        }
    }
    return FALSE;
}

static GdkTexture *render_widget(GtkWidget *widget) {
    const int width = gtk_widget_get_width(widget);
    const int height = gtk_widget_get_height(widget);
    g_autoptr(GdkPaintable) paintable = gtk_widget_paintable_new(widget);
    GtkSnapshot *snapshot = gtk_snapshot_new();
    gdk_paintable_snapshot(paintable, snapshot, width, height);
    g_autoptr(GskRenderNode) node = gtk_snapshot_free_to_node(snapshot);
    if (!node)
        return NULL;

    graphene_rect_t bounds = GRAPHENE_RECT_INIT(0, 0, width, height);
    GskRenderer *renderer = gtk_native_get_renderer(gtk_widget_get_native(widget));
    return gsk_renderer_render_texture(renderer, node, &bounds);
}

static gboolean check_popup(GtkWidget *popover, gboolean atlas) {
    g_autoptr(GdkTexture) texture = render_widget(popover);
    if (!texture) {
        g_printerr("GTK did not render the open menu\n");
        return FALSE;
    }

    GdkTextureDownloader *download = gdk_texture_downloader_new(texture);
    gdk_texture_downloader_set_format(download, GDK_MEMORY_R8G8B8A8);
    gsize stride;
    g_autoptr(GBytes) bytes = gdk_texture_downloader_download_bytes(download, &stride);
    gdk_texture_downloader_free(download);
    const guint8 *pixels = g_bytes_get_data(bytes, NULL);
    const int width = gdk_texture_get_width(texture);
    const int height = gdk_texture_get_height(texture);

    /* The top band contains the arrow. Its left and right margins must
     * let the application underneath show through. */
    const guint8 *top_left = pixels + 2 * stride + 2 * 4;
    const guint8 *top_right = pixels + 2 * stride + (width - 3) * 4;
    const guint8 *body = pixels + (height / 2) * stride + 3 * 4;
    const gboolean passed = top_left[3] == 0 && top_right[3] == 0 &&
        body[0] == (atlas ? 0x30 : 0x10) && body[1] == (atlas ? 0x38 : 0x1e) && body[2] == (atlas ? 0x2f : 0x2c) && body[3] == 0xff;
    if (!passed)
        g_printerr("Menu margins have alpha %u/%u and menu body is #%02x%02x%02x%02x\n",top_left[3],top_right[3],body[0],body[1],body[2],body[3]);
    return passed;
}

static gboolean check_open_menu(gpointer data) {
    Check *check = data;
    check->passed = check_popup(check->popover, check->atlas) && check->passed;
    g_main_loop_quit(check->loop);
    return G_SOURCE_REMOVE;
}

static gboolean check_frame(gpointer data) {
    Check *check = data;
    g_autoptr(GdkTexture) texture = render_widget(check->window);
    if (texture) {
        const int width = gdk_texture_get_width(texture);
        const int height = gdk_texture_get_height(texture);
        GdkTextureDownloader *download = gdk_texture_downloader_new(texture);
        gdk_texture_downloader_set_format(download, GDK_MEMORY_R8G8B8A8);
        gsize stride;
        GBytes *pixels = gdk_texture_downloader_download_bytes(download, &stride);
        const guint8 *corner = g_bytes_get_data(pixels, NULL);
        gboolean themed = corner[0] == (check->atlas ? 0x1a : 0x0b) && corner[1] == (check->atlas ? 0x20 : 0x16) &&
            corner[2] == (check->atlas ? 0x1f : 0x21) && corner[3] == 0xff;
        check->passed = themed == check->analog;
        if (!check->passed) {
            g_printerr("Unexpected window color #%02x%02x%02x%02x\n",
                corner[0], corner[1], corner[2], corner[3]);
        }
        if (check->analog && !has_signal(corner, stride, width, height,check->atlas)) {
            g_printerr("Marked scale did not render the theme's signal color\n");
            check->passed = FALSE;
        }

        g_bytes_unref(pixels);
        gdk_texture_downloader_free(download);
    } else {
        g_printerr("GTK did not render a window frame\n");
    }

    if (check->analog) {
        gtk_popover_popup(GTK_POPOVER(check->popover));
        g_timeout_add(175, check_open_menu, check);
    } else {
        g_main_loop_quit(check->loop);
    }
    return G_SOURCE_REMOVE;
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    if (!gtk_init_check()) {
        g_printerr("theme:test needs a GTK display. Run it under Xvfb for an isolated check.\n");
        return 2;
    }

    g_object_set(gtk_settings_get_default(), "gtk-enable-animations", FALSE, NULL);
    const gboolean atlas=g_str_has_prefix(argv[1],"atlas");
    const gboolean framed = g_str_equal(argv[1], "framed")||g_str_equal(argv[1],"atlas-framed");
    const gboolean analog = atlas || framed || g_str_equal(argv[1], "analog");
    if (analog) {
        GtkInterfaceColorScheme scheme;
        g_object_get(gtk_settings_get_default(), "gtk-interface-color-scheme", &scheme, NULL);
        if (scheme != GTK_INTERFACE_COLOR_SCHEME_DARK) {
            g_printerr("Expected GTK to report a dark appearance\n");
            return 1;
        }
    }
    if (framed) {
        g_autofree char *layout = NULL;
        g_object_get(gtk_settings_get_default(), "gtk-decoration-layout", &layout, NULL);
        if (g_strcmp0(layout, ":") != 0) {
            g_printerr("The Framed theme did not load its empty window-button layout\n");
            return 1;
        }
    }

    GtkWidget *window = gtk_window_new();
    gtk_window_set_decorated(GTK_WINDOW(window), FALSE);
    gtk_window_set_default_size(GTK_WINDOW(window), 320, 280);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    gtk_widget_set_margin_top(box, 16);
    gtk_widget_set_margin_bottom(box, 16);
    gtk_window_set_child(GTK_WINDOW(window), box);

    const char *const devices[] = { "Built-in audio", "HDMI audio", NULL };
    GtkWidget *dropdown = gtk_drop_down_new_from_strings(devices);
    gtk_box_append(GTK_BOX(box), dropdown);
    GtkWidget *slider = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 1);
    gtk_scale_add_mark(GTK_SCALE(slider), 25, GTK_POS_BOTTOM, NULL);
    gtk_range_set_value(GTK_RANGE(slider), 41);
    gtk_box_append(GTK_BOX(box), slider);
    GtkWidget *checkbutton = gtk_check_button_new_with_label("Show inactive devices");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(checkbutton), TRUE);
    gtk_box_append(GTK_BOX(box), checkbutton);
    GtkWidget *toggle = gtk_switch_new();
    gtk_widget_set_halign(toggle, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(box), toggle);
    gtk_box_append(GTK_BOX(box), gtk_entry_new());

    GtkWidget *menu_button = gtk_menu_button_new();
    gtk_menu_button_set_label(GTK_MENU_BUTTON(menu_button), "Options");
    gtk_box_prepend(GTK_BOX(box), menu_button);
    g_autoptr(GMenu) menu = g_menu_new();
    g_menu_append(menu, "Preferences", "app.preferences");
    GtkWidget *popover = gtk_popover_menu_new_from_model(G_MENU_MODEL(menu));
    gtk_popover_set_autohide(GTK_POPOVER(popover), FALSE);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(menu_button), popover);

    gtk_window_present(GTK_WINDOW(window));
    gtk_window_set_focus(GTK_WINDOW(window), dropdown);
    gtk_window_set_focus_visible(GTK_WINDOW(window), TRUE);

    Check check = {
        .window = window,
        .popover = popover,
        .loop = g_main_loop_new(NULL, FALSE),
        .atlas = atlas, .analog = analog,
    };
    g_timeout_add(275, check_frame, &check);
    g_main_loop_run(check.loop);
    g_main_loop_unref(check.loop);
    gtk_window_destroy(GTK_WINDOW(window));
    return check.passed ? 0 : 1;
}
