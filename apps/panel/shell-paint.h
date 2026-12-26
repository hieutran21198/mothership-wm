#ifndef MOTHERSHIP_SHELL_PAINT_H
#define MOTHERSHIP_SHELL_PAINT_H

#include <gtk/gtk.h>
#include <math.h>
#include "../../internal/shellpaint/paint.h"
#include "../../internal/wayland/map-tray-frame.h"

GtkWindow *paint_only_layer(const char *name, const char *title,
	GtkDrawingAreaDrawFunc draw, GtkWidget **canvas);

// A pack palette role (0xRRGGBB, internal/shellpaint/paint.h) as a GdkRGBA.
static inline GdkRGBA shell_rgba(unsigned rgb,double alpha) {
	return (GdkRGBA){((rgb>>16)&255)/255.f,((rgb>>8)&255)/255.f,(rgb&255)/255.f,alpha};
}

// Grow toward the outside so the interior painted edge and content clearance
// remain unchanged on straight segments and on the 45-degree corners.
#define MAP_PERIMETER_WIDTH 1.5
#define MAP_PERIMETER_INSET ((1.0-MAP_PERIMETER_WIDTH)*.5)

static inline double map_frame_cut_at(double inset) {
	return MAX(0,MAP_FRAME_CUT-inset*(2-G_SQRT2));
}

#define MAP_INNER_WIDTH 1.0
#define MAP_INNER_OFFSET 5.0
#define MAP_INNER_INSET (MAP_PERIMETER_INSET + MAP_INNER_OFFSET)

// Keep the inner contour inside, even when a theme asks for zero padding.
static inline double map_frame_content_inset(double inset) {
	return MAX(inset, MAP_INNER_INSET + MAP_INNER_WIDTH*.5 + .5);
}

static inline GdkRGBA map_frame_inner_color(const GdkRGBA *outer) {
	// The default steel gives a dark slate; carry custom RGB and alpha.
	return (GdkRGBA){outer->red*(38./120.),outer->green*(63./149.),
		outer->blue*(76./165.),outer->alpha};
}

// The machined finish frames the map with a plate: a bar on the tray's side that
// carries the scope label and the tray, a narrower opposite bar and sides.
// Map content, clips and overlays live in the plate's opening.
struct map_frame_bands { double top,side,bottom; };

// The mounting pocket and the strip face share one clockwise contour.
static inline void map_tray_profile(struct shell_point points[6],struct map_frame_box box,
		enum map_tray_corner corner) {
	double w=box.width,h=box.height;
	const struct shell_point shape[]={{0,0},{w-MAP_TRAY_TIP,0},{w,MAP_TRAY_TIP},
		{w,h-MAP_TRAY_TIP},{w-MAP_TRAY_TIP,h},{h,h}};
	gboolean left=map_tray_left(corner),bottom=map_tray_bottom(corner);
	for(int i=0;i<6;i++) {
		struct shell_point p=shape[left!=bottom?5-i:i];
		points[i]=(struct shell_point){box.x+(left?w-p.x:p.x),box.y+(bottom?h-p.y:p.y)};
	}
}

static inline struct map_frame_bands map_frame_bands(gboolean machined,enum map_tray_corner tray) {
	if(!machined) return (struct map_frame_bands){0,0,0};
	gboolean low=tray!=MAP_TRAY_HIDDEN && map_tray_bottom(tray);
	return (struct map_frame_bands){MAP_TRAY_DEPTH,18,low?MAP_TRAY_DEPTH:20};
}
// A frame too small for its bands keeps the plain outline and its whole box.
static inline struct map_frame_box map_frame_opening(struct map_frame_box f,struct map_frame_bands b) {
	if(f.width<2*b.side+160 || f.height<b.top+b.bottom+120) return f;
	return (struct map_frame_box){f.x+b.side,f.y+b.top,f.width-2*b.side,f.height-b.top-b.bottom};
}

