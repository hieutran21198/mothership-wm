//go:build linux && cgo && panel

#include <gtk/gtk.h>
#include <math.h>
#include "retained-paint.h"
#include "home-panel.h"
#include "shell-paint.h"
#include "../../internal/shellpaint/paint.h"

typedef struct {
	GtkWidget parent;
	GtkWidget *fallback;
	GdkGLContext *context;
	GdkTexture *texture,*blur;
	// The outgoing slide while a crossfade runs; cleared once it settles.
	GdkTexture *old_texture,*old_blur;
	gint64 fade_start;
	int fade_ms;
	guint fade_tick;
	gboolean old_contain;
	cairo_surface_t *image;
	GskPath *frame;
	int margin;
	int last_w,last_h,last_margin,last_gap;
	enum map_tray_corner tray,last_tray;
	gboolean contain,frost,blur_attempted;
	// The blur's opacity share, from where its fade began.
	double frost_from;
	gint64 frost_start;
	int frost_ms;
	guint frost_tick;
} RetainedPaint;

typedef struct { GtkWidgetClass parent_class; } RetainedPaintClass;
G_DEFINE_TYPE(RetainedPaint,retained_paint,GTK_TYPE_WIDGET)

static GskPath *outline(int w,int h,int margin,int gap,double pad,enum map_tray_corner tray) {
	cairo_surface_t *surface=cairo_recording_surface_create(CAIRO_CONTENT_ALPHA,NULL);
	cairo_t *cr=cairo_create(surface);
	struct map_frame_box box=map_frame_layout(w,h,margin,gap);
	map_frame_outline_tray(cr,box.x,box.y,box.width,box.height,pad,tray);
	cairo_path_t *shape=cairo_copy_path(cr);
	GskPathBuilder *b=gsk_path_builder_new();
	gsk_path_builder_add_cairo_path(b,shape);
	cairo_path_destroy(shape);
	cairo_destroy(cr);
	cairo_surface_destroy(surface);
	return gsk_path_builder_free_to_path(b);
}

static void paths(RetainedPaint *p,int w,int h,int margin) {
	int gap=panel_home_gap();
	if (p->frame && p->last_w==w && p->last_h==h &&
			p->last_margin==margin && p->last_gap==gap && p->last_tray==p->tray) return;
	g_clear_pointer(&p->frame,gsk_path_unref);
	p->frame=outline(w,h,margin,gap,.5,p->tray);
	p->last_w=w;p->last_h=h;p->last_margin=margin;
	p->last_tray=p->tray;p->last_gap=gap;
}

static void image_released(gpointer p) { cairo_surface_destroy(p); }

GdkTexture *wallpaper_image_texture(cairo_surface_t *surface) {
	cairo_surface_flush(surface);
	int w=cairo_image_surface_get_width(surface),h=cairo_image_surface_get_height(surface);
	int stride=cairo_image_surface_get_stride(surface);
	GBytes *bytes=g_bytes_new_with_free_func(cairo_image_surface_get_data(surface),(size_t)stride*h,
		image_released,cairo_surface_reference(surface));
	bool opaque=cairo_image_surface_get_format(surface)==CAIRO_FORMAT_RGB24;
#if G_BYTE_ORDER == G_LITTLE_ENDIAN
	GdkMemoryFormat format=opaque?GDK_MEMORY_B8G8R8X8:GDK_MEMORY_B8G8R8A8_PREMULTIPLIED;
#else
	GdkMemoryFormat format=opaque?GDK_MEMORY_X8R8G8B8:GDK_MEMORY_A8R8G8B8_PREMULTIPLIED;
#endif
	GdkTexture *texture=gdk_memory_texture_new(w,h,format,bytes,stride);
	g_bytes_unref(bytes);
	return texture;
}

static double frost_level(RetainedPaint *p) {
	const double to=p->frost?1:0;
	if(!p->frost_tick || p->frost_ms<=0) return to;
	GdkFrameClock *clock=gtk_widget_get_frame_clock(GTK_WIDGET(p));
	gint64 now=clock?gdk_frame_clock_get_frame_time(clock):g_get_monotonic_time();
	const double t=CLAMP((now-p->frost_start)/(p->frost_ms*1000.),0,1);
	return p->frost_from+(to-p->frost_from)*t*t*(3-2*t);
}

