#ifndef MOTHERSHIP_CARD_MENU_H
#define MOTHERSHIP_CARD_MENU_H
#include <gtk/gtk.h>
#include <stdint.h>

// Window actions for one Node preview card or +N grid tile: a small analog
// menu above the dock. The caller owns keyboard mode and the input region;
// closed runs whenever an open menu goes away.
void card_menu_init(GtkOverlay *root,void (*closed)(void));
// The box is the card in logical output coordinates. The menu centers on
// it, clamped to the output, with its bottom edge at bottom.
gboolean card_menu_open(uint64_t id,int x,int y,int w,int h,gboolean pinned,
	const char *title,const char *app_id,int output_width,int bottom);
void card_menu_layout(int output_width,int bottom);
gboolean card_menu_close(void);
gboolean card_menu_visible(void);
uint64_t card_menu_target(void);
GtkWidget *card_menu_widget(void);
gboolean card_menu_key(guint key,GdkModifierType mods);
// Filled by Go while Move to Node… builds its rows.
void card_menu_add_destination(const char *node,const char *label,const char *status,int enabled);
#endif
