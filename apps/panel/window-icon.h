#ifndef MOTHERSHIP_PANEL_WINDOW_ICON_H
#define MOTHERSHIP_PANEL_WINDOW_ICON_H
#include <gtk/gtk.h>
// App icons for the compositor's tray cards. The compositor names a window's
// app ID and a pixel size; the Panel answers from its icon theme.
void window_icon_wanted(GtkWidget *widget,uint64_t id,const char *app,uint32_t pixels);
#endif
