#ifndef MOTHERSHIP_THEME_SWITCHER_H
#define MOTHERSHIP_THEME_SWITCHER_H

#include <gtk/gtk.h>
#include <stdint.h>

void theme_switcher_init(GtkOverlay *,void (*closed)(void));
gboolean theme_switcher_open(void);
gboolean theme_switcher_visible(void);
GtkWidget *theme_switcher_widget(void);
void theme_switcher_layout(int width,int height,int bottom);
void theme_switcher_cancel(void);
gboolean theme_switcher_key(guint key,GdkModifierType);
void theme_switcher_result(uint32_t serial,const char *error);
void theme_switcher_disconnected(void);
void theme_switcher_add(const char *name,const char *description,gboolean machined,
	unsigned metal,unsigned glass,unsigned edge,unsigned focus,const unsigned char *png,size_t size);

#endif