static void snapshot_layer(RetainedPaint *p,GtkSnapshot *snap,GdkTexture *texture,GdkTexture *blur,
		gboolean contain,int w,int h) {
	graphene_rect_t screen=GRAPHENE_RECT_INIT(0,0,w,h);
	const GdkRGBA bg=shell_rgba(shell.well,1);
	gtk_snapshot_append_color(snap,&bg,&screen);
	double iw=gdk_texture_get_width(texture), ih=gdk_texture_get_height(texture);
	struct map_wallpaper_fit fit=map_screen_wallpaper(w,h,iw,ih,contain);
	graphene_rect_t box=GRAPHENE_RECT_INIT(fit.x,fit.y,fit.width,fit.height);
	gtk_snapshot_append_texture(snap,texture,&box);
	const double frost=frost_level(p);
	if (frost>0 && blur && map_frame_available(w,h,panel_home_gap())) {
		paths(p,w,h,p->margin);
		gtk_snapshot_push_fill(snap,p->frame,GSK_FILL_RULE_WINDING);
		gtk_snapshot_push_opacity(snap,.82*frost);
		gtk_snapshot_append_texture(snap,blur,&box);
		gtk_snapshot_pop(snap);
		gtk_snapshot_pop(snap);
	}
}

static double fade_progress(RetainedPaint *p) {
	if(!p->old_texture || p->fade_ms<=0) return 1;
	GdkFrameClock *clock=gtk_widget_get_frame_clock(GTK_WIDGET(p));
	gint64 now=clock?gdk_frame_clock_get_frame_time(clock):g_get_monotonic_time();
	return CLAMP((now-p->fade_start)/(p->fade_ms*1000.),0,1);
}

static void end_fade(RetainedPaint *p) {
	if(p->fade_tick) gtk_widget_remove_tick_callback(GTK_WIDGET(p),p->fade_tick);
	p->fade_tick=0;
	g_clear_object(&p->old_texture);
	g_clear_object(&p->old_blur);
}

static void retained_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	RetainedPaint *p=(RetainedPaint *)widget;
	if(!p->context) return;
	int w=gtk_widget_get_width(widget),h=gtk_widget_get_height(widget);
	if(w<1||h<1) return;
	if (!p->texture) return;
	graphene_rect_t screen=GRAPHENE_RECT_INIT(0,0,w,h);
	gtk_snapshot_push_clip(snap,&screen);
	double t=fade_progress(p);
	if(t<1) {
		// Ease in-out so the swap reads as one calm dissolve.
		double eased=t*t*(3-2*t);
		snapshot_layer(p,snap,p->old_texture,p->old_blur,p->old_contain,w,h);
		gtk_snapshot_push_opacity(snap,eased);
		snapshot_layer(p,snap,p->texture,p->blur,p->contain,w,h);
		gtk_snapshot_pop(snap);
	} else snapshot_layer(p,snap,p->texture,p->blur,p->contain,w,h);
	gtk_snapshot_pop(snap);
}

static gboolean fade_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer data) {
	(void)clock;(void)data;
	RetainedPaint *p=(RetainedPaint *)widget;
	gtk_widget_queue_draw(widget);
	if(fade_progress(p)<1) return G_SOURCE_CONTINUE;
	// Settled: drop the outgoing slide and stop requesting frames.
	p->fade_tick=0;
	g_clear_object(&p->old_texture);
	g_clear_object(&p->old_blur);
	return G_SOURCE_REMOVE;
}

static void end_frost_fade(RetainedPaint *p) {
	if(p->frost_tick) gtk_widget_remove_tick_callback(GTK_WIDGET(p),p->frost_tick);
	p->frost_tick=0;
}

static gboolean frost_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer data) {
	(void)data;
	RetainedPaint *p=(RetainedPaint *)widget;
	gtk_widget_queue_draw(widget);
	if(gdk_frame_clock_get_frame_time(clock)-p->frost_start<p->frost_ms*(gint64)1000) return G_SOURCE_CONTINUE;
	p->frost_tick=0;
	return G_SOURCE_REMOVE;
}

static void prepare_frost(RetainedPaint *p) {
	if (!p->context || !p->image || !p->frost || p->blur_attempted) return;
	p->blur_attempted=TRUE;
	p->blur=map_gl_frost_texture(p->context,p->image);
}

static void retained_realize(GtkWidget *widget) {
	GTK_WIDGET_CLASS(retained_paint_parent_class)->realize(widget);
	RetainedPaint *p=(RetainedPaint *)widget;
	p->context=map_gpu_context(widget,"wallpaper");
	if (!p->context) return;
	if (!p->texture && p->image) p->texture=wallpaper_image_texture(p->image);
	prepare_frost(p);
	gtk_widget_set_opacity(p->fallback,p->texture?0:1);

}

static void retained_unrealize(GtkWidget *widget) {
	RetainedPaint *p=(RetainedPaint *)widget;
	end_fade(p);
	end_frost_fade(p);
	g_clear_object(&p->texture);
	g_clear_object(&p->blur);
	g_clear_object(&p->context);
	p->blur_attempted=FALSE;
	gtk_widget_set_opacity(p->fallback,1);
	GTK_WIDGET_CLASS(retained_paint_parent_class)->unrealize(widget);
}

