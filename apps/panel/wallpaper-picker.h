#ifndef MOTHERSHIP_WALLPAPER_PICKER_H
#define MOTHERSHIP_WALLPAPER_PICKER_H

#include <gtk/gtk.h>

// The Home Wallpaper board. The Panel's Go side owns the draft, folder scan
// and decoding; this file owns the widgets and keyboard.
void wallpaper_picker_init(GtkOverlay *,void (*closed)(void));
gboolean wallpaper_picker_open(void);
gboolean wallpaper_picker_visible(void);
// TRUE while the folder chooser holds focus, so the board stays open.
gboolean wallpaper_picker_browsing(void);
GtkWidget *wallpaper_picker_widget(void);
void wallpaper_picker_layout(int width,int height,int bottom);
void wallpaper_picker_cancel(void);
gboolean wallpaper_picker_key(guint key,GdkModifierType);

// The private application bus that serves the session FileChooser portal.
void wallpaper_picker_set_bus(const char *address);

// Go → board.
void wallpaper_picker_reset(const char *dir);
void wallpaper_picker_add(const char *name,const char *kind);
void wallpaper_picker_thumbnail(int index,const unsigned char *bgra,int w,int h);
struct wallpaper_picker_state {
	int source; // 0 pack default, 1 single, 2 slideshow
	int contain,video,interval,order,selected,current,paused,can_apply;
	const char *meta,*message,*readout;
};
void wallpaper_picker_state(const struct wallpaper_picker_state *);

#endif
