#ifndef MOTHERSHIP_MAP_PROFILE_H
#define MOTHERSHIP_MAP_PROFILE_H
#include <gtk/gtk.h>

struct profile_rect { double x,y,w,h; };
// stealth is the Silent running button, left of fly (Connect).
// cryo is the Cryosleep key; it takes turn_back's place on a Node with apps.
struct profile_layout { struct profile_rect card,fly,stealth,turn_back,cryo; };

enum { PROFILE_CORNER=10, PROFILE_FLY_CORNER=8, PROFILE_RIM_GAP=6, PROFILE_PADDING=16, PROFILE_ACTION=40, PROFILE_CONNECT_LABEL=60 };

struct profile_data {
	char *description;
	gint64 created_at,last_active;
	gboolean empty;
	int shortcut,loadout;
	gint64 today_closed,today_open; // Mission Log seconds today; open start or 0
	char **app_ids;
	GPtrArray *icons;
	GskRenderNode *paint;
	double paint_width, paint_height;
	int paint_scale;
	unsigned theme_generation;
	GtkStateFlags button_state,stealth_state,turn_back_state,cryo_state;
	gint64 cryo,cryo_min; // Cryosleep start (Unix seconds, 0 awake); painted minutes asleep
	gint64 age_min, activity_min;
	// Reactor row, copied from the latest reading: CPU percent (-1 unknown),
	// RAM in tenths of GiB, the level bar in percent and the hot mark.
	gboolean reactor,reactor_hot;
	int reactor_cpu,reactor_ram,reactor_level;
	int painted_reactor[5];
};

void profile_data_free(gpointer);
GHashTable *profile_parse(const char *);
void profile_draw_chrome(cairo_t *, struct profile_rect, gboolean flat);
double profile_height(const struct profile_data *);
void profile_snowflake(cairo_t *,double cx,double cy,double r,unsigned ink,double alpha);
void profile_snapshot(GtkSnapshot *, GtkWidget *, struct profile_layout, const char *, struct profile_data *, GtkStateFlags, GtkStateFlags, GtkStateFlags, GtkStateFlags);

static inline gboolean profile_contains(struct profile_rect r,double cut,double x,double y) {
	return r.w>0 && r.h>0 && x>=r.x && x<=r.x+r.w && y>=r.y && y<=r.y+r.h &&
		x-r.x+y-r.y>=cut && r.x+r.w-x+y-r.y>=cut &&
		x-r.x+r.y+r.h-y>=cut && r.x+r.w-x+r.y+r.h-y>=cut;
}

// Use screen coordinates for a fixed-size readable card. Leave extra room at
// all edges so the card cannot tip into the Map's chamfer while clamping.
enum profile_side { PROFILE_RIGHT, PROFILE_LEFT, PROFILE_BELOW, PROFILE_ABOVE, PROFILE_SIDE_COUNT };

static inline void profile_layout_box(struct profile_layout *out,double left,double top,double width,double height) {
	out->card=(struct profile_rect){left,top,width,height};
	out->fly=(struct profile_rect){left+width-PROFILE_PADDING-PROFILE_ACTION,
		top+height-PROFILE_PADDING-PROFILE_ACTION,PROFILE_ACTION,PROFILE_ACTION};
	out->stealth=out->fly;
	out->stealth.x-=PROFILE_ACTION+8;
	out->turn_back=out->cryo=(struct profile_rect){0};
}

static inline gboolean profile_place_on(struct profile_layout *out,struct profile_rect safe,
		double x,double y,double marker_radius,double height,double preferred_width,enum profile_side side) {
	const double space=marker_radius+13;
	double width=MIN(preferred_width,safe.w);
	if (width<226 || safe.h<height) return FALSE;
	double left,top;
	if (side==PROFILE_RIGHT || side==PROFILE_LEFT) {
		left=side==PROFILE_RIGHT ? x+space : x-space-width;
		top=CLAMP(y-height*.5,safe.y,safe.y+safe.h-height);
		if (left<safe.x || left+width>safe.x+safe.w) return FALSE;
	} else {
		left=CLAMP(x-width*.5,safe.x,safe.x+safe.w-width);
		top=side==PROFILE_BELOW ? y+space : y-space-height;
		if (top<safe.y || top+height>safe.y+safe.h) return FALSE;
	}
	profile_layout_box(out,left,top,width,height);
	return TRUE;
}

#endif