struct map_wallpaper_fit {double x, y, width, height;};
static inline struct map_wallpaper_fit map_screen_wallpaper(double w,double h,
		double iw,double ih,bool contain) {
	double scale=contain?fmin(w/iw,h/ih):fmax(w/iw,h/ih);
	double ww=iw*scale,hh=ih*scale;
	return (struct map_wallpaper_fit){(w-ww)*.5,(h-hh)*.5,ww,hh};
}

static inline void map_frame_outline_tray(cairo_t *cr,double x,double y,double w,double h,double inset,
		enum map_tray_corner corner) {
	double l = x + .5 + inset, t = y + .5 + inset;
	double r = x + w - .5 - inset, b = y + h - .5 - inset;
	double right_top=t;
	double cut = map_frame_cut_at(inset);
	int tray=corner==MAP_TRAY_HIDDEN?0:map_tray_width((struct map_frame_box){x,y,w,h});
	cairo_new_path(cr);
	cairo_save(cr);
	if(tray && map_tray_left(corner)) {
		cairo_translate(cr,2*x+w,0);
		cairo_scale(cr,-1,1);
	}
	if(tray && map_tray_bottom(corner)) {
		cairo_translate(cr,0,2*y+h);
		cairo_scale(cr,1,-1);
	}
	cairo_move_to(cr, l + cut, t);
	if(tray) {
		// The diagonal is parallel to the strip's inboard edge. Its
		// intercept moves by the same perpendicular inset as the rim.
		double start=x+map_tray_shoulder((struct map_frame_box){x,y,w,h})+.5-inset*(G_SQRT2-1);
		cairo_line_to(cr,start,t);
		cairo_line_to(cr,start+MAP_TRAY_DEPTH,t+MAP_TRAY_DEPTH);
		right_top+=MAP_TRAY_DEPTH;
	}
	cairo_line_to(cr, r - cut, right_top);
	cairo_line_to(cr, r, right_top + cut);
	cairo_line_to(cr, r, b - cut);
	cairo_line_to(cr, r - cut, b);
	cairo_line_to(cr, l + cut, b);
	cairo_line_to(cr, l, b - cut);
	cairo_line_to(cr, l, t + cut);
	cairo_close_path(cr);
	cairo_restore(cr);
}

static inline void map_frame_outline(cairo_t *cr,double x,double y,double w,double h,double inset) {
	map_frame_outline_tray(cr,x,y,w,h,inset,MAP_TRAY_HIDDEN);
}

static inline void map_frame_strokes_tray(cairo_t *cr,double x,double y,double w,double h,
		const GdkRGBA *outer,enum map_tray_corner corner) {
	const GdkRGBA inner=map_frame_inner_color(outer);
	map_frame_outline_tray(cr,x,y,w,h,MAP_PERIMETER_INSET,corner);
	cairo_set_source_rgba(cr,outer->red,outer->green,outer->blue,outer->alpha);
	cairo_set_line_width(cr,MAP_PERIMETER_WIDTH);
	cairo_stroke(cr);
	map_frame_outline_tray(cr,x,y,w,h,MAP_INNER_INSET,corner);
	cairo_set_source_rgba(cr,inner.red,inner.green,inner.blue,inner.alpha);
	cairo_set_line_width(cr,MAP_INNER_WIDTH);
	cairo_stroke(cr);
}

static inline void map_frame_strokes(cairo_t *cr,double x,double y,double w,double h,const GdkRGBA *outer) {
	map_frame_strokes_tray(cr,x,y,w,h,outer,MAP_TRAY_HIDDEN);
}

GtkWidget *wallpaper_clock(void);
void wallpaper_update_frost(gboolean enabled, int outer_margin);
// Fade the blur with the map. The compositor fades a video's blur itself.
void wallpaper_fade_frost(gboolean enabled,int outer_margin,int ms);
void wallpaper_tray_corner(enum map_tray_corner);

void wallpaper_add_guide(GtkWidget *guide);

#endif
