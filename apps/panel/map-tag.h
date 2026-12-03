#ifndef MOTHERSHIP_MAP_TAG_H
#define MOTHERSHIP_MAP_TAG_H

#include <gtk/gtk.h>

/* Glass tag: the one label shape on the Home map (HUD language in
 * docs/software-knowledges/system/center-map-ui.md#hud-language).
 * Dark glass, a 1 px contour, 5 px 45° cuts at top-left and bottom-right,
 * 24 px tall, 7 px side padding, joined compartments at the right end.
 * Sizes are logical px and do not follow Fleet size. */
enum {
	MAP_TAG_HEIGHT=24, MAP_TAG_CUT=5, MAP_TAG_PAD=7, MAP_TAG_GAP=9,
	MAP_TAG_SMALL_HEIGHT=22, MAP_TAG_COUNT_WIDTH=22, MAP_TAG_MARK_WIDTH=20,
	MAP_TAG_BARS_WIDTH=28, MAP_TAG_BATTERY_WIDTH=40, MAP_TAG_REACTOR_WIDTH=72, MAP_TAG_CRYO_WIDTH=52,
};

struct map_tag_seg;
typedef void (*map_tag_seg_draw)(cairo_t *,const struct map_tag_seg *,double x,double y,double w,double h);

// A joined compartment. width may animate (0 hides it); fill and seam are RGBA.
struct map_tag_seg {
	double width;
	GdkRGBA fill, seam;
	map_tag_seg_draw draw;
	// Content for the stock painters below.
	const char *text, *previous; // count text; previous rolls out while roll<1
	double roll;                  // 0..1 count roll progress (1 = settled)
	GdkRGBA ink;
	int bars, bars_from;          // signal bars 0..4 and the level they step from
	double step;                  // 0..1 bar step progress
	double level;                 // 0..1 reactor level bar
};

struct map_tag_style {
	double height;    // MAP_TAG_HEIGHT or MAP_TAG_SMALL_HEIGHT
	GdkRGBA edge;     // contour colour, alpha included
	GdkRGBA ink;      // text colour
	double glow;      // 0..1 brighter glass while hovered
	double reveal;    // 0..1 unfold from the left edge (1 = open)
	double trace;     // 0..1 one bright run around the contour; <0 or >=1 none
	double sweep;     // 0..1 one amber sweep across the tag; <0 or >=1 none
	gboolean printed; // unboxed fleet annotation with a leader
	gboolean bar;     // active Node bar inside the left edge
	double lead;      // room before the text for a glyph (e.g. a lock)
};

void map_tag_style_init(struct map_tag_style *,double height);
void map_tag_path(cairo_t *,double x,double y,double w,double h,double cut);
// Width of the whole tag for a laid-out text plus compartments.
double map_tag_width(PangoLayout *text,double lead,const struct map_tag_seg *segs,int n);
// Paint the tag with its left edge at x, centred on cy. Returns the painted box.
graphene_rect_t map_tag_draw(cairo_t *,double x,double cy,PangoLayout *text,
	const struct map_tag_seg *segs,int n,const struct map_tag_style *);

// Stock compartments.
void map_tag_seg_count(struct map_tag_seg *,const char *text,const char *previous,double roll,double flash);
void map_tag_seg_attention(struct map_tag_seg *,double open);
void map_tag_seg_bars(struct map_tag_seg *,int bars,int bars_from,double step);
void map_tag_seg_text(struct map_tag_seg *,const char *text,double width,GdkRGBA fill,GdkRGBA seam,GdkRGBA ink);
// Reactor compartment (owner-approved option A): a level bar and "CPU 41%",
// focus on steel, or amber when hot. open unfolds it; flash brightens it once.
void map_tag_seg_reactor(struct map_tag_seg *,const char *text,double level,gboolean hot,double open,double flash);

// A 12 px semibold shell-font name for device, network and bubble tags.
// cr NULL gives a layout for measuring only; max_width>0 ellipsizes the end.
PangoLayout *map_tag_name_layout(cairo_t *cr,const char *text,double max_width);

// Shared colours (HUD language colour roles).
// Shared tag edges, filled from the pack palette by map_tag_palette().
extern GdkRGBA map_tag_steel, map_tag_bright, map_tag_read, map_tag_amber,
	map_tag_green, map_tag_purple;
void map_tag_palette(void);

#endif
