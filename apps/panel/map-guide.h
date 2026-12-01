#ifndef MOTHERSHIP_MAP_GUIDE_H
#define MOTHERSHIP_MAP_GUIDE_H
#include <gtk/gtk.h>

// Home keys with captions: W Default, / Slash, , Settings, R Reload,
// N Notices, L Missions, D Systems; W only with the Default Node enabled.
// One glass strip in the tag shape, 26 logical px tall, wrapping into rows
// 22 px apart when the keys do not fit on one.
enum { HOME_GUIDE_STRIP_HEIGHT=26, HOME_GUIDE_ROW_PITCH=22 };
static inline int home_guide_items(gboolean default_node) { return default_node?7:6; }
// Strip width within available logical px; 0 when two keys do not fit on a row.
int home_guide_width(int available,gboolean default_node);
int home_guide_height(int width,gboolean default_node);
void guide_key_face(cairo_t *,double width,double height,double cut,gboolean active);
void home_guide_draw(cairo_t *,int width,gboolean default_node);
void slash_guide_draw(cairo_t *,int);
void slash_term_draw(cairo_t *,PangoLayout *,int width,int height,int pad,gboolean module,gboolean marked);
void notification_log_guide_draw(cairo_t *,int);
void mission_log_guide_draw(cairo_t *,int);
void readout_board_guide_draw(cairo_t *,int,gboolean calendar);
#endif
