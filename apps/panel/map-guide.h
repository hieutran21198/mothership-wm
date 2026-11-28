#ifndef MOTHERSHIP_MAP_GUIDE_H
#define MOTHERSHIP_MAP_GUIDE_H
#include <gtk/gtk.h>

enum { HOME_GUIDE_CELL_WIDTH=23, HOME_GUIDE_ROW_HEIGHT=22, HOME_GUIDE_INSET=9 };
// Home keys: A W / , R N L D; W only with the Default Node enabled.
static inline int home_guide_items(gboolean default_node) { return default_node?7:6; }
int home_guide_height(int width,gboolean default_node);
void home_guide_draw(cairo_t *,int width,gboolean default_node);
void slash_guide_draw(cairo_t *,int);
void notification_log_guide_draw(cairo_t *,int);
void mission_log_guide_draw(cairo_t *,int);
#endif
