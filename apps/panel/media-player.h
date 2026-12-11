#ifndef MOTHERSHIP_MEDIA_PLAYER_H
#define MOTHERSHIP_MEDIA_PLAYER_H

#include <gtk/gtk.h>

// The full tray starts at MEDIA_FULL_WIDTH and grows slightly on wide outputs.
#define MEDIA_FULL_WIDTH 424
#define MEDIA_BANDS 24
// A level frame holds MEDIA_BANDS bands, then the sub-bass level and the
// strength of a kick that started in that hop.
#define MEDIA_SUB MEDIA_BANDS
#define MEDIA_KICK (MEDIA_BANDS + 1)

void media_player_init(GtkOverlay *root, GtkFixed *dock, void (*toggle)(void), void (*changed)(void));
void media_player_context(gboolean home, const char *node);
void media_player_changed(void);
// The keyboard-focused window shows a media deck: hide Now Playing.
void media_player_deck_focus(gboolean focused);
void media_player_error(guint id);
void media_player_levels(guint generation, const double *levels);
void media_player_art(guint generation, const guint8 *bytes, gsize length);
GtkWidget *media_player_widget(void);
GtkWidget *media_player_opener(void);
GtkWidget *media_player_strip(void);
gboolean media_player_visible(void);
gboolean media_player_open(void);
gboolean media_player_close(void);
gboolean media_player_transport(const char *action);
int media_player_width(gboolean node, int output, int spare, int shareable);
int media_player_tray_width(void);
void media_player_place(int x, int width);
void media_player_layout(int output_width, int output_height, int center, int bottom);

#endif
