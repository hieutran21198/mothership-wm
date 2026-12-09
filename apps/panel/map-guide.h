#ifndef MOTHERSHIP_MAP_GUIDE_H
#define MOTHERSHIP_MAP_GUIDE_H
#include <gtk/gtk.h>

// Home keys with captions, for what applies now. Nothing selected: / Slash,
// Tab Fleet, 2–9 Connect, C Comms (where Comms exists), ? Keys. A ship
// selected: ↵ Connect, Space Detail, / Slash, Esc Clear.
// One glass strip in the tag shape, 26 logical px tall, wrapping into rows
// 22 px apart when the keys do not fit on one.
enum { HOME_GUIDE_STRIP_HEIGHT=26, HOME_GUIDE_ROW_PITCH=22 };
enum { HOME_GUIDE_SHIP=1, HOME_GUIDE_COMMS=2 };
// Strip width within available logical px; 0 when two keys do not fit on a row.
int home_guide_width(int available,int context);
int home_guide_height(int width,int context);
void guide_key_face(cairo_t *,double width,double height,double cut,gboolean active);
void home_guide_draw(cairo_t *,int width,int context);
void slash_guide_draw(cairo_t *,int);
void slash_term_draw(cairo_t *,PangoLayout *,int width,int height,int sep,gboolean module,gboolean marked);
void slash_pocket_draw(cairo_t *,PangoLayout *,int size,double cut);
void slash_enter_draw(cairo_t *,PangoLayout *,int width,int height,gboolean live);
void notification_log_guide_draw(cairo_t *,int);
void notification_log_close_guide_draw(cairo_t *,int);
void mission_log_guide_draw(cairo_t *,int);
void readout_board_guide_draw(cairo_t *,int,gboolean calendar);
void load_bay_guide_draw(cairo_t *,int width,gboolean apps);
#endif
