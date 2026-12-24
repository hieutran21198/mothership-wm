//go:build linux && cgo && panel

#define _GNU_SOURCE
#include "window-icon.h"
#include "map-pointer.h"
#include "map_hud.h"
#include <errno.h>
#include <sys/mman.h>
#include <unistd.h>

enum { ICON_PIXELS_MAX=128 };

static void theme_changed(GtkIconTheme *theme,gpointer data) {
	(void)theme;(void)data;
	map_pointer_refresh_window_icons();
}

static GtkIconPaintable *icon_for(GtkWidget *widget,GtkIconTheme *theme,const char *app,int pixels) {
	GtkIconPaintable *icon=map_hud_app_icon(widget,app,pixels,1);
	// The same generic icon as the Node callout's open apps.
	return icon?icon:gtk_icon_theme_lookup_icon(theme,"application-x-executable",NULL,pixels,1,GTK_TEXT_DIR_NONE,0);
}

static cairo_surface_t *icon_surface(GtkIconPaintable *icon,int pixels) {
	cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,pixels,pixels);
	GtkSnapshot *snapshot=gtk_snapshot_new();
	gdk_paintable_snapshot(GDK_PAINTABLE(icon),snapshot,pixels,pixels);
	GskRenderNode *node=gtk_snapshot_free_to_node(snapshot);
	if(node) {
		cairo_t *cr=cairo_create(surface);
		gsk_render_node_draw(node,cr);
		cairo_destroy(cr);
		gsk_render_node_unref(node);
	}
	cairo_surface_flush(surface);
	return surface;
}

static gboolean write_all(int fd,const guchar *data,size_t length) {
	while(length) {
		ssize_t n=write(fd,data,length);
		if(n<0 && errno==EINTR) continue;
		if(n<=0) return FALSE;
		data+=n;length-=(size_t)n;
	}
	return TRUE;
}

void window_icon_wanted(GtkWidget *widget,uint64_t id,const char *app,uint32_t pixels) {
	if(!widget || !id || !pixels || pixels>ICON_PIXELS_MAX) return;
	static GtkIconTheme *watched;
	GtkIconTheme *theme=gtk_icon_theme_get_for_display(gtk_widget_get_display(widget));
	if(watched!=theme) {
		watched=theme;
		g_signal_connect(theme,"changed",G_CALLBACK(theme_changed),NULL);
	}
	g_autoptr(GtkIconPaintable) icon=icon_for(widget,theme,app,(int)pixels);
	g_autofree char *name=map_hud_app_name(app);
	map_pointer_set_window_name(id,name);
	cairo_surface_t *surface=icon_surface(icon,(int)pixels);
	const int stride=cairo_image_surface_get_stride(surface);
	const guchar *data=cairo_image_surface_get_data(surface);
	int fd=memfd_create("mothership-window-icon",MFD_CLOEXEC);
	gboolean ok=fd>=0 && data;
	for(uint32_t y=0;ok && y<pixels;y++) ok=write_all(fd,data+(size_t)y*stride,(size_t)pixels*4);
	if(ok) map_pointer_set_window_icon(id,fd,pixels);
	if(fd>=0) close(fd);
	cairo_surface_destroy(surface);
}
