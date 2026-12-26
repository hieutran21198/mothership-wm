#ifndef MOTHERSHIP_RETAINED_PAINT_H
#define MOTHERSHIP_RETAINED_PAINT_H
#include <gtk/gtk.h>
#include "../../internal/wayland/map-tray-frame.h"
GdkTexture *wallpaper_image_texture(cairo_surface_t *);
GtkWidget *retained_wallpaper_new(cairo_surface_t *,gboolean contain,GtkWidget *fallback);
void retained_wallpaper_source(GtkWidget *,cairo_surface_t *,gboolean contain);
// Dissolve from the drawn wallpaper to image over ms, then stop drawing.
void retained_wallpaper_crossfade(GtkWidget *,cairo_surface_t *,gboolean contain,int ms);
void retained_wallpaper_update(GtkWidget *,gboolean frost,int margin,enum map_tray_corner);
void retained_wallpaper_fade_frost(GtkWidget *,gboolean frost,int margin,enum map_tray_corner,int ms);
GdkTexture *map_gl_frost_texture(GdkGLContext *, cairo_surface_t *);
GdkGLContext *map_gpu_context(GtkWidget *,const char *part);
#endif
