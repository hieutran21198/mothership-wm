#ifndef MOTHERSHIP_SYSTEM_TRAY_H
#define MOTHERSHIP_SYSTEM_TRAY_H
#include <gtk/gtk.h>
#include "../../internal/wayland/map-tray-frame.h"

void system_tray_init(GtkOverlay *root,void (*updated)(void),gboolean (*open_panel)(void));
void system_tray_connect(const char *address);
void system_tray_disconnect(void);
gboolean system_tray_has_items(void);
GtkWidget *system_tray_widget(void);
GtkWidget *system_tray_map_button(void);
GtkWidget *system_tray_strip(void);
void system_tray_restore_focus(void);
void system_tray_map_region(cairo_region_t *region,GtkWidget *root);
void system_tray_place(int height,
	struct map_frame_box frame,enum map_tray_corner corner,gboolean motion);
gboolean system_tray_open(void);
gboolean system_tray_close(void);

#endif
