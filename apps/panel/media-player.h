#ifndef MOTHERSHIP_MEDIA_PLAYER_H
#define MOTHERSHIP_MEDIA_PLAYER_H

#include <gtk/gtk.h>

#define MEDIA_FULL_WIDTH 396
#define MEDIA_BANDS 24

void media_player_init(GtkOverlay *root, GtkFixed *dock, void (*toggle)(void), void (*changed)(void));
void media_player_changed(void);
void media_player_error(guint id);
void media_player_levels(guint generation, const double *levels);
void media_player_art(guint generation, const guint8 *bytes, gsize length);
GtkWidget *media_player_widget(void);
GtkWidget *media_player_opener(void);
GtkWidget *media_player_strip(void);
gboolean media_player_visible(void);
gboolean media_player_open(void);
gboolean media_player_close(void);
int media_player_width(int room, int reserve, gboolean full);
int media_player_tray_width(void);
void media_player_place(int x, int width);
void media_player_layout(int output_width, int output_height, int center, int bottom);

#endif