static void retained_dispose(GObject *object) {
	RetainedPaint *p=(RetainedPaint *)object;
	g_clear_object(&p->fallback);
	g_clear_pointer(&p->image,cairo_surface_destroy);
	g_clear_pointer(&p->frame,gsk_path_unref);
	G_OBJECT_CLASS(retained_paint_parent_class)->dispose(object);
}

static void retained_paint_class_init(RetainedPaintClass *class) {
	GtkWidgetClass *w=GTK_WIDGET_CLASS(class);
	w->realize=retained_realize;w->unrealize=retained_unrealize;w->snapshot=retained_snapshot;
	G_OBJECT_CLASS(class)->dispose=retained_dispose;
}
static void retained_paint_init(RetainedPaint *p) {
	gtk_widget_set_can_target(GTK_WIDGET(p),FALSE);
	gtk_widget_set_hexpand(GTK_WIDGET(p),TRUE);
	gtk_widget_set_vexpand(GTK_WIDGET(p),TRUE);
}

GtkWidget *retained_wallpaper_new(cairo_surface_t *image,gboolean contain,GtkWidget *fallback) {
	RetainedPaint *p=g_object_new(retained_paint_get_type(),NULL);
	p->image=image?cairo_surface_reference(image):NULL;
	p->contain=contain;
	p->fallback=g_object_ref(fallback);
	return GTK_WIDGET(p);
}

void retained_wallpaper_source(GtkWidget *widget,cairo_surface_t *image,gboolean contain) {
	if (!widget) return;
	RetainedPaint *p=(RetainedPaint *)widget;
	end_fade(p);
	g_clear_object(&p->texture);
	g_clear_object(&p->blur);
	g_clear_pointer(&p->image,cairo_surface_destroy);
	p->image=image?cairo_surface_reference(image):NULL;
	p->contain=contain;
	p->blur_attempted=FALSE;
	if (p->context && p->image) p->texture=wallpaper_image_texture(p->image);
	gtk_widget_set_opacity(p->fallback,p->texture?0:1);
	prepare_frost(p);
	gtk_widget_queue_draw(widget);
}

void retained_wallpaper_update(GtkWidget *widget,gboolean frost,int margin,enum map_tray_corner tray) {
	if(!widget) return;
	RetainedPaint *p=(RetainedPaint *)widget;
	if(p->frost!=frost) end_frost_fade(p);
	p->frost=frost;p->margin=margin;p->tray=tray;
	prepare_frost(p);
	gtk_widget_queue_draw(widget);
}

void retained_wallpaper_fade_frost(GtkWidget *widget,gboolean frost,int margin,enum map_tray_corner tray,int ms) {
	if(!widget) return;
	RetainedPaint *p=(RetainedPaint *)widget;
	const double from=frost_level(p);
	retained_wallpaper_update(widget,frost,margin,tray);
	end_frost_fade(p);
	if(ms<=0 || !gtk_widget_get_mapped(widget) || from==(frost?1:0)) return;
	GdkFrameClock *clock=gtk_widget_get_frame_clock(widget);
	p->frost_from=from;
	p->frost_start=clock?gdk_frame_clock_get_frame_time(clock):g_get_monotonic_time();
	p->frost_ms=ms;
	p->frost_tick=gtk_widget_add_tick_callback(widget,frost_frame,NULL,NULL);
}

void retained_wallpaper_crossfade(GtkWidget *widget,cairo_surface_t *image,gboolean contain,int ms) {
	if(!widget) return;
	RetainedPaint *p=(RetainedPaint *)widget;
	if(ms<=0 || !p->context || !p->texture || !image || !gtk_widget_get_mapped(widget)) {
		retained_wallpaper_source(widget,image,contain);
		return;
	}
	// A new slide during a fade starts from the slide now fully drawn.
	end_fade(p);
	p->old_texture=g_steal_pointer(&p->texture);
	p->old_blur=g_steal_pointer(&p->blur);
	p->old_contain=p->contain;
	g_clear_pointer(&p->image,cairo_surface_destroy);
	p->image=cairo_surface_reference(image);
	p->contain=contain;
	p->blur_attempted=FALSE;
	p->texture=wallpaper_image_texture(p->image);
	prepare_frost(p);
	GdkFrameClock *clock=gtk_widget_get_frame_clock(widget);
	p->fade_start=clock?gdk_frame_clock_get_frame_time(clock):g_get_monotonic_time();
	p->fade_ms=ms;
	p->fade_tick=gtk_widget_add_tick_callback(widget,fade_frame,NULL,NULL);
	gtk_widget_queue_draw(widget);
}
