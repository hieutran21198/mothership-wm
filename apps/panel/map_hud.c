//go:build linux && cgo && panel

#include "../../internal/shellpaint/paint.h"
#include <gtk/gtk.h>
#include <librsvg/rsvg.h>
#include <math.h>
#include <string.h>
#include "app-grid.h"
#include "map_hud.h"
#include "native.h"
#include "home-panel.h"
#include "map-profile.h"
#include "map-fleet.h"
#include "map-tag.h"
#include "map-frame-pacing.h"
#include "map-hull-data.h"
#include "map-arcade.h"
#include "map-pointer.h"
#include "map-void.h"
#include "map-relay.h"
#include "map-intro.h"
#include "map-radar.h"
#include "map-drift.h"
#include "map-devices.h"
#include "map-device-detail.h"
#include "map-wifi.h"
#include "map-wifi-detail.h"
#include "systems-bluetooth.h"
#include "systems-wifi.h"
#include "systems-board.h"

#include "retained-paint.h"
#include "shell-paint.h"
#include "shell-type.h"

static GtkWindow *hud;
static GtkWidget *notice_layer;
static GtkWidget *canvas, *annotations, *intro_layer, *relay_layer, *origin_layer, *route_layer, *detail_layer, *zone_layer;
static GtkWidget *arcade_layer,*pin_count_layer,*device_layer,*wifi_layer,*planet_detail_layer;
static GArray *pinned_windows,*pin_counts;
static struct map_pin_tile pin_tiles[MAP_PIN_TILE_LIMIT];
static size_t pin_tile_count;
static GHashTable *pin_members;
static char *pin_membership_rows;
static gboolean pins_covered;
static guint pin_layout_idle;
static void sync_pin_layout(void);
static GtkWidget *home_window_layer;
static gboolean home_dragging;
#define HOME_DRAG_CONTEXT_OPACITY .42
static void sync_home_windows(gboolean changed);
static void stop_home_trace(void);
static void stop_home_void(void);
#define ZONE_RADIUS 52.0
#define MUSIC_PLUME_MAX 22.0
static gboolean arcade_playing;
static void sync_arcade_layout(void);
static struct map_relay_motion relay_motion;
static char *relay_node;
static guint relay_tick;
static gboolean route_allowed;
enum { ROUTE_DASH_PITCH=10 };
static void (*relay_finish)(void);
static GtkWidget *stage_widget;
static guint retract_tick;
static gint64 retract_start;
static double retract_scale=1;
static void (*retract_finish)(void);
static char fps_label_next[32];
static GtkWidget *fps;
static guint fps_idle,fps_label_update;
static guint fps_frames;
static gboolean fps_enabled;
static gint64 fps_start,fps_latest;
static GHashTable *icons, *slots, *intro_labels, *map_labels;
static char **names;
static char *listed_names;
// NULL is no selection; an empty selection key denotes Default Node.
static char *active_name, *selected_node, *profile_rows;
static GHashTable *profile_data;
static gboolean detail_open;
static guint detail_age_refresh;
static gboolean on_home, showing_map;
static int map_background=MAP_BACKGROUND_BLUR, map_ship_mode=MAP_SHIPS_FREELY;
static int fleet_size_percent=130,animation_max_fps;
static GdkRGBA map_background_color;
static int view_w,view_h,guide_height,guide_x,guide_width,comms_right,bay_left,goal_bottom;
static PangoFontDescription *label_font;
static GdkRGBA text_color, border_color;
static void clear_marker_labels(void);
static void sync_route_motion(void);
static void sync_drift_motion(void);
static void drift_seed(void);
static gboolean route_source_visible(void);
static void map_origin_point(double *x,double *y);
static void sync_detail(void);
static void sync_planet_detail(void);
static gboolean clear_planet_detail(void);
static gboolean planet_card_click(double x,double y);
static enum map_device_hit planet_at(double x,double y,const char **path);
static void open_planet_detail(const char *path,gboolean keyboard);
static enum device_control planet_control_at(double x,double y);
static char *planet_path,*planet_focus;
static gboolean planet_confirming;
static enum device_control planet_control,planet_pressed;
static struct device_detail_layout planet_layout;
static struct map_devices_rect planet_marker;
// The Wi-Fi network card (map-wifi-detail.c); one Map card at a time.
static void sync_wifi_detail(void);
static gboolean clear_wifi_detail(void);
static gboolean wifi_card_click(double x,double y);
static enum wifi_control wifi_control_at(double x,double y);
static gboolean wifi_at(double x,double y,const char **key);
static void open_wifi_detail(const char *key,gboolean keyboard);
static char *wifi_key,*wifi_focus;
static gboolean wifi_confirming;
static enum wifi_control wifi_control,wifi_pressed;
static struct wifi_detail_layout wifi_layout;
static struct map_devices_rect wifi_marker;
// Pressed Detail action: 0 none, 1 Connect, 2 Silent running, 3 Turn back.
static int detail_pressed;
static void (*stealth_toggle)(const char *);
static void (*turn_back_node)(const char *);

static void clear_intro_labels(void) {
	if (intro_labels) g_hash_table_remove_all(intro_labels);
}
// Marks drawn on the map use the pack signal that reads on that map: the display
// focus on a dark map, the metal focus on a light one. The map's text colour is
// its strongest ink, so "brighter" marks lean toward it rather than toward white.
static unsigned map_ink(void) {
	if(text_color.alpha<=0) return shell.text;
	return ((unsigned)lround(text_color.red*255)<<16)|((unsigned)lround(text_color.green*255)<<8)|
		(unsigned)lround(text_color.blue*255);
}
static unsigned map_signal(void) {
	const double light=.2126*text_color.red+.7152*text_color.green+.0722*text_color.blue;
	return text_color.alpha>0 && light<.5?shell.focus_metal:shell.focus;
}
static GdkRGBA signal_rgba(double strong,double alpha) {
	return shell_rgba(shell_mix(map_signal(),map_ink(),strong),alpha);
}
static void signal_ink(cairo_t *cr,double strong,double alpha) {
	const GdkRGBA c=signal_rgba(strong,alpha);
	gdk_cairo_set_source_rgba(cr,&c);
}
static void signal_stop(cairo_pattern_t *pattern,double offset,double strong,double alpha) {
	shell_stop(pattern,offset,shell_mix(map_signal(),map_ink(),strong),alpha);
}
#define selected_outline signal_rgba(0,1)
#define selected_text signal_rgba(.6,1)
#define ship_edge signal_rgba(0,1)
#define idle_edge shell_rgba(shell_mix(shell.edge,map_ink(),.35),1)

static void source(cairo_t *cr, GdkRGBA color, double alpha) {
	cairo_set_source_rgba(cr, color.red, color.green, color.blue, alpha);
}

void map_hud_configure(const char *text, const char *border) {
	clear_intro_labels();
	gdk_rgba_parse(&text_color, text);
	gdk_rgba_parse(&border_color, border);
	if (canvas) gtk_widget_queue_draw(canvas);
}

/* Resolve once when loading the theme. Pango still handles per-glyph fallback.
 * Ship names sit in fixed 24 px glass tags, so the Map font is drawn at the
 * HUD language's 15 px whatever size the theme asks for. */
enum { MAP_TAG_NAME_SIZE=15 };
int map_hud_set_font(const char *family, double size) {
    (void)size;
    gboolean known = !g_ascii_strcasecmp(family, "Sans") ||
        !g_ascii_strcasecmp(family, "Sans-serif") ||
        !g_ascii_strcasecmp(family, "Serif") ||
        !g_ascii_strcasecmp(family, "Monospace");
    if (!known) {
        PangoFontFamily **families = NULL;
        int count = 0;
        pango_font_map_list_families(pango_cairo_font_map_get_default(), &families, &count);
        for (int i = 0; i < count && !known; i++)
            known = !g_ascii_strcasecmp(family, pango_font_family_get_name(families[i]));
        g_free(families);
    }
    clear_intro_labels();
    clear_marker_labels();
    if(origin_layer) gtk_widget_queue_draw(origin_layer);
    if(zone_layer) gtk_widget_queue_draw(zone_layer);
    g_clear_pointer(&label_font, pango_font_description_free);
    const char *effective=known?family:shell_font_family();
    label_font=shell_font_description(effective,MAP_TAG_NAME_SIZE,
        !g_ascii_strcasecmp(effective,shell_display_font)?PANGO_WEIGHT_NORMAL:
        !g_ascii_strcasecmp(effective,shell_font_family())?PANGO_WEIGHT_SEMIBOLD:PANGO_WEIGHT_MEDIUM);
    if(detail_layer) gtk_widget_queue_draw(detail_layer);
    sync_pin_layout();
    return known;
}

enum { SVG_ICON_HALF = 12, SVG_ICON_RASTER = 144 };
struct map_icon {
	RsvgHandle *image;
	cairo_surface_t *surface;
	int pixels;
};

static void map_icon_free(gpointer data) {
	struct map_icon *icon = data;
	g_clear_pointer(&icon->surface, cairo_surface_destroy);
	g_object_unref(icon->image);
	g_free(icon);
}

static gboolean map_icon_rasterize(struct map_icon *icon, int pixels) {
	if (icon->pixels == pixels) return TRUE;
	cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pixels, pixels);
	cairo_t *cr = cairo_create(surface);
	RsvgRectangle viewport = {0, 0, pixels, pixels};
	GError *err = NULL;
	gboolean ok = rsvg_handle_render_document(icon->image, cr, &viewport, &err);
	g_clear_error(&err);
	cairo_destroy(cr);
	if (!ok || cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
		cairo_surface_destroy(surface);
		return FALSE;
	}
	g_clear_pointer(&icon->surface, cairo_surface_destroy);
	icon->surface = surface;
	icon->pixels = pixels;
	return TRUE;
}

void *map_hud_icons_new(void) {
	return g_hash_table_new_full(g_str_hash,g_str_equal,g_free,map_icon_free);
}

void map_hud_icons_free(void *set) {
	g_hash_table_unref(set);
}

int map_hud_icon_add(void *set,const char *name,const unsigned char *data,size_t size) {
	// No base URI for external files. Validate once, then cache just one
	// raster per SVG. The fleet scales the retained raster to its fitted hull size.
	GError *err = NULL;
	RsvgHandle *image = rsvg_handle_new_from_data(data, size, &err);
	if (image == NULL) {
		g_clear_error(&err);
		return 0;
	}
	struct map_icon *icon = g_new0(struct map_icon, 1);
	icon->image = image;
	if (!map_icon_rasterize(icon, SVG_ICON_RASTER)) {
		map_icon_free(icon);
		return 0;
	}
	g_hash_table_replace(set,g_strdup(name),icon);
	return 1;
}

void map_hud_icons_replace(void *set) {
	g_clear_pointer(&icons,g_hash_table_unref);
	icons=set;
	clear_intro_labels();
	if (annotations) gtk_widget_queue_draw(annotations);
	if (route_layer) gtk_widget_queue_draw(route_layer);
	if (notice_layer) gtk_widget_queue_draw(notice_layer);
	if (detail_layer) gtk_widget_queue_draw(detail_layer);
}

struct plane { double x, y, width, height; };

static int outer_margin = 24, inner_padding = 12;
static struct {
	double cell_w,cell_h,offset,scale,hull_scale;
	unsigned columns,rows;
} fleet = {.columns=1,.rows=1,.scale=1,.hull_scale=1};
static GHashTable *notice_counts,*notice_pending;
// silent_nodes is the saved Silent running set; cloak_shown is what the Map
// paints. They differ only while a Mothership command packet is pending.
static GHashTable *silent_nodes,*cloak_shown;
static gboolean cloak_ready;
// One packet flies at a time: outbound cloak commands first, then notices.
enum transit_kind { TRANSIT_NOTICE, TRANSIT_CLOAK, TRANSIT_DECLOAK };
struct transit { char *node; enum transit_kind kind; };
static void transit_free(gpointer data) {
	struct transit *t=data;
	g_free(t->node);g_free(t);
}
static gboolean silent_target(const char *name) {
	return silent_nodes && g_hash_table_contains(silent_nodes,name);
}
static gboolean cloak_painted(const char *name) {
	return cloak_shown && g_hash_table_contains(cloak_shown,name);
}
static void cloak_set_shown(const char *name,gboolean on) {
	if(!cloak_shown) cloak_shown=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
	if(on) g_hash_table_add(cloak_shown,g_strdup(name));
	else g_hash_table_remove(cloak_shown,name);
}
static double cloak_level(const char *name);
// Comms: named Nodes with an identifiable playing stream (value 1), or with
// every playing stream muted (value 2).
static GHashTable *comms_nodes;
// Music: named Nodes playing music (value 1), or with every music stream
// muted (value 2). They show a music zone instead of comms arcs.
static GHashTable *music_nodes;
static guint zone_tick;
static double zone_time;
static GHashTable *music_fx; // per music Node: envelopes, waves (struct music_fx)
static void sync_zone_tick(void);
static gboolean transit_motion(void);
static void draw_comms(cairo_t *cr,const char *name,double x,double y,double bow);
static GQueue notice_transit=G_QUEUE_INIT;
static guint notice_tick;
static gint64 notice_started;
static double notice_phase;
static void start_notice_transit(int animation);
static unsigned notice_count(const char *);
static guint intro_tick;
static gint64 intro_start, intro_elapsed, intro_scan_us;
static gboolean intro_suppressed,native_radar,radar_tried;
#define TRANSIT_ARRIVAL .79

/* HUD language entity events (center-map-ui.md#hud-language). Each event
 * keeps its start time and plays once; a zero start is its end state, which
 * Motion Off, an unfocused Home and a hidden map show at once. One tick runs
 * only while an event plays, so an idle Home does not redraw. */
enum {
	FX_TRACE_US=480000, FX_RING_IN_US=260000, FX_RING_OUT_US=200000,
	FX_ROUTE_IN_US=300000, FX_ROUTE_OUT_US=150000, FX_RCS_US=350000,
	FX_DETAIL_DELAY_US=180000, FX_DETAIL_IN_US=220000, FX_DETAIL_OUT_US=160000,
	FX_ROLL_US=240000, FX_FLASH_US=500000, FX_UNFOLD_US=180000,
	FX_ATTN_OPEN_US=200000, FX_ATTN_CLOSE_US=180000, FX_SWEEP_US=700000,
	FX_DOCK_RING_US=320000, FX_DOCK_FLASH_US=450000,
};
struct ship_fx {
	unsigned count,from;   // unread count in the compartment and the one rolling out
	gint64 roll,unfold;    // count roll and compartment unfold starts
	gboolean attention;
	gint64 attn;           // attention compartment unfold, or fold once cleared
	gint64 dock;           // window docked: closing ring and hull edge flash
};
static GHashTable *ship_fx,*attention_nodes;
/* Reactor readings from the Panel sampler (node-reactors.md#readings): the
 * live share for Detail and the calm fleet mark for the tag compartment. */
struct reactor_state {
	double cpu,ram,ram_share; // percent of host CPU (<0 unknown), GiB held, percent of host RAM
	gboolean shown,hot,ram_kind;
	int value;
	gint64 unfold,flash;      // compartment unfold or fold, and the one amber flash
};
static GHashTable *reactors;
/* Cryosleep (owner-approved option B, Stasis brackets): the ship stops and
 * dims inside four still ice brackets; one ice ring closes. Waking opens
 * them outward and sends one ring out. change is the transition start. */
struct cryo_mark { gboolean asleep; gint64 change; };
static GHashTable *cryo_marks;
static guint cryo_clock;
static void (*cryo_toggle)(const char *,gboolean wake);
static const struct cryo_mark *cryo_mark_for(const char *name) {
	return cryo_marks && name?g_hash_table_lookup(cryo_marks,name):NULL;
}
static void cryo_sync(void);
static gboolean node_asleep(const char *name) {
	const struct cryo_mark *m=cryo_mark_for(name);
	return m && m->asleep;
}
static struct reactor_state *reactor_for(const char *name) {
	return reactors && name?g_hash_table_lookup(reactors,name):NULL;
}
static char *hover_ship;
static gint64 hover_start;
// Selecting draws the ring, route and RCS puffs; clearing erases the ring and
// route of the ship that was selected.
static gint64 select_start,unselect_start;
static char *unselected_ship;
// Detail unfolds from the tag (it may start after a short delay) and folds
// back from the ship it belonged to.
static gint64 detail_start,detail_fold_start;
static char *detail_fold;
static guint fx_tick;
static char *handoff_from,*handoff_to;
static gint64 handoff_start;
enum { HANDOFF_DURATION_US=700000 };
static void set_hover_ship(const char *name);
static void reconcile_unread(const char *name);
static void reconcile_unread_all(void);

static double ease3(double t) { t=CLAMP(t,0,1); return 1-pow(1-t,3); }

static gint64 fx_now(void) {
	GdkFrameClock *clock=annotations?gtk_widget_get_frame_clock(annotations):NULL;
	return clock?gdk_frame_clock_get_frame_time(clock):g_get_monotonic_time();
}

// 0..1 through an event that lasts us; a zero start has already finished.
static double fx_progress(gint64 start,gint64 now,gint64 us) {
	return start?CLAMP((now-start)/(double)us,0,1):1;
}

static gboolean fx_visible(void) {
	return showing_map && on_home && !intro_tick && !intro_suppressed && !arcade_playing &&
		annotations && gtk_widget_get_visible(annotations);
}

// Events animate on a focused, visible Home with motion.
static gboolean fx_animate(void) {
	return route_allowed && transit_motion() && fx_visible();
}

static gint64 fx_start(void) { return fx_animate()?MAX(1,fx_now()):0; }

static struct ship_fx *ship_fx_get(const char *name) {
	return ship_fx && name?g_hash_table_lookup(ship_fx,name):NULL;
}

static struct ship_fx *ship_fx_for(const char *name) {
	if(!ship_fx) ship_fx=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
	struct ship_fx *fx=g_hash_table_lookup(ship_fx,name);
	if(!fx) {
		fx=g_new0(struct ship_fx,1);
		g_hash_table_insert(ship_fx,g_strdup(name),fx);
	}
	return fx;
}

static gboolean node_attention(const char *name) {
	return attention_nodes && name && g_hash_table_contains(attention_nodes,name);
}

enum { FX_CRYO_IN_US=400000, FX_CRYO_RING_DELAY_US=100000, FX_CRYO_RING_US=320000,
	FX_CRYO_OUT_US=300000, FX_CRYO_WAKE_RING_US=500000 };

// 0 awake .. 1 asleep, through the bracket close or open.
static double cryo_cover(const char *name,gint64 now) {
	const struct cryo_mark *m=cryo_mark_for(name);
	if(!m) return 0;
	return m->asleep?ease3(fx_progress(m->change,now,FX_CRYO_IN_US)):1-ease3(fx_progress(m->change,now,FX_CRYO_OUT_US));
}

static gboolean fx_running(gint64 start,gint64 now,gint64 us) {
	return start && now-start<us;
}

static gboolean fx_active(gint64 now) {
	if(fx_running(handoff_start,now,HANDOFF_DURATION_US)) return TRUE;
	if(hover_ship && fx_running(hover_start,now,FX_TRACE_US)) return TRUE;
	if(selected_node && fx_running(select_start,now,MAX(FX_ROUTE_IN_US,FX_RCS_US))) return TRUE;
	if(unselected_ship && fx_running(unselect_start,now,MAX(FX_RING_OUT_US,FX_ROUTE_OUT_US))) return TRUE;
	if(detail_open && selected_node && detail_start && now-detail_start<FX_DETAIL_IN_US) return TRUE;
	if(detail_fold && fx_running(detail_fold_start,now,FX_DETAIL_OUT_US)) return TRUE;
	if(ship_fx) {
		GHashTableIter it;gpointer value;
		g_hash_table_iter_init(&it,ship_fx);
		while(g_hash_table_iter_next(&it,NULL,&value)) {
			const struct ship_fx *fx=value;
			if(fx_running(fx->roll,now,FX_FLASH_US) || fx_running(fx->unfold,now,FX_UNFOLD_US) ||
					fx_running(fx->attn,now,FX_SWEEP_US) || fx_running(fx->dock,now,FX_DOCK_FLASH_US)) return TRUE;
		}
	}
	if(reactors) {
		GHashTableIter it;gpointer value;
		g_hash_table_iter_init(&it,reactors);
		while(g_hash_table_iter_next(&it,NULL,&value)) {
			const struct reactor_state *r=value;
			if(fx_running(r->unfold,now,FX_UNFOLD_US) || fx_running(r->flash,now,FX_FLASH_US)) return TRUE;
		}
	}
	if(cryo_marks) {
		GHashTableIter it;gpointer value;
		g_hash_table_iter_init(&it,cryo_marks);
		while(g_hash_table_iter_next(&it,NULL,&value)) {
			const struct cryo_mark *m=value;
			if(fx_running(m->change,now,m->asleep?FX_CRYO_RING_DELAY_US+FX_CRYO_RING_US:FX_CRYO_WAKE_RING_US)) return TRUE;
		}
	}
	return FALSE;
}

static void fx_redraw(void) {
	if(annotations) gtk_widget_queue_draw(annotations);
	if(route_layer && gtk_widget_get_visible(route_layer)) gtk_widget_queue_draw(route_layer);
	if(detail_layer && gtk_widget_get_visible(detail_layer)) gtk_widget_queue_draw(detail_layer);
}

// Drop finished one-shot state; a folded Detail hides its layer.
static void fx_settle(gint64 now,gboolean all) {
	if(handoff_start && (all || !fx_running(handoff_start,now,HANDOFF_DURATION_US))) {
		handoff_start=0;
		g_clear_pointer(&handoff_from,g_free);
		g_clear_pointer(&handoff_to,g_free);
	}
	if(unselected_ship && (all || !fx_running(unselect_start,now,MAX(FX_RING_OUT_US,FX_ROUTE_OUT_US))))
		g_clear_pointer(&unselected_ship,g_free);
	if(detail_fold && (all || !fx_running(detail_fold_start,now,FX_DETAIL_OUT_US))) {
		g_clear_pointer(&detail_fold,g_free);
		sync_detail();
	}
	if(all) {
		hover_start=select_start=unselect_start=detail_start=0;
		if(ship_fx) {
			GHashTableIter it;gpointer value;
			g_hash_table_iter_init(&it,ship_fx);
			while(g_hash_table_iter_next(&it,NULL,&value)) {
				struct ship_fx *fx=value;
				fx->roll=fx->unfold=fx->attn=fx->dock=0;
			}
		}
		if(reactors) {
			GHashTableIter it;gpointer value;
			g_hash_table_iter_init(&it,reactors);
			while(g_hash_table_iter_next(&it,NULL,&value)) {
				struct reactor_state *r=value;
				r->unfold=r->flash=0;
			}
		}
		if(cryo_marks) {
			GHashTableIter it;gpointer value;
			g_hash_table_iter_init(&it,cryo_marks);
			while(g_hash_table_iter_next(&it,NULL,&value)) ((struct cryo_mark *)value)->change=0;
		}
	}
}

static gboolean fx_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer unused) {
	(void)widget;(void)unused;
	if(!map_hud_animation_frame(clock)) return G_SOURCE_CONTINUE;
	gint64 now=gdk_frame_clock_get_frame_time(clock);
	fx_redraw();
	if(fx_active(now)) return G_SOURCE_CONTINUE;
	fx_settle(now,FALSE);
	fx_tick=0;
	return G_SOURCE_REMOVE;
}

static void fx_kick(void) {
	if(!fx_tick && annotations && fx_visible()) fx_tick=gtk_widget_add_tick_callback(annotations,fx_frame,NULL,NULL);
	fx_redraw();
}

// A hidden or paused map shows every event at its end state.
static void fx_sync(void) {
	if(fx_visible() && transit_motion()) return;
	if(fx_tick) gtk_widget_remove_tick_callback(annotations,fx_tick);
	fx_tick=0;
	fx_settle(0,TRUE);
}
static void redraw_fleet(void) {
	clear_intro_labels();
	sync_planet_detail();
	sync_wifi_detail();
	sync_pin_layout();
	if (!showing_map) return;
	if (annotations) gtk_widget_queue_draw(annotations);
	if (origin_layer) gtk_widget_queue_draw(origin_layer);
	if (zone_layer && gtk_widget_get_visible(zone_layer)) gtk_widget_queue_draw(zone_layer);
	if (device_layer && gtk_widget_get_visible(device_layer)) gtk_widget_queue_draw(device_layer);
	if (wifi_layer && gtk_widget_get_visible(wifi_layer)) gtk_widget_queue_draw(wifi_layer);
	if (notice_layer && gtk_widget_get_visible(notice_layer)) gtk_widget_queue_draw(notice_layer);
	if (route_layer && gtk_widget_get_visible(route_layer)) gtk_widget_queue_draw(route_layer);
	sync_route_motion();
	if (relay_node && relay_layer) gtk_widget_queue_draw(relay_layer);
	if (detail_layer && gtk_widget_get_visible(detail_layer)) gtk_widget_queue_draw(detail_layer);
}

static struct plane border_plane(int w,int h,double *inset);
static struct profile_rect pip_home_area;
static gboolean pip_home_covered;
static gboolean drift_started;
static enum map_tray_corner tray_corner=MAP_TRAY_HIDDEN;
static void (*tray_visibility_changed)(gboolean);
static gboolean tray_visible;

// The corner where the tray notches the map content. The machined frame seats
// the tray in its bar, outside the opening, so its content has no notch.
static enum map_tray_corner notch(void) {
	return shell.machined?MAP_TRAY_HIDDEN:tray_corner;
}
static double tray_top_space(void) {
	return notch()!=MAP_TRAY_HIDDEN && !map_tray_bottom(notch())?MAP_TRAY_DEPTH:0;
}

static double tray_bottom_space(void) {
	return notch()!=MAP_TRAY_HIDDEN && map_tray_bottom(notch())?MAP_TRAY_DEPTH:0;
}

static double pip_safe_height(double y,double height) {
	return pip_home_area.w<=0?height:MAX(1,MIN(height,pip_home_area.y-y-8));
}

static struct plane node_plane(int w,int h) {
	double inset;
	struct plane p=border_plane(w,h,&inset);
	double pad=inset+1+map_frame_cut_at(inset)*.5;
	p.x+=pad;
	p.y+=pad;
	p.width=MAX(1,p.width-2*pad);
	p.height=MAX(1,p.height-2*pad);
	if(comms_right>p.x) {
		p.width=MAX(1,p.width-(comms_right-p.x));
		p.x=comms_right;
	}
	if(bay_left>0 && bay_left<p.x+p.width) p.width=MAX(1,bay_left-p.x);
	p.height-=MIN(guide_height,p.height*.33);
	p.y+=tray_top_space();
	p.height=MAX(1,p.height-tray_top_space()-tray_bottom_space());
	if(goal_bottom>p.y) {
		double occupied=MIN(goal_bottom-p.y,p.height-1);
		p.y+=occupied;
		p.height-=occupied;
	}
	p.height=pip_safe_height(p.y,p.height);
	return p;
}

static void fit_drift_poses(struct plane p,gboolean reflow);

static void fit_fleet(void) {
	struct plane p=node_plane(view_w,view_h);
	unsigned count=1+(slots?g_hash_table_size(slots):0);
	unsigned max_columns=MAX(1,(unsigned)(p.width/(shell.machined?242:142)));
	unsigned rows=CLAMP((unsigned)(p.height/88),1,3);
	fleet.columns=MIN(max_columns,MAX(shell.machined?MIN(count,3u):3u,(count+rows-1)/rows));
	fleet.rows=MAX(rows,(count+fleet.columns-1)/fleet.columns);
	fleet.cell_w=p.width/fleet.columns;
	fleet.cell_h=p.height/fleet.rows;
	fleet.scale=MIN(1,MIN(fleet.cell_w/54,fleet.cell_h/42));
	fleet.hull_scale=MIN((shell.machined?1.30:1.)*fleet_size_percent/100.,MIN(fleet.cell_w/82,fleet.cell_h/82));
	// Mothership is 1.5 times the named hull: keep it inside the roam area and
	// clear of a named hull in the next row of its column.
	fleet.hull_scale=MIN(fleet.hull_scale,MIN(p.height/(2*FLEET_MOTHERSHIP_REACH+4),
		fleet.cell_h/(FLEET_MOTHERSHIP_REACH+FLEET_NODE_HALF_HEIGHT*FLEET_NAMED_SIZE+12)));
	fleet.offset=MAX((FLEET_MOTHERSHIP_REACH+1)*fleet.hull_scale,fleet.cell_w*.23);
	clear_marker_labels();
	planet_layout.card=(struct profile_rect){0};
	wifi_layout.card=(struct profile_rect){0};
	if(drift_started) fit_drift_poses(p,TRUE);
	sync_home_windows(TRUE);
	redraw_fleet();
}

void map_hud_theme_changed(void) {
	wallpaper_tray_corner(shell.machined?MAP_TRAY_HIDDEN:tray_corner);
	fit_fleet();
	if(canvas) gtk_widget_queue_draw(canvas);
}

void map_hud_pip_home_area(int x,int y,int width,int height) {
	struct profile_rect next={x,y,width,height};
	if(pip_home_area.x==x && pip_home_area.y==y && pip_home_area.w==width && pip_home_area.h==height) return;
	gboolean refit=pip_home_area.y!=y || (pip_home_area.w>0)!=(width>0);
	pip_home_area=next;
	if(refit) {
		fit_fleet();
	} else sync_pin_layout();
	if(tray_visibility_changed) tray_visibility_changed(tray_visible);
}

gboolean map_hud_tray_overlaps_pip(struct map_frame_box box) {
	return pip_home_area.w>0 && box.width>0 &&
		box.x<pip_home_area.x+pip_home_area.w+4 && box.x+box.width>pip_home_area.x-4 &&
		box.y<pip_home_area.y+pip_home_area.h+4 && box.y+box.height>pip_home_area.y-4;
}

void map_hud_tray_visibility_handler(void (*changed)(gboolean)) {
	tray_visibility_changed=changed;
}

void map_hud_tray_corner(enum map_tray_corner corner) {
	if(tray_corner==corner) return;
	tray_corner=corner;
	wallpaper_tray_corner(shell.machined?MAP_TRAY_HIDDEN:corner);
	fit_fleet();
	if(canvas) gtk_widget_queue_draw(canvas);
}

void map_hud_viewport(int width,int height,int guide,int guide_left,int guide_w,int comms,int bay,int board_bottom) {
	static int last_gap=SHELL_DOCK_GAP_DEFAULT;
	int gap=panel_home_gap();
	gboolean gap_changed=gap!=last_gap;
	last_gap=gap;
	if(gap_changed) wallpaper_update_frost(showing_map && map_background==MAP_BACKGROUND_BLUR,outer_margin);
	if (!gap_changed && view_w==width && view_h==height && guide_height==guide &&
			guide_x==guide_left && guide_width==guide_w && comms_right==comms && bay_left==bay && goal_bottom==board_bottom) return;
	gboolean fleet_changed=gap_changed || view_w!=width || view_h!=height || guide_height!=guide || comms_right!=comms || bay_left!=bay || goal_bottom!=board_bottom;
	view_w=width;
	view_h=height;
	guide_height=guide;
	guide_x=guide_left;
	guide_width=guide_w;
	gboolean changed_projection=(comms_right!=0)!=(comms!=0);
	comms_right=comms;
	bay_left=bay;
	goal_bottom=board_bottom;
	if(!fleet_changed) {
		if(wifi_layer) gtk_widget_queue_draw(wifi_layer);
		return;
	}
	stop_home_void();
	fit_fleet();
	if(changed_projection) sync_detail();
	if(arcade_playing) sync_arcade_layout();
}

int map_hud_outer_margin(void) { return outer_margin; }

gboolean map_hud_animation_frame(GdkFrameClock *clock) {
	if(!animation_max_fps) return TRUE;
	struct map_frame_pacer *p=g_object_get_data(G_OBJECT(clock),"mothership-map-pacer");
	if(!p) {
		p=g_new0(struct map_frame_pacer,1);
		g_object_set_data_full(G_OBJECT(clock),"mothership-map-pacer",p,g_free);
	}
	return map_frame_due(p,gdk_frame_clock_get_frame_time(clock),animation_max_fps);
}

void map_hud_set_preferences(int outer,int inner,int background,const char *color,int size,int mode,int max_fps) {
	gboolean frame_changed=outer_margin!=outer || inner_padding!=inner;
	gboolean size_changed=fleet_size_percent!=size;
	GdkRGBA fill;
	gdk_rgba_parse(&fill,color);
	gboolean background_changed=background!=map_background ||
		(background==MAP_BACKGROUND_COLOR && !gdk_rgba_equal(&map_background_color,&fill));
	outer_margin=outer;
	inner_padding=inner;
	map_background=background;
	map_background_color=fill;
	fleet_size_percent=size;
	animation_max_fps=max_fps;
	if(frame_changed) {
		stop_home_void();
		if(arcade_playing) sync_arcade_layout();
	}
	if(frame_changed || size_changed) fit_fleet();
	if(frame_changed || background_changed) {
		wallpaper_update_frost(showing_map && map_background==MAP_BACKGROUND_BLUR,outer_margin);
		if(canvas) gtk_widget_queue_draw(canvas);
	}
	if(mode!=map_ship_mode) {
		if(!drift_started && showing_map && on_home && transit_motion() && !intro_tick) drift_seed();
		map_ship_mode=mode;
		if(drift_started) {
			map_drift_set_docked(mode==MAP_SHIPS_DOCKED,transit_motion());
			if(mode==MAP_SHIPS_DOCKED) fit_drift_poses(node_plane(view_w,view_h),FALSE);
		}
		if(showing_map) redraw_fleet();
		else sync_drift_motion();
	}
}

static void plane_outline(cairo_t *cr, struct plane p, double inset) {
	map_frame_outline_tray(cr,p.x,p.y,p.width,p.height,inset,notch());
}

// Paint, hit tests and every route share this slot projection. Interleave
// rows across columns so the first few ships spread around Mothership.
static void fleet_point(struct plane p,unsigned slot,double *x,double *y) {
	unsigned col=slot%fleet.columns;
	unsigned row=(fleet.rows/2+slot/fleet.columns+col)%fleet.rows;
	*x=p.x+col*fleet.cell_w+fleet.offset;
	*y=p.y+(row+.5)*fleet.cell_h;
}

// Docked retains a settled pose even when the animation clock is stopped.
static gboolean drift_live(void) {
	return drift_started && (map_ship_mode==MAP_SHIPS_DOCKED || transit_motion());
}

static double node_hull_scale(void) { return fleet.hull_scale*FLEET_NAMED_SIZE; }

static gboolean ship_pose(const char *name,struct map_drift_pose *pose) {
	if(drift_live() && map_drift_pose(name,pose)) return TRUE;
	*pose=(struct map_drift_pose){.scale=1,.alpha=1,.label_alpha=1};
	return FALSE;
}

static double ship_heading(const char *name) {
	struct map_drift_pose pose;
	return ship_pose(name,&pose)?pose.heading:0;
}

static gboolean marker(struct plane p,const char *name,double *x,double *y) {
	if (!name || !*name) return FALSE;
	unsigned slot=slots?GPOINTER_TO_UINT(g_hash_table_lookup(slots,name)):0;
	if (!slot) return FALSE;
	struct map_drift_pose pose;
	if(ship_pose(name,&pose)) {*x=pose.x;*y=pose.y;return TRUE;}
	fleet_point(p,slot,x,y);
	return TRUE;
}

static gboolean is_active(const char *name) {
	return g_strcmp0(name, active_name) == 0;
}

static struct profile_data *profile_for(const char *name) {
	struct profile_data *d=profile_data && name ? g_hash_table_lookup(profile_data,name) : NULL;
	const struct reactor_state *r=d?reactor_for(name):NULL;
	if(d) {
		// Detail's Reactor row follows the latest reading.
		d->reactor=r!=NULL;
		d->reactor_cpu=r && r->cpu>=0?(int)lround(r->cpu):-1;
		d->reactor_ram=r?(int)lround(r->ram*10):0;
		d->reactor_level=r?(int)lround(MAX(MAX(r->cpu,0),r->ram_share)):0;
		d->reactor_hot=r && r->hot;
	}
	return d;
}

const char *map_hud_shortcut(int slot) {
	if(slot<1 || slot>9) return NULL;
	for(char **n=names; n && *n; ++n) {
		struct profile_data *record=profile_for(*n);
		if(record && record->shortcut==slot) return *n;
	}
	return NULL;
}

static gboolean is_selected(const char *name) {
	return selected_node && g_strcmp0(name,selected_node)==0;
}

#define NODE_SELECTION_WIDTH 1.15

static double symbol_half(void);
static gboolean custom_marker(const char *name) {
	return icons && g_hash_table_contains(icons,name);
}
static double selection_ring_radius(void) {
	return 20*node_hull_scale();
}

static double comms_reach(const char *name) {
	double bow=custom_marker(name)?symbol_half():FLEET_NODE_HALF_HEIGHT*node_hull_scale();
	return bow+18*fleet.hull_scale;
}

// Fan bars and the kick wave use the approved preview's logical px at
// Fleet 130% and follow the fitted Fleet size from there.
static double music_fan_scale(void) { return fleet.hull_scale/1.3; }

static double music_hull_reach(const char *name) {
	return custom_marker(name)?symbol_half()+2:FLEET_NODE_HALF_HEIGHT*node_hull_scale();
}

static double music_reach(const char *name) {
	double reach=MAX(.9*ZONE_RADIUS*fleet.hull_scale,.62*music_hull_reach(name)+17*music_fan_scale()+1);
	if(!custom_marker(name)) reach=MAX(reach,(FLEET_NODE_STERN+MUSIC_PLUME_MAX)*node_hull_scale());
	return reach;
}
static double painted_marker_radius(const char *name) {
	if(is_selected(name)) return selection_ring_radius()+NODE_SELECTION_WIDTH*.5*fleet.hull_scale;
	if(custom_marker(name)) return symbol_half()+2;
	return FLEET_NODE_HALF_HEIGHT*node_hull_scale()+1;
}

static void fleet_outline(cairo_t *cr,const struct fleet_point *p,unsigned n) {
	cairo_move_to(cr,p[0].x,p[0].y);
	for(unsigned i=1;i<n;++i) cairo_line_to(cr,p[i].x,p[i].y);
	cairo_close_path(cr);
}

// A cloaked ship (Silent running) dashes its hull edge and draws its planes
// at half opacity. Its tag and focus treatment keep full contrast.
// cloak is 0 (normal) to 1 (cloaked); between them the hull morphs.
// heading turns the bow clockwise from up, in radians. thrust (0..1) draws
// the steady engine cones; cloaked and miniature hulls have none. The active
// Node is marked on its tag, not on the hull.
static void fleet_hull(gboolean mothership,const struct fleet_point **p,unsigned *n,const struct fleet_art **art) {
	*p=mothership?fleet_mothership:fleet_node;
	*n=mothership?FLEET_COUNT(fleet_mothership):FLEET_COUNT(fleet_node);
	*art=mothership?&fleet_sentinel_art:&fleet_cutter_art;
}

// Hull space: origin at the ship centre, bow up, one unit per hull unit.
static void fleet_hull_space(cairo_t *cr,double x,double y,double scale,double heading) {
	cairo_translate(cr,x,y);
	if(heading!=0) cairo_rotate(cr,heading);
	cairo_scale(cr,scale,scale);
	cairo_set_line_join(cr,CAIRO_LINE_JOIN_ROUND);
}

// What paints below the plating, in hull space: Mothership's focus outline
// and the engine thrust.
static void draw_fleet_ship_under(cairo_t *cr,gboolean mothership,gboolean selected,double thrust) {
	const struct fleet_point *p;
	unsigned n;
	const struct fleet_art *art;
	fleet_hull(mothership,&p,&n,&art);
	if(selected && mothership) {
		cairo_save(cr);
		cairo_scale(cr,FLEET_FOCUS_SCALE,FLEET_FOCUS_SCALE);
		fleet_outline(cr,p,n);
		source(cr,selected_outline,1);
		cairo_set_line_width(cr,FLEET_FOCUS_EDGE/FLEET_MOTHERSHIP_SIZE/FLEET_FOCUS_SCALE);
		cairo_stroke(cr);
		cairo_restore(cr);
	}
	fleet_art_thrust(cr,art,thrust,mothership);
}

static void draw_fleet_plating(cairo_t *cr,gboolean mothership);

// The detail sheet shows the contact broadside while its map marker can turn freely.
void map_hud_contact_art(cairo_t *cr,gboolean flagship,double x,double y,double width,double height) {
	if(width<=0 || height<=0) return;
	const struct fleet_point *p;
	unsigned n;
	const struct fleet_art *art;
	fleet_hull(flagship,&p,&n,&art);
	// Hull units run bow to stern on the long axis; broadside turns that axis level.
	const double length=flagship?34.6:26.2,beam=flagship?16.4:8.4;
	const double scale=MIN(width/(length+2),height/(beam+2));
	cairo_save(cr);
	cairo_translate(cr,x+width*.5,y+height*.5);
	cairo_rotate(cr,G_PI_2);
	cairo_scale(cr,scale,scale);
	cairo_translate(cr,0,flagship?1.3:.7);
	draw_fleet_plating(cr,flagship);
	fleet_outline(cr,p,n);
	shell_ink(cr,shell.metal_ink,1);
	cairo_set_line_width(cr,.4);
	cairo_stroke(cr);
	cairo_restore(cr);
}

// The deck and its plating, clipped inside the one external hull edge.
static void draw_fleet_plating(cairo_t *cr,gboolean mothership) {
	const struct fleet_point *p;
	unsigned n;
	const struct fleet_art *art;
	fleet_hull(mothership,&p,&n,&art);
	fleet_outline(cr,p,n);
	shell_ink(cr,shell.machined?shell.metal:shell.header,1);
	cairo_fill_preserve(cr);
	cairo_save(cr);
	cairo_clip(cr);
	fleet_art_paint(cr,art,p,n);
	cairo_restore(cr);
}

static void draw_fleet_edge(cairo_t *cr,gboolean mothership,double scale,double cloak,GdkRGBA edge) {
	const struct fleet_point *p;
	unsigned n;
	const struct fleet_art *art;
	fleet_hull(mothership,&p,&n,&art);
	fleet_outline(cr,p,n);
	source(cr,edge,1);
	cairo_set_line_width(cr,FLEET_SHIP_EDGE/scale);
	if(cloak>.04) {
		const double dash[]={2.4,1.6*cloak};
		cairo_set_dash(cr,dash,2,0);
	}
	cairo_stroke(cr);
	cairo_set_dash(cr,NULL,0,0);
}

static void draw_fleet_ship_as(cairo_t *cr,double x,double y,double scale,double heading,
	gboolean mothership,gboolean active,gboolean selected,gboolean miniature,double cloak,double thrust,
	const GdkRGBA *edge_override) {
	(void)active;
	cairo_save(cr);
	fleet_hull_space(cr,x,y,scale,heading);
	if(miniature) {
		draw_fleet_ship_under(cr,mothership,selected,0); // focus outline; no thrust
		const struct fleet_point *p;
		unsigned n;
		const struct fleet_art *art;
		fleet_hull(mothership,&p,&n,&art);
		fleet_outline(cr,p,n);
		shell_ink(cr,shell.machined?shell.metal:shell.header,1);
		cairo_fill_preserve(cr);
		source(cr,ship_edge,.95);
		cairo_set_line_width(cr,.85/scale);
		cairo_stroke(cr);
		cairo_restore(cr);
		return;
	}
	gboolean cloaked=cloak>0;
	draw_fleet_ship_under(cr,mothership,selected,cloaked?0:thrust);
	if(cloaked) cairo_push_group(cr);
	draw_fleet_plating(cr,mothership);
	if(cloaked) {
		cairo_pop_group_to_source(cr);
		cairo_paint_with_alpha(cr,1-.5*cloak);
	}
	draw_fleet_edge(cr,mothership,scale,cloak,
		edge_override?*edge_override:mothership?ship_edge:selected?selected_outline:idle_edge);
	cairo_restore(cr);
}

/* The plating is static in hull space, but its hundreds of small Cairo
 * operations dominated every roaming frame. Rasterize it once per hull and
 * pixel density at twice the device scale, and let GSK rotate the texture.
 * Linear filtering of the 2x texture stayed closest to the Cairo hull at
 * 150% scale; trilinear was visibly softer. Thrust, the hull edge and every
 * state effect stay live Cairo; the opaque edge stroke covers the resampled
 * rim. */
enum { HULL_PLATING_SUPERSAMPLE=2, HULL_PLATING_MAX_PX=2048 };
static struct hull_plating {
	GdkTexture *texture;
	double ppu,half; // texture px per hull unit; half side in hull units
	unsigned theme_generation;
} hull_plating[2];

static GdkTexture *hull_plating_texture(gboolean mothership,double ppu,double *half) {
	struct hull_plating *h=&hull_plating[mothership?1:0];
	if(!h->texture || h->ppu!=ppu || h->theme_generation!=shell_generation) {
		const struct fleet_point *p;
		unsigned n;
		const struct fleet_art *art;
		fleet_hull(mothership,&p,&n,&art);
		// The reach is the farthest contour vertex; one unit holds the rim.
		int px=(int)ceil(2*(art->reach+1)*ppu);
		g_clear_object(&h->texture);
		h->ppu=ppu;
		h->theme_generation=shell_generation;
		if(px<1 || px>HULL_PLATING_MAX_PX) return NULL;
		cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,px,px);
		if(cairo_surface_status(surface)!=CAIRO_STATUS_SUCCESS) {
			cairo_surface_destroy(surface);
			return NULL;
		}
		cairo_t *cr=cairo_create(surface);
		cairo_translate(cr,px*.5,px*.5);
		cairo_scale(cr,ppu,ppu);
		cairo_set_line_join(cr,CAIRO_LINE_JOIN_ROUND);
		draw_fleet_plating(cr,mothership);
		cairo_destroy(cr);
		h->texture=wallpaper_image_texture(surface);
		cairo_surface_destroy(surface);
		h->half=px*.5/ppu;
	}
	*half=h->half;
	return h->texture;
}

static double widget_density(GtkWidget *widget) {
	GtkNative *native=gtk_widget_get_native(widget);
	GdkSurface *surface=native?gtk_native_get_surface(native):NULL;
	return surface?MAX(1,gdk_surface_get_scale(surface)):1;
}

static gboolean snapshot_fleet_plating(GtkSnapshot *snap,double density,gboolean mothership,
		double x,double y,double scale,double heading,double alpha) {
	double half;
	GdkTexture *texture=hull_plating_texture(mothership,scale*density*HULL_PLATING_SUPERSAMPLE,&half);
	if(!texture) return FALSE;
	if(alpha<1) gtk_snapshot_push_opacity(snap,alpha);
	gtk_snapshot_save(snap);
	gtk_snapshot_translate(snap,&GRAPHENE_POINT_INIT(x,y));
	if(heading!=0) gtk_snapshot_rotate(snap,heading*180/G_PI);
	gtk_snapshot_append_scaled_texture(snap,texture,GSK_SCALING_FILTER_LINEAR,
		&GRAPHENE_RECT_INIT(-half*scale,-half*scale,2*half*scale,2*half*scale));
	gtk_snapshot_restore(snap);
	if(alpha<1) gtk_snapshot_pop(snap);
	return TRUE;
}

// Keeps the painter signature that Fleet Arcade receives.
static void draw_fleet_ship(cairo_t *cr,double x,double y,double scale,
	gboolean mothership,gboolean active,gboolean selected,gboolean miniature) {
	draw_fleet_ship_as(cr,x,y,scale,0,mothership,active,selected,miniature,0,0,NULL);
}

// Engine thrust follows cruise speed and the summon/dismiss motion. Gone when
// stopped, selected or Motion Off; a music Node's plume owns its engine.
static double ship_thrust(const char *name) {
	struct map_drift_pose pose;
	if(!ship_pose(name,&pose) || is_selected(name)) return 0;
	if(*name && music_nodes && g_hash_table_contains(music_nodes,name)) return 0;
	double awake=1-cryo_cover(name,fx_now());
	if(pose.phase!=DRIFT_CRUISE) return pose.thrust*awake;
	return CLAMP(pose.speed/(28*MAX(.6,fleet.scale)),0,1)*awake;
}

static double symbol_half(void) {
	return SVG_ICON_HALF*node_hull_scale();
}

// The painted hull or icon reach. The tag sits MAP_TAG_GAP after it and holds
// still while the ship turns or is selected.
static double annotation_reach(const char *name) {
	return custom_marker(name)?symbol_half()+2:FLEET_NODE_HALF_HEIGHT*node_hull_scale()+1;
}

/* Ship names are glass tags (map-tag.h): fixed logical px, vertically
 * centred on the ship, MAP_TAG_GAP after its painted reach. The unread count
 * and the attention mark are joined compartments at the right end. The
 * whole tag is the name's hit target and the box ships keep clear. */
struct map_label {
	PangoLayout *layout;
	double text_w; // painted text width, ellipsized to fit the slot
	double segs;   // settled compartment width the text was fitted beside
	double work_width;
};

/* Muster: a Node of the last fleet waiting to be mustered is a ghost (a
 * faint hull and a dashed contour); its tag carries the app count, then
 * Queued / 1/2 while it launches, and an amber ! when it came back short. */
struct muster_mark {
	gboolean ghost,amber;
	char *label;
	double width;
};
static GHashTable *muster_marks;
static void clear_marker_labels(void);
static void redraw_fleet(void);
static void muster_mark_free(gpointer data) {
	struct muster_mark *m=data;
	g_free(m->label);
	g_free(m);
}
static const struct muster_mark *muster_for(const char *name) {
	return muster_marks && name && *name?g_hash_table_lookup(muster_marks,name):NULL;
}
static double muster_ghost(const char *name) {
	const struct muster_mark *m=muster_for(name);
	return m && m->ghost?1:0;
}

struct work_mark {
	gint64 created;
	const char *label,*glyph;
	double width;
	gboolean attention,returned;
};
static GHashTable *goal_work;

void map_hud_work_clear(void) {
	if(goal_work) g_hash_table_remove_all(goal_work);
}

void map_hud_work_ship(const char *name,gint64 created,const char *state) {
	static const struct {const char *state,*label,*glyph;} states[]={
		{"Proposed","Proposed","·"},{"Queued","Queued","…"},{"Working","Working","▶"},
		{"Needs approval","Permission","?"},{"Result returned","Returned","✓"},
		{"Failed","Failed","!"},{"Interrupted","Interrupted","Ⅱ"},
		{"Stopping","Stopping","Ⅱ"},{"Cancelled","Cancelled","×"}
	};
	if(!goal_work) goal_work=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,(GDestroyNotify)g_array_unref);
	for(guint i=0;i<G_N_ELEMENTS(states);i++) {
		if(!g_str_equal(state,states[i].state)) continue;
		GArray *entries=g_hash_table_lookup(goal_work,name);
		if(!entries) {
			entries=g_array_new(FALSE,FALSE,sizeof(struct work_mark));
			g_hash_table_insert(goal_work,g_strdup(name),entries);
		}
		struct work_mark mark={.created=created,.label=states[i].label,.glyph=states[i].glyph,
			.attention=g_str_equal(state,"Needs approval") || g_str_equal(state,"Failed") || g_str_equal(state,"Interrupted"),
			.returned=g_str_equal(state,"Result returned")};
		g_autoptr(PangoLayout) layout=map_tag_name_layout(NULL,mark.label,0);
		int width;
		pango_layout_get_pixel_size(layout,&width,NULL);
		mark.width=width+2*MAP_TAG_PAD;
		g_array_append_val(entries,mark);
		return;
	}
}

// rows: "name\tghost\tlabel\tamber" per line; NULL or "" clears every mark.
void map_hud_muster(const char *rows) {
	if(!muster_marks) muster_marks=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,muster_mark_free);
	g_hash_table_remove_all(muster_marks);
	g_auto(GStrv) lines=g_strsplit(rows?rows:"","\n",-1);
	for(int i=0;lines[i];i++) {
		g_auto(GStrv) f=g_strsplit(lines[i],"\t",4);
		if(g_strv_length(f)<4 || !*f[0]) continue;
		struct muster_mark *m=g_new0(struct muster_mark,1);
		m->ghost=f[1][0]=='1';
		m->amber=f[3][0]=='1';
		if(*f[2]) {
			m->label=g_strdup(f[2]);
			g_autoptr(PangoLayout) layout=map_tag_name_layout(NULL,m->label,0);
			int width;
			pango_layout_get_pixel_size(layout,&width,NULL);
			m->width=width+2*MAP_TAG_PAD;
		}
		g_hash_table_replace(muster_marks,g_strdup(f[0]),m);
	}
	clear_marker_labels();
	redraw_fleet();
}

void map_hud_work_finish(void) {
	clear_marker_labels();
	if(annotations) redraw_fleet();
}

gint64 map_hud_node_created(const char *name) {
	const struct profile_data *record=profile_for(name);
	return record?record->created_at:-1;
}

static const struct work_mark *work_for(const char *name) {
	GArray *entries=goal_work?g_hash_table_lookup(goal_work,name):NULL;
	gint64 created=map_hud_node_created(name);
	for(guint i=0;entries && i<entries->len;i++) {
		const struct work_mark *mark=&g_array_index(entries,struct work_mark,i);
		if(mark->created==created) return mark;
	}
	return NULL;
}

static struct map_label *mothership_label;

static void free_map_label(gpointer data) {
	struct map_label *label=data;
	g_object_unref(label->layout);
	g_free(label);
}

static void clear_marker_labels(void) {
	if(map_labels) g_hash_table_remove_all(map_labels);
	g_clear_pointer(&mothership_label,free_map_label);
}

static double count_width(unsigned count) { return count>99?28:MAP_TAG_COUNT_WIDTH; }

static void count_label(char *text,size_t size,unsigned count) {
	if(count>99) g_strlcpy(text,"99+",size);
	else g_snprintf(text,size,"%u",count);
}

// Settled compartments: the unread count (shown or arriving) and the mark.
static double tag_segments(const char *name) {
	if(!name || !*name) return 0;
	const struct ship_fx *fx=ship_fx_get(name);
	unsigned count=MAX(notice_count(name),fx?fx->count:0);
	const struct reactor_state *r=reactor_for(name);
	gboolean asleep=node_asleep(name);
	const struct muster_mark *muster=muster_for(name);
	return (count?count_width(count):0)+(node_attention(name)?MAP_TAG_MARK_WIDTH:0)+
		(asleep?MAP_TAG_CRYO_WIDTH:r && r->shown?MAP_TAG_REACTOR_WIDTH:0)+(muster?muster->width:0);
}

static struct map_label *new_marker_label(const char *text,double reach,double segs) {
	if(!label_font) map_hud_set_font(shell_font_family(),MAP_TAG_NAME_SIZE);
	struct map_label *label=g_new0(struct map_label,1);
	PangoContext *ctx=pango_font_map_create_context(pango_cairo_font_map_get_default());
	label->layout=pango_layout_new(ctx);
	g_object_unref(ctx);
	pango_layout_set_font_description(label->layout,label_font);
	pango_layout_set_single_paragraph_mode(label->layout,TRUE);
	pango_layout_set_text(label->layout,text,-1);
	int room=MAX(1,(int)floor(fleet.cell_w-fleet.offset-reach-MAP_TAG_GAP-2*MAP_TAG_PAD-segs-4));
	PangoRectangle ink,logical;
	pango_layout_get_pixel_extents(label->layout,&ink,&logical);
	if(MAX(logical.width,ink.x+ink.width)>room) {
		pango_layout_set_width(label->layout,room*PANGO_SCALE);
		pango_layout_set_ellipsize(label->layout,PANGO_ELLIPSIZE_END);
		pango_layout_get_pixel_extents(label->layout,&ink,&logical);
	}
	label->text_w=MAX(logical.width,ink.x+ink.width);
	label->segs=segs;
	return label;
}

static struct map_label *mothership_tag(void) {
	if(!mothership_label)
		mothership_label=new_marker_label("Mothership",FLEET_MOTHERSHIP_REACH*fleet.hull_scale,0);
	return mothership_label;
}

// The printed callout sits above the contact. Hit testing and paint share the offset.
static double chart_baseline(double y,double reach) {
	return shell.machined?y-MIN(22.,reach*.57):y;
}

static void chart_leader(cairo_t *cr,double x,double y,double reach,double reveal) {
	if(!shell.machined || reveal<=0) return;
	double label_y=chart_baseline(y,reach);
	shell_ink(cr,shell.metal_ink,reveal);
	cairo_set_line_width(cr,1.25);
	cairo_move_to(cr,x+reach*.23,y-2);
	cairo_line_to(cr,x+reach*.70,label_y);
	cairo_line_to(cr,x+reach+MAP_TAG_GAP,label_y);
	cairo_stroke(cr);
	cairo_arc(cr,x+reach*.23,y-2,1.7,0,2*G_PI);
	cairo_fill(cr);
}

// The settled tag box (as map_tag_draw paints it), grown by pad.
static graphene_rect_t label_box(const struct map_label *label,double x,double y,double reach,double pad) {
	double w=2*MAP_TAG_PAD+label->text_w+label->segs;
	double left=round(x+reach+MAP_TAG_GAP),top=round(chart_baseline(y,reach)-MAP_TAG_HEIGHT*.5);
	return GRAPHENE_RECT_INIT(left-pad,top-pad,w+1+2*pad,MAP_TAG_HEIGHT+1+2*pad);
}

// Cache the fitted label until its slot, font, shortcut or compartments change.
static struct map_label *map_label_for(const char *name) {
	if (!label_font) map_hud_set_font(shell_font_family(),MAP_TAG_NAME_SIZE);
	if (!map_labels)
		map_labels=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,free_map_label);
	double segs=tag_segments(name);
	struct map_label *label=g_hash_table_lookup(map_labels,name);
	const struct work_mark *work=work_for(name);
	double reach=annotation_reach(name),work_width=0;
	if(work) {
		double available=fleet.cell_w-fleet.offset-reach-MAP_TAG_GAP-2*MAP_TAG_PAD-segs-4;
		// Leave room for a readable Node name before spending it on a word.
		work_width=available>=work->width+3*MAP_TAG_HEIGHT?work->width:MAP_TAG_MARK_WIDTH;
	}
	segs+=work_width;
	if(label && label->segs==segs) return label;
	struct profile_data *record=profile_for(name);
	g_autofree char *title=g_strdup(name);
	title[0]=g_ascii_toupper(title[0]);
	g_autofree char *with_slot=record && record->shortcut?
		g_strdup_printf("%02d  %s",record->shortcut,title):NULL;
	double room=fleet.cell_w-fleet.offset-reach-MAP_TAG_GAP-2*MAP_TAG_PAD-segs-4;
	if(with_slot && room<2*MAP_TAG_HEIGHT) {
		// The shortcut is the stable contact ID in a crowded slot.
		g_autofree char *shortcut=g_strdup_printf("%02d",record->shortcut);
		label=new_marker_label(shortcut,reach,segs);
		pango_layout_set_width(label->layout,-1);
		int w;
		pango_layout_get_pixel_size(label->layout,&w,NULL);
		label->text_w=w;
	} else label=new_marker_label(with_slot?with_slot:title,reach,segs);
	label->work_width=work_width;
	g_hash_table_replace(map_labels,g_strdup(name),label);
	return label;
}

static gboolean is_hovered(const char *name) {
	return hover_ship && g_strcmp0(hover_ship,name)==0;
}

// Paint a Node's tag; returns its painted width. reveal unfolds it from the
// left edge (summon and dismiss).
static double draw_label(cairo_t *cr,const char *name,double x,double y,double reach,
		gboolean receiving,double reveal,gint64 now) {
	const struct map_label *label=map_label_for(name);
	const struct ship_fx *fx=ship_fx_get(name);
	struct map_tag_seg segs[6];
	char count_text[8],previous_text[8],reactor_text[16],cryo_text[24];
	int n=0;
	const struct muster_mark *muster=muster_for(name);
	if(muster && muster->label) {
		GdkRGBA color=muster->amber?map_tag_amber:map_tag_read,fill=color,ink=color;
		fill.alpha=shell.machined?.86:.16;
		if(shell.machined) ink=(GdkRGBA){((shell.metal_ink>>16)&255)/255.,((shell.metal_ink>>8)&255)/255.,(shell.metal_ink&255)/255.,1};
		ink.alpha=1;
		map_tag_seg_text(&segs[n++],muster->label,muster->width,fill,color,ink);
	}
	const struct cryo_mark *cryo=cryo_mark_for(name);
	double cryo_open=!cryo?0:cryo->asleep?fx_progress(cryo->change,now,FX_UNFOLD_US):
		1-fx_progress(cryo->change,now,FX_UNFOLD_US);
	if(cryo_open>0) {
		const struct profile_data *record=profile_for(name);
		gint64 since=record && record->cryo>0?record->cryo:g_get_real_time()/G_USEC_PER_SEC;
		gint64 min=MAX((gint64)0,g_get_real_time()/G_USEC_PER_SEC-since)/60;
		if(min<60) g_snprintf(cryo_text,sizeof cryo_text,"❄ %" G_GINT64_FORMAT "m",min);
		else g_snprintf(cryo_text,sizeof cryo_text,"❄ %" G_GINT64_FORMAT "h",min/60);
		map_tag_seg_text(&segs[n++],cryo_text,MAP_TAG_CRYO_WIDTH*ease3(cryo_open),
			shell_rgba(shell_mix(shell.well,shell.ice,.18),.92),shell_rgba(shell.ice,.85),shell_rgba(shell.ice,1));
	}
	const struct reactor_state *reactor=cryo && cryo->asleep?NULL:reactor_for(name);
	double reactor_open=!reactor?0:reactor->shown?fx_progress(reactor->unfold,now,FX_UNFOLD_US):
		1-fx_progress(reactor->unfold,now,FX_UNFOLD_US);
	if(reactor_open>0) {
		g_snprintf(reactor_text,sizeof reactor_text,"%s %d%%",reactor->ram_kind?"RAM":"CPU",reactor->value);
		double flash=reactor->hot && reactor->flash?1-fx_progress(reactor->flash,now,FX_FLASH_US):0;
		map_tag_seg_reactor(&segs[n++],reactor_text,reactor->value/100.,reactor->hot,reactor_open,flash);
	}
	const struct work_mark *work=work_for(name);
	if(work && label->work_width>0) {
		GdkRGBA color=work->attention?map_tag_amber:work->returned?map_tag_green:map_tag_read;
		GdkRGBA fill=color,ink=color;
		fill.alpha=shell.machined?.86:.16;
		if(shell.machined) ink=(GdkRGBA){((shell.metal_ink>>16)&255)/255.,((shell.metal_ink>>8)&255)/255.,(shell.metal_ink&255)/255.,1};
		ink.alpha=1;
		map_tag_seg_text(&segs[n++],label->work_width==work->width?work->label:work->glyph,label->work_width,fill,color,ink);
	}
	if(fx && fx->count) {
		double open=fx_progress(fx->unfold,now,FX_UNFOLD_US);
		double roll=fx_progress(fx->roll,now,FX_ROLL_US);
		double flash=fx->roll?1-fx_progress(fx->roll,now,FX_FLASH_US):0;
		count_label(count_text,sizeof count_text,fx->count);
		count_label(previous_text,sizeof previous_text,fx->from);
		map_tag_seg_count(&segs[n],count_text,fx->from && roll<1?previous_text:NULL,roll,flash);
		segs[n++].width=count_width(fx->count)*ease3(open);
	}
	double mark=!fx?0:fx->attention?fx_progress(fx->attn,now,FX_ATTN_OPEN_US):
		1-fx_progress(fx->attn,now,FX_ATTN_CLOSE_US);
	if(mark>0) map_tag_seg_attention(&segs[n++],mark);
	gboolean hovered=is_hovered(name);
	struct map_tag_style style;
	map_tag_style_init(&style,MAP_TAG_HEIGHT);
	if(text_color.alpha>0) style.ink=text_color;
	style.edge=node_attention(name)?map_tag_amber:
		receiving||hovered||is_selected(name)?map_tag_bright:
		cryo_cover(name,now)>.5?shell_rgba(shell.ice,.6):map_tag_steel;
	style.glow=hovered?.5:0;
	style.bar=is_active(name);
	style.reveal=reveal;
	if(hovered && hover_start) {
		double t=fx_progress(hover_start,now,FX_TRACE_US);
		if(t<1) style.trace=t;
	}
	if(fx && fx->attention && fx->attn) {
		double t=fx_progress(fx->attn,now,FX_SWEEP_US);
		if(t<1) style.sweep=t;
	}
	style.printed=shell.machined;
	chart_leader(cr,x,y,reach,reveal);
	graphene_rect_t box=map_tag_draw(cr,x+reach+MAP_TAG_GAP,chart_baseline(y,reach),label->layout,segs,n,&style);
	return box.size.width;
}

// Dashed selection ring: twelve still dashes drawn in clockwise from the top;
// open is 0..1 of the dashes shown. The ring passes behind the ship's tag.
static void draw_selection_ring(cairo_t *cr,const char *name,double x,double y,double open) {
	if(open<=0) return;
	const int segments=12;
	const double pitch=2*G_PI/segments,shown=segments*ease3(open);
	graphene_rect_t tag=label_box(map_label_for(name),x,y,annotation_reach(name),2);
	cairo_save(cr);
	cairo_new_path(cr);
	double r=selection_ring_radius()+2;
	cairo_rectangle(cr,x-r,y-r,2*r,2*r);
	cairo_rectangle(cr,tag.origin.x,tag.origin.y,tag.size.width,tag.size.height);
	cairo_set_fill_rule(cr,CAIRO_FILL_RULE_EVEN_ODD);
	cairo_clip(cr);
	cairo_new_path(cr);
	for (int i=0; i<segments && i<shown; ++i) {
		double start=-G_PI/2+i*pitch;
		cairo_new_sub_path(cr);
		cairo_arc(cr,x,y,selection_ring_radius(),start,start+.6*pitch*MIN(1,shown-i));
	}
	source(cr,selected_outline,.94);
	cairo_set_line_width(cr,NODE_SELECTION_WIDTH*fleet.hull_scale);
	cairo_stroke(cr);
	cairo_restore(cr);
}

// The selected ring draws in; the ship that was selected erases its own.
static double ship_ring_open(const char *name,gint64 now) {
	if(is_selected(name)) return fx_progress(select_start,now,FX_RING_IN_US);
	if(unselected_ship && g_strcmp0(unselected_ship,name)==0)
		return 1-fx_progress(unselect_start,now,FX_RING_OUT_US);
	return 0;
}

// Two short white RCS puffs leave the bow sides as a selected ship brakes.
static void draw_rcs(cairo_t *cr,double x,double y,double heading,double p) {
	if(p>=1) return;
	double e=ease3(p);
	cairo_save(cr);
	cairo_translate(cr,x,y);
	cairo_rotate(cr,heading);
	cairo_scale(cr,node_hull_scale(),node_hull_scale());
	cairo_new_path(cr);
	for(int side=-1;side<=1;side+=2) {
		cairo_move_to(cr,side*3.2,-9);
		cairo_line_to(cr,side*(3.2+5*e),-11-4*e);
		cairo_line_to(cr,side*(3.2+2*e),-8);
		cairo_close_path(cr);
	}
	signal_ink(cr,.8,.85*(1-p));
	cairo_fill(cr);
	cairo_restore(cr);
}

// The command packet's closing ring; k is 0..1 through the arrival.
static void paint_closing_ring(cairo_t *cr,double x,double y,double hull,double k) {
	if(k>=1) return;
	double s=fleet.hull_scale;
	cairo_new_path(cr);
	signal_ink(cr,0,.8*(1-k));
	cairo_set_line_width(cr,1.2*s);
	cairo_arc(cr,x,y,hull+12*s*(1-k),0,2*G_PI);
	cairo_stroke(cr);
}

// Hull edge: brighter while hovered or selected, one white flash when a
// window docks.
static GdkRGBA ship_edge_color(const char *name,gboolean receiving,gint64 now) {
	const GdkRGBA hover_edge=signal_rgba(.55,1);
	GdkRGBA edge=receiving?selected_text:is_hovered(name)?hover_edge:is_selected(name)?selected_outline:idle_edge;
	const struct ship_fx *fx=ship_fx_get(name);
	double flash=fx && fx->dock?1-fx_progress(fx->dock,now,FX_DOCK_FLASH_US):0;
	edge.red+=(1-edge.red)*flash;
	edge.green+=(1-edge.green)*flash;
	edge.blue+=(1-edge.blue)*flash;
	double cover=cryo_cover(name,now);
	if(cover>0) {
		GdkRGBA ice=shell_rgba(shell.ice,edge.alpha);
		edge.red+=(ice.red-edge.red)*cover;
		edge.green+=(ice.green-edge.green)*cover;
		edge.blue+=(ice.blue-edge.blue)*cover;
	}
	return edge;
}

// Stasis: a dimmed hull, four still ice brackets in screen orientation and
// one ice ring. Nothing here takes a hit target.
static void draw_stasis(cairo_t *cr,const char *name,double x,double y,double heading,gint64 now) {
	const struct cryo_mark *m=cryo_mark_for(name);
	if(!m) return;
	double cover=cryo_cover(name,now),reach=annotation_reach(name);
	if(cover>0) {
		const struct fleet_point *p;
		unsigned n;
		const struct fleet_art *art;
		cairo_save(cr);
		fleet_hull_space(cr,x,y,node_hull_scale(),heading);
		fleet_hull(FALSE,&p,&n,&art);
		fleet_outline(cr,p,n);
		shell_ink(cr,shell.well,.48*cover);
		cairo_fill_preserve(cr);
		shell_ink(cr,shell.ice,.16*cover);
		cairo_fill(cr);
		cairo_restore(cr);
		const double r=reach+5+(1-cover)*16,arm=9;
		cairo_save(cr);
		shell_ink(cr,shell.ice,.95*cover);
		cairo_set_line_width(cr,1.3);
		cairo_set_line_join(cr,CAIRO_LINE_JOIN_MITER);
		for(int i=0;i<4;i++) {
			const double sx=i==0||i==3?-1:1,sy=i<2?-1:1,cx=x+sx*r,cy=y+sy*r;
			cairo_move_to(cr,cx-sx*arm,cy);
			cairo_line_to(cr,cx-sx*2.5,cy);
			cairo_line_to(cr,cx,cy-sy*2.5);
			cairo_line_to(cr,cx,cy-sy*arm);
		}
		cairo_stroke(cr);
		cairo_restore(cr);
	}
	if(!m->change) return;
	double t,radius,alpha;
	if(m->asleep) {
		t=(now-m->change-FX_CRYO_RING_DELAY_US)/(double)FX_CRYO_RING_US;
		radius=reach+4+(1-ease3(t))*24;alpha=.85*(1-.6*t);
	} else {
		t=(now-m->change)/(double)FX_CRYO_WAKE_RING_US;
		radius=reach+4+ease3(t)*24;alpha=.8*(1-t);
	}
	if(t<0 || t>=1) return;
	cairo_new_sub_path(cr);
	cairo_arc(cr,x,y,radius,0,2*G_PI);
	shell_ink(cr,shell.ice,alpha);
	cairo_set_line_width(cr,1.3);
	cairo_stroke(cr);
}

// Over a Node hull: a braking ship's RCS puffs and the comms arcs, which
// stay ahead of the bow as the hull turns.
// A ghost's dashed contour: ink on Atlas paper, the focus colour on Classic.
static void draw_ghost(cairo_t *cr,const char *name,double x,double y,double heading) {
	if(!muster_ghost(name)) return;
	const struct fleet_point *p;
	unsigned n;
	const struct fleet_art *art;
	cairo_save(cr);
	fleet_hull_space(cr,x,y,node_hull_scale(),heading);
	fleet_hull(FALSE,&p,&n,&art);
	fleet_outline(cr,p,n);
	cairo_restore(cr);
	static const double dash[]={4,3};
	cairo_save(cr);
	cairo_set_dash(cr,dash,2,0);
	cairo_set_line_width(cr,1.3);
	shell_ink(cr,shell.machined?shell.metal_ink:shell.focus,.9);
	cairo_stroke(cr);
	cairo_restore(cr);
}

static void draw_symbol_above(cairo_t *cr,const char *name,double x,double y,double heading,gint64 now) {
	draw_ghost(cr,name,x,y,heading);
	draw_stasis(cr,name,x,y,heading,now);
	if(is_selected(name)) draw_rcs(cr,x,y,heading,fx_progress(select_start,now,FX_RCS_US));
	cairo_save(cr);
	cairo_translate(cr,x,y);cairo_rotate(cr,heading);cairo_translate(cr,-x,-y);
	draw_comms(cr,name,x,y,FLEET_NODE_HALF_HEIGHT*node_hull_scale());
	cairo_restore(cr);
}

static void draw_symbol(cairo_t *cr,const char *name,double x,double y,gboolean receiving,gint64 now) {
	double half = symbol_half();
	struct map_icon *icon = icons == NULL ? NULL : g_hash_table_lookup(icons, name);
	if (!receiving) draw_selection_ring(cr,name,x,y,ship_ring_open(name,now));

	if (icon != NULL) {
		cairo_save(cr);
		cairo_translate(cr, x - half, y - half);
		cairo_scale(cr, 2*half/icon->pixels, 2*half/icon->pixels);
		cairo_set_source_surface(cr, icon->surface, 0, 0);
		cairo_paint_with_alpha(cr, 1-.5*cloak_level(name));
		cairo_restore(cr);
		draw_comms(cr,name,x,y,half);
		return;
	}
	double heading=ship_heading(name);
	GdkRGBA edge=ship_edge_color(name,receiving,now);
	draw_fleet_ship_as(cr,x,y,node_hull_scale(),heading,FALSE,FALSE,is_selected(name),FALSE,
		MAX(cloak_level(name),muster_ghost(name)),ship_thrust(name),&edge);
	draw_symbol_above(cr,name,x,y,heading,now);
}

// draw_symbol for a Node hull, with the plating as a rotated texture
// between a Cairo layer below (ring, thrust) and one above (edge and the
// rest). Returns the layer above, which the caller finishes and destroys,
// or NULL when the texture is unavailable and nothing was appended.
static cairo_t *snapshot_symbol_hull(GtkSnapshot *snap,const graphene_rect_t *bounds,double density,
		const char *name,double x,double y,gboolean receiving,gint64 now) {
	double scale=node_hull_scale(),heading=ship_heading(name),cloak=cloak_level(name),half;
	if(!hull_plating_texture(FALSE,scale*density*HULL_PLATING_SUPERSAMPLE,&half)) return NULL;
	double ring=receiving?0:ship_ring_open(name,now),thrust=cloak>0?0:ship_thrust(name);
	if(ring>0 || thrust>0) {
		cairo_t *cr=gtk_snapshot_append_cairo(snap,bounds);
		draw_selection_ring(cr,name,x,y,ring);
		fleet_hull_space(cr,x,y,scale,heading);
		draw_fleet_ship_under(cr,FALSE,FALSE,thrust);
		cairo_destroy(cr);
	}
	double ghost=muster_ghost(name);
	snapshot_fleet_plating(snap,density,FALSE,x,y,scale,heading,(1-.5*cloak)*(1-.82*ghost));
	cairo_t *cr=gtk_snapshot_append_cairo(snap,bounds);
	if(!ghost) {
		cairo_save(cr);
		fleet_hull_space(cr,x,y,scale,heading);
		draw_fleet_edge(cr,FALSE,scale,cloak,ship_edge_color(name,receiving,now));
		cairo_restore(cr);
	}
	draw_symbol_above(cr,name,x,y,heading,now);
	return cr;
}

struct intro_label {
	GskRenderNode *node;
	double width;
};

static void intro_label_free(gpointer data) {
	struct intro_label *label=data;
	g_clear_pointer(&label->node,gsk_render_node_unref);
	g_free(label);
}

// The opening radar unfolds each tag from its left edge, like a summon.
static void snapshot_intro_label(GtkSnapshot *snap,const graphene_rect_t *bounds,
		struct plane border,double inset,
		const char *name,double x,double y,double reach,double progress) {
	if (progress<=0) return;
	if (!intro_labels)
		intro_labels=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,intro_label_free);
	struct intro_label *label=g_hash_table_lookup(intro_labels,name);
	double left=round(x+reach+MAP_TAG_GAP);
	if (!label) {
		label=g_new0(struct intro_label,1);
		GtkSnapshot *retained=gtk_snapshot_new();
		cairo_t *cr=gtk_snapshot_append_cairo(retained,bounds);
		plane_outline(cr,border,inset);
		cairo_clip(cr);
		label->width=draw_label(cr,name,x,y,reach,FALSE,1,fx_now())+2;
		cairo_destroy(cr);
		label->node=gtk_snapshot_free_to_node(retained);
		g_hash_table_insert(intro_labels,g_strdup(name),label);
	}
	if (!label->node) return;
	double start=shell.machined?bounds->origin.x:left-2;
	graphene_rect_t wipe=GRAPHENE_RECT_INIT(start,bounds->origin.y,(left-start+label->width)*ease3(progress),bounds->size.height);
	gtk_snapshot_push_clip(snap,&wipe);
	gtk_snapshot_append_node(snap,label->node);
	gtk_snapshot_pop(snap);
}

// The map's own boundary: the frame box, or the machined frame's opening.
static struct map_frame_box map_box(int w,int h) {
	return map_frame_opening(map_frame_layout(w,h,outer_margin,panel_home_gap()),map_frame_bands(shell.machined,tray_corner));
}

static struct plane border_plane(int w,int h,double *inset) {
	struct map_frame_box box=map_box(w,h);
	*inset=map_frame_content_inset(map_frame_content_padding(box,inner_padding)+.5);
	return (struct plane){box.x,box.y,box.width,box.height};
}

static void sync_arcade_layout(void) {
	if(!arcade_layer) return;
	struct map_frame_box box=map_box(view_w,view_h);
	// Keep the normal two frame strokes visible above the dock. Only the
	// inset game field is opaque, and its corners follow the existing frame.
	double pad=MAP_ARCADE_FRAME_INSET;
	map_arcade_layout(arcade_layer,box.x+pad,box.y+pad,
		box.width-2*pad,box.height-2*pad);
}

static void sync_layers(void) {
	if (!intro_layer) return;
	gboolean paint=showing_map && !intro_suppressed;
	gboolean intro=paint && intro_tick!=0;
	gint64 reveal_start=MAP_INTRO_FRAME_US+intro_scan_us;
	gboolean frame=paint && (!intro || intro_elapsed>=MAP_INTRO_FRAME_US);
	gboolean reveal=intro && intro_elapsed>=reveal_start;
	gboolean world=paint && !arcade_playing;
	gtk_widget_set_visible(arcade_layer,paint && arcade_playing);
	gtk_widget_set_visible(canvas,frame);
	gtk_widget_set_visible(annotations,world && (!intro || reveal));
	gtk_widget_set_visible(route_layer,world && (!intro ||
		(reveal && map_intro_beats_at(intro_elapsed-reveal_start).icon>=1)));
	gtk_widget_set_visible(notice_layer,world && (!intro || reveal));
	gtk_widget_set_visible(zone_layer,world && !intro);
	gtk_widget_set_visible(device_layer,world && !intro);
	gtk_widget_set_visible(wifi_layer,world && !intro);
	gtk_widget_set_visible(origin_layer,world && (!intro ||
		(reveal && map_intro_beats_at(intro_elapsed-reveal_start).icon>=1)));
	// The fast scan has its own surface. Hide, rather than just stop
	// invalidating, the opening widget so GTK cannot keep a cached frame.
	gtk_widget_set_visible(intro_layer,intro && !reveal && (!frame || !native_radar));
	sync_detail();
	sync_planet_detail();
	sync_wifi_detail();
	gtk_widget_set_visible(fps,fps_enabled && world && !intro);
	gtk_widget_set_visible(GTK_WIDGET(hud),paint);
	gboolean tray=world && on_home && !intro && !relay_node && !retract_tick;
	if(tray_visible!=tray) {
		tray_visible=tray;
		if(tray_visibility_changed) tray_visibility_changed(tray);
	}
	sync_pin_layout();
	sync_route_motion();
	if(!fx_visible()) set_hover_ship(NULL);
	fx_sync();
	reconcile_unread_all();
}

gboolean map_hud_arcade_active(void) {return arcade_playing;}

gboolean map_hud_arcade_start(void) {
	if(!arcade_layer || !showing_map || !on_home || intro_suppressed ||
	   !map_frame_available(view_w,view_h,panel_home_gap()) || arcade_playing) return FALSE;
	arcade_playing=TRUE;
	sync_arcade_layout();
	map_hud_finish_effect();
	map_arcade_start(arcade_layer);
	map_pointer_aim_enabled(TRUE);
	return TRUE;
}

void map_hud_arcade_stop(void) {
	if(!arcade_playing) return;
	arcade_playing=FALSE;
	map_pointer_aim_enabled(FALSE);
	map_arcade_stop(arcade_layer);
	sync_layers();
	redraw_fleet();
}

void map_hud_arcade_focus(gboolean have_focus) {
	if(arcade_playing) {
		map_arcade_focus(arcade_layer,have_focus);
		map_pointer_aim_enabled(have_focus);
	}
}

void panel_map_weapon(gboolean plasma,gboolean pressed) {
	if(arcade_playing) map_arcade_weapon(arcade_layer,plasma,pressed);
}

void panel_map_aim(gboolean valid,double x,double y) {
	if(arcade_playing) map_arcade_aim(arcade_layer,valid,x,y);
}

gboolean map_hud_arcade_key(guint key,gboolean pressed) {
	return arcade_playing && map_arcade_key(arcade_layer,key,pressed);
}

typedef GtkWidget MapOpening;
typedef GtkWidgetClass MapOpeningClass;
G_DEFINE_TYPE(MapOpening,map_opening,GTK_TYPE_WIDGET)

static void opening_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	if (native_radar && intro_elapsed>=MAP_INTRO_FRAME_US) return;
	int w=gtk_widget_get_width(widget),h=gtk_widget_get_height(widget);
	if (!map_frame_available(w,h,panel_home_gap())) return;
	double inset;
	struct plane frame=border_plane(w,h,&inset);
	graphene_rect_t bounds=GRAPHENE_RECT_INIT(frame.x,frame.y,frame.width,frame.height);
	map_intro_snapshot(snap,bounds,intro_elapsed,intro_scan_us,&border_color,NULL);
}
static void map_opening_class_init(MapOpeningClass *class) {
	GTK_WIDGET_CLASS(class)->snapshot=opening_snapshot;
}
static void map_opening_init(MapOpening *self) {
	gtk_widget_set_can_target(GTK_WIDGET(self),FALSE);
	gtk_widget_set_hexpand(GTK_WIDGET(self),TRUE);
	gtk_widget_set_vexpand(GTK_WIDGET(self),TRUE);
}

static gboolean intro_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer data) {
	(void)widget;(void)data;
	if(!map_hud_animation_frame(clock)) return G_SOURCE_CONTINUE;
	gint64 now=gdk_frame_clock_get_frame_time(clock);
	if (!intro_start) intro_start=now;
	intro_elapsed=now-intro_start;
	if (intro_elapsed>=MAP_INTRO_FRAME_US+intro_scan_us+MAP_INTRO_REVEAL_US) {
		intro_tick=0;
		if (native_radar) { map_radar_end();native_radar=FALSE; }
		clear_intro_labels();
		sync_layers();
		gtk_widget_queue_draw(annotations);
		return G_SOURCE_REMOVE;
	}
	sync_layers();
	if (intro_elapsed<MAP_INTRO_FRAME_US) {
		if (!radar_tried && gtk_widget_get_mapped(GTK_WIDGET(hud))) {
			radar_tried=TRUE;
			native_radar=map_radar_begin(hud);
		}
		gtk_widget_queue_draw(intro_layer);
	} else if (intro_elapsed<MAP_INTRO_FRAME_US+intro_scan_us) {
		if (native_radar) {
			int w=gtk_widget_get_width(stage_widget),h=gtk_widget_get_height(stage_widget);
			double inset;
			struct plane frame=border_plane(w,h,&inset);
			graphene_rect_t bounds=GRAPHENE_RECT_INIT(frame.x,frame.y,frame.width,frame.height);
			if (!map_frame_available(w,h,panel_home_gap()) || !map_radar_step(hud,bounds,intro_elapsed-MAP_INTRO_FRAME_US,
					intro_scan_us,&border_color,NULL)) {
				map_radar_end();
				native_radar=FALSE;
				sync_layers();
			}
		}
		if (!native_radar) gtk_widget_queue_draw(intro_layer);
	} else {
		if (native_radar) { map_radar_end();native_radar=FALSE; }
		gtk_widget_queue_draw(annotations);
	}
	return G_SOURCE_CONTINUE;
}

static void stop_intro(void) {
	if (native_radar) map_radar_end();
	native_radar=radar_tried=FALSE;
	if (intro_tick) gtk_widget_remove_tick_callback(wallpaper_clock(),intro_tick);
	intro_tick=0;
	intro_start=intro_elapsed=0;
	clear_intro_labels();
}

static gboolean content_contains(struct plane frame,double inset,double x,double y);

void map_hud_open_effect(int animation) {
	static gboolean shown_before;
	stop_intro();
	start_notice_transit(animation);
	intro_suppressed=FALSE;
	struct map_frame_box box=map_frame_layout(view_w,view_h,outer_margin,panel_home_gap());
	intro_scan_us=map_intro_scan_us(box.width);
	if (!shown_before && animation!=MAP_ANIMATION_OFF)
		intro_tick=gtk_widget_add_tick_callback(wallpaper_clock(),intro_frame,NULL,NULL);
	shown_before=TRUE;
	sync_layers();
}

void map_hud_finish_effect(void) {
	stop_intro();
	sync_layers();
	if (annotations) gtk_widget_queue_draw(annotations);
}

void map_hud_dismiss_effect(void) {
	intro_suppressed=TRUE;
	map_hud_finish_effect();
	wallpaper_update_frost(FALSE,outer_margin);
}

static gboolean content_contains(struct plane frame,double inset,double x,double y) {
	double m=.5+inset;
	double l=x-frame.x-m,t=y-frame.y-m,r=frame.x+frame.width-x-m,b=frame.y+frame.height-y-m;
	double c=MAX(0,MAP_FRAME_CUT-inset*(2-G_SQRT2));
	if(notch()!=MAP_TRAY_HIDDEN) {
		double edge_y=map_tray_bottom(notch())?b:t;
		double edge_x=map_tray_left(notch())?l:r;
		double shoulder=map_tray_shoulder((struct map_frame_box){frame.x,frame.y,frame.width,frame.height});
		if(edge_y<MAP_TRAY_DEPTH &&
				edge_x+edge_y<frame.width-shoulder-1+inset*(G_SQRT2-2)) return FALSE;
		if(edge_x<MAP_FRAME_CUT && edge_x+edge_y<c+MAP_TRAY_DEPTH) return FALSE;
	}
	return l>=0 && t>=0 && r>=0 && b>=0 && l+t>=c && l+b>=c && r+t>=c && r+b>=c;
}

// True when a box, with a pixel for the clip's antialiasing, lies wholly
// inside the content, so painting it needs no frame clip. Away from the tray
// band the content is convex and its corners decide; a box in the band
// keeps the clip.
static gboolean content_holds(struct plane frame,double inset,const graphene_rect_t *box) {
	double l=box->origin.x-1,t=box->origin.y-1;
	double r=box->origin.x+box->size.width+1,b=box->origin.y+box->size.height+1;
	if(notch()!=MAP_TRAY_HIDDEN) {
		double edge=map_tray_bottom(notch())?frame.y+frame.height-b:t-frame.y;
		if(edge<MAP_TRAY_DEPTH+inset+2) return FALSE;
	}
	return content_contains(frame,inset,l,t) && content_contains(frame,inset,r,t) &&
		content_contains(frame,inset,l,b) && content_contains(frame,inset,r,b);
}

static void profile_detail_actions(struct profile_layout *layout,gboolean is_default,const struct profile_data *record) {
	if(shell.machined) {
		// The machined key carries its word, "Connect", beside the arrow.
		layout->fly.x-=PROFILE_CONNECT_LABEL;
		layout->fly.w+=PROFILE_CONNECT_LABEL;
		layout->stealth.x-=PROFILE_CONNECT_LABEL;
	}
	if(is_default) layout->stealth=(struct profile_rect){0};
	else if(record && record->empty) {
		layout->turn_back=layout->stealth;
		layout->turn_back.x-=PROFILE_ACTION+8;
	} else if(record && cryo_toggle) {
		// A Node with apps offers Cryosleep, or Thaw while asleep.
		layout->cryo=layout->stealth;
		layout->cryo.x-=PROFILE_ACTION+8;
	}
}

// Detail layout for a ship; (x, y) is its anchor.
static gboolean profile_layout_for(const char *name,int w,int h,struct profile_layout *layout,
		struct profile_data **record,double *anchor_x,double *anchor_y) {
	if (!name) return FALSE;
	double x,y,inset;
	struct plane frame=border_plane(w,h,&inset), nodes=node_plane(w,h);
	gboolean is_default=!*name;
	if (is_default) map_origin_point(&x,&y);
	else if (!marker(nodes,name,&x,&y)) return FALSE;
	if (!content_contains(frame,inset,x,y)) return FALSE;
	*anchor_x=x;
	*anchor_y=y;
	double margin=inset+9+PROFILE_RIM_GAP;
	struct profile_rect safe={frame.x+margin,frame.y+margin,frame.width-2*margin,frame.height-2*margin-MIN(guide_height,frame.height*.33)};
	safe.y+=tray_top_space();
	safe.h-=tray_top_space()+tray_bottom_space();
	if(goal_bottom>safe.y && safe.h-(goal_bottom-safe.y)>=profile_height(profile_for(name))) {
		safe.h-=goal_bottom-safe.y;
		safe.y=goal_bottom;
	}
	*record=profile_for(name);
	// Keep the card next to the selected Node on the right when it fits.
	// Its painted rim must clear the whole tag as well as the symbol.
	double reach=is_default?FLEET_MOTHERSHIP_REACH*fleet.hull_scale:annotation_reach(name);
	const struct map_label *label=is_default?mothership_tag():map_label_for(name);
	graphene_rect_t tag=label_box(label,x,y,reach,0);
	// Prefer the approved width. Compact only when no side fits at that size.
	double height=profile_height(*record);
	double radius=is_default?reach:painted_marker_radius(name);
	for (int preferred=374; preferred>=226; preferred-=37) {
		for(enum profile_side side=PROFILE_RIGHT; side<PROFILE_SIDE_COUNT; ++side) {
			double reserve=side==PROFILE_RIGHT?MAX(radius,tag.origin.x+tag.size.width-x):radius;
			if (!profile_place_on(layout,safe,x,y,reserve,height,preferred,side)) continue;
			profile_detail_actions(layout,is_default,*record);
			return TRUE;
		}
	}
	// A small frame can fit the card without enough space on any one side.
	if (safe.w<226 || safe.h<height) return FALSE;
	double card_width=MIN(374,safe.w);
	profile_layout_box(layout,CLAMP(x-card_width*.5,safe.x,safe.x+safe.w-card_width),
		CLAMP(y-height*.5,safe.y,safe.y+safe.h-height),card_width,height);
	profile_detail_actions(layout,is_default,*record);
	return TRUE;
}

static gboolean profile_layout_at(int w,int h,struct profile_layout *layout,struct profile_data **record) {
	double x,y;
	return selected_node && detail_open && profile_layout_for(selected_node,w,h,layout,record,&x,&y);
}

// Detail takes no clicks until it has unfolded.
static gboolean detail_ready(void) {
	return fx_progress(detail_start,fx_now(),FX_DETAIL_IN_US)>=1;
}

static gboolean refresh_detail_age(gpointer unused) {
	(void)unused;
	gtk_widget_queue_draw(detail_layer);
	return G_SOURCE_CONTINUE;
}

static void sync_detail(void) {
	if (!detail_layer) return;
	gboolean visible=!comms_right && ((detail_open && selected_node) || detail_fold) && on_home && showing_map &&
		!intro_tick && !intro_suppressed && !arcade_playing && !relay_node && !retract_tick;
	gtk_widget_set_visible(detail_layer,visible);
	if (!visible) {
		detail_pressed=0;
		g_clear_handle_id(&detail_age_refresh,g_source_remove);
	}
	else if (!detail_age_refresh) detail_age_refresh=g_timeout_add_seconds(60,refresh_detail_age,NULL);
}

static gboolean detail_at(int w,int h,double x,double y,struct profile_layout *layout) {
	struct profile_data *record;
	return detail_layer && gtk_widget_get_visible(detail_layer) &&
		profile_layout_at(w,h,layout,&record) && profile_contains(layout->card,PROFILE_CORNER,x,y);
}

void map_hud_press(gboolean down,double x,double y) {
	enum device_control device=down?planet_control_at(x,y):DEVICE_NO_CONTROL;
	if(device!=planet_pressed) {
		planet_pressed=device;
		gtk_widget_queue_draw(planet_detail_layer);
	}
	enum wifi_control network=down?wifi_control_at(x,y):WIFI_NO_CONTROL;
	if(network!=wifi_pressed) {
		wifi_pressed=network;
		gtk_widget_queue_draw(planet_detail_layer);
	}
	struct profile_layout card;
	int pressed=0;
	if(down && annotations && detail_ready() &&
		detail_at(gtk_widget_get_width(annotations),gtk_widget_get_height(annotations),x,y,&card))
		pressed=profile_contains(card.fly,PROFILE_FLY_CORNER,x,y)?1:
			profile_contains(card.stealth,PROFILE_FLY_CORNER,x,y)?2:
			profile_contains(card.turn_back,PROFILE_FLY_CORNER,x,y)?3:
			profile_contains(card.cryo,PROFILE_FLY_CORNER,x,y)?4:0;
	if(pressed==detail_pressed) return;
	detail_pressed=pressed;
	gtk_widget_queue_draw(detail_layer);
}

void map_hud_set_stealth_handler(void (*toggle)(const char *)) { stealth_toggle=toggle; }
static void (*selection_changed)(void);
void map_hud_set_selection_handler(void (*changed)(void)) { selection_changed=changed; }

void map_hud_set_turn_back_handler(void (*activate)(const char *)) { turn_back_node=activate; }

void map_hud_set_cryo_handler(void (*toggle)(const char *,gboolean wake)) { cryo_toggle=toggle; }

// Route dashes and the selection ring hold still; only their draw-in and
// erase play once (fx), so there is no route tick to pause.
void map_hud_pause_route(void) {}

static void sync_route_motion(void) {
	sync_drift_motion();
}

void map_hud_allow_route(gboolean enable) {
	route_allowed=enable;
	if(!enable) {
		if(handoff_start) {handoff_start=0;g_clear_pointer(&handoff_from,g_free);g_clear_pointer(&handoff_to,g_free);fx_redraw();}
		stop_home_trace();
		set_hover_ship(NULL);
	}
	fx_sync();
	sync_route_motion();
	// Music pauses with the route: focus loss or Motion Off. An occluded
	// surface receives no frames, so its loop stops on its own.
	sync_zone_tick();
	// A count that rose while Home was paused rolls on the focused Home.
	if(enable) reconcile_unread_all();
}

static void reset_route(void) {}

// Selecting draws the ring in, the route out and two RCS puffs.
static void begin_select(void) {
	select_start=fx_start();
	if(select_start) fx_kick();
}

// The ship that was selected erases its ring and route.
static void begin_unselect(void) {
	g_clear_pointer(&unselected_ship,g_free);
	unselect_start=0;
	if(!selected_node || !*selected_node || !fx_animate()) return;
	unselected_ship=g_strdup(selected_node);
	unselect_start=fx_now();
	fx_kick();
}

// An open Detail folds back toward its ship; the selection changes at once.
static void begin_detail_fold(void) {
	g_clear_pointer(&detail_fold,g_free);
	if(!detail_open || !selected_node || !detail_layer || !gtk_widget_get_visible(detail_layer) ||
			!fx_animate()) return;
	gint64 now=fx_now();
	double open=fx_progress(detail_start,now,FX_DETAIL_IN_US);
	if(open<=0) return;
	detail_fold=g_strdup(selected_node);
	// A half-open card folds from where it is.
	detail_fold_start=now-(gint64)((1-open)*FX_DETAIL_OUT_US);
	fx_kick();
}

gboolean map_hud_deselect(void) {
	gboolean planet=map_hud_window_cancel();
	planet|=clear_planet_detail();
	planet|=clear_wifi_detail();
	if (!selected_node) return planet;
	begin_detail_fold();
	begin_unselect();
	g_clear_pointer(&selected_node,g_free);
	detail_open=FALSE;
	detail_start=select_start=0;
	sync_detail();
	reset_route();
	redraw_fleet();
	if(selection_changed) selection_changed();
	return TRUE;
}

// Disconnect and Connect restore a selection at its end state.
void map_hud_restore_selection(const char *name) {
	if (!name || (*name && (!names || !g_strv_contains((const char *const *)names,name)))) return;
	clear_planet_detail();
	clear_wifi_detail();
	begin_detail_fold();
	if(g_strcmp0(selected_node,name)!=0) begin_unselect();
	g_free(selected_node);
	selected_node=g_strdup(name);
	detail_open=FALSE;
	detail_start=select_start=0;
	sync_detail();
	sync_route_motion();
	redraw_fleet();
	if(selection_changed) selection_changed();
}

// A hull or its whole tag. Hulls win over tags.
static const char *node_at(int w,int h,double px,double py) {
	double inset;
	struct plane frame=border_plane(w,h,&inset), plane=node_plane(w,h);
	if (!content_contains(frame,inset,px,py)) return NULL;
	graphene_point_t point=GRAPHENE_POINT_INIT(px,py);
	if(comms_right) {
		double x,y;
		map_origin_point(&x,&y);
		double reach=FLEET_MOTHERSHIP_REACH*fleet.hull_scale;
		graphene_rect_t tag=label_box(mothership_tag(),x,y,reach,0);
		if((fabs(px-x)<=reach*.56 && fabs(py-y)<=reach) || graphene_rect_contains_point(&tag,&point)) return "";
	}
	for (int pass=0; pass<2; ++pass) for (char **n=names; n && *n; ++n) {
		double x,y;
		if (!marker(plane,*n,&x,&y)) continue;

		if (!content_contains(frame,inset,x,y)) continue;
		if (pass==0) {
			double radius=MAX(12,painted_marker_radius(*n));
			if (fabs(px-x)<=radius && fabs(py-y)<=radius) return *n;
			continue;
		}
		graphene_rect_t tag=label_box(map_label_for(*n),x,y,annotation_reach(*n),0);
		if (graphene_rect_contains_point(&tag,&point)) return *n;
	}
	return NULL;
}

const char *map_hud_selected(void) { return selected_node; }

static gboolean contact_anchor(const char *name,double *x,double *y) {
	if(!name) return FALSE;
	if(*name) return marker(node_plane(view_w,view_h),name,x,y);
	map_origin_point(x,y);
	return TRUE;
}

// The internal @home endpoint identifies the flagship even if a Node is named Home.
static gboolean handoff_anchor(const char *name,double *x,double *y) {
	return name && *name && contact_anchor(g_str_equal(name,"@home")?"":name,x,y);
}
void map_hud_handoff(const char *from,const char *to) {
	double x,y;
	if(!fx_animate() || !from || !to || g_str_equal(from,to) ||
			!handoff_anchor(from,&x,&y) || !handoff_anchor(to,&x,&y)) return;
	g_free(handoff_from);g_free(handoff_to);
	handoff_from=g_strdup(from);
	handoff_to=g_strdup(to);
	handoff_start=fx_start();
	fx_kick();
}

static graphene_rect_t contact_bounds(const char *name,double x,double y) {
	gboolean flagship=!*name;
	double reach=flagship?FLEET_MOTHERSHIP_REACH*fleet.hull_scale:annotation_reach(name);
	double radius=flagship?reach:painted_marker_radius(name);
	const struct map_label *label=flagship?mothership_tag():map_label_for(name);
	graphene_rect_t hull=GRAPHENE_RECT_INIT(x-radius,y-radius,2*radius,2*radius);
	graphene_rect_t tag=label_box(label,x,y,reach,0);
	graphene_rect_union(&hull,&tag,&hull);
	return hull;
}

gboolean map_hud_place_contact_detail(const char *name,int width,int height,
		int left,int top,int right,int bottom,int *x,int *y) {
	double ax,ay;
	top=MIN(MAX(top,goal_bottom),MAX(top,bottom-height));
	if(!contact_anchor(name,&ax,&ay)) return FALSE;
	graphene_rect_t anchor=contact_bounds(name,ax,ay);
	double edge_x=anchor.origin.x+anchor.size.width;
	double edge_y=anchor.origin.y+anchor.size.height;
	const int gap=12;
	double candidates[][2]={
		{edge_x+gap,ay-height*.36},
		{ax-width*.26,anchor.origin.y-height-gap},
		{ax-width*.26,edge_y+gap},
		{anchor.origin.x-width-gap,ay-height*.36},
		{right-width,top},
		{right-width,bottom-height},
	};
	double best=G_MAXDOUBLE;
	for(size_t i=0;i<G_N_ELEMENTS(candidates);i++) {
		int px=CLAMP((int)candidates[i][0],left,MAX(left,right-width));
		int py=CLAMP((int)candidates[i][1],top,MAX(top,bottom-height));
		graphene_rect_t area=GRAPHENE_RECT_INIT(px,py,width,height);
		double overlap=0;
		for(char **n=names;n && *n;++n) {
			if(!**n) continue;
			double nx,ny;
			if(!contact_anchor(*n,&nx,&ny)) continue;
			graphene_rect_t ship=contact_bounds(*n,nx,ny),shared;
			if(graphene_rect_intersection(&area,&ship,&shared))
				overlap+=shared.size.width*shared.size.height*(g_str_equal(*n,name)?4:1);
		}
		double hx,hy;
		map_origin_point(&hx,&hy);
		graphene_rect_t origin=contact_bounds("",hx,hy), shared;
		if(graphene_rect_intersection(&area,&origin,&shared))
			overlap+=shared.size.width*shared.size.height*(*name?1:4);
		if(overlap<best) {
			best=overlap;
			*x=px;
			*y=py;
		}
		if(!overlap) break;
	}
	return TRUE;
}

// A click selects a ship and opens its Detail. A keyboard walk selects only;
// Space then opens or folds the Detail of the selected ship.
static void select_contact(const char *name,gboolean with_detail) {
	if(name && *name && (!names || !g_strv_contains((const char *const *)names,name))) return;
	clear_planet_detail();
	clear_wifi_detail();
	if(g_strcmp0(selected_node,name)==0) {
		if(!name || detail_open || !with_detail) return;
		detail_start=fx_start();
	} else {
		begin_detail_fold();
		begin_unselect();
		g_free(selected_node);
		selected_node=g_strdup(name);
		reset_route();
		begin_select();
		// Detail unfolds once the ring has drawn in.
		detail_start=with_detail && select_start?select_start+FX_DETAIL_DELAY_US:0;
	}
	detail_open=with_detail && selected_node!=NULL;
	if(detail_start) fx_kick();
	sync_detail();
	sync_route_motion();
	redraw_fleet();
	if(selection_changed) selection_changed();
}

void map_hud_select_contact(const char *name) {
	select_contact(name,TRUE);
}

// Selects a ship and draws its route without opening Detail.
void map_hud_mark_contact(const char *name) {
	select_contact(name,FALSE);
}

static gboolean toggle_detail(void) {
	if(!selected_node || !*selected_node) return FALSE;
	if(!detail_open) {
		select_contact(selected_node,TRUE);
		return TRUE;
	}
	begin_detail_fold();
	detail_open=FALSE;
	detail_start=0;
	sync_detail();
	redraw_fleet();
	return TRUE;
}

// Ships in shortcut-number order, then any without a number in catalog order.
static const char *fleet_next(const char *from,gboolean reverse) {
	const char *order[64];
	guint n=0;
	for(int slot=2;slot<=9 && n<G_N_ELEMENTS(order);slot++) {
		const char *name=map_hud_shortcut(slot);
		if(name && *name) order[n++]=name;
	}
	for(char **name=names;name && *name && n<G_N_ELEMENTS(order);++name) {
		if(!**name) continue;
		struct profile_data *record=profile_for(*name);
		if(!record || record->shortcut<2 || record->shortcut>9) order[n++]=*name;
	}
	if(!n) return NULL;
	if(from && *from) for(guint i=0;i<n;i++) if(g_str_equal(order[i],from)) {
		if(reverse) return i?order[i-1]:NULL;
		return i+1<n?order[i+1]:NULL;
	}
	return order[reverse?n-1:0];
}

void map_hud_click(double px,double py,void (*connect)(const char *)) {
	if (!annotations || !showing_map || intro_tick || intro_suppressed) return;
	if(planet_card_click(px,py)) return;
	if(wifi_card_click(px,py)) return;
	int w=gtk_widget_get_width(annotations),h=gtk_widget_get_height(annotations);
	struct profile_layout card;
	if (detail_at(w,h,px,py,&card)) {
		// An unfolding card swallows the click without acting.
		if (!detail_ready()) return;
		if (connect && profile_contains(card.fly,PROFILE_FLY_CORNER,px,py)) connect(selected_node);
		else if (stealth_toggle && profile_contains(card.stealth,PROFILE_FLY_CORNER,px,py)) {
			g_autofree char *node=g_strdup(selected_node);
			stealth_toggle(node);
		} else if(turn_back_node && profile_contains(card.turn_back,PROFILE_FLY_CORNER,px,py)) {
			g_autofree char *node=g_strdup(selected_node);
			turn_back_node(node);
		} else if(cryo_toggle && profile_contains(card.cryo,PROFILE_FLY_CORNER,px,py)) {
			g_autofree char *node=g_strdup(selected_node);
			cryo_toggle(node,node_asleep(node));
		}
		return;
	}
	double inset;
	struct plane frame=border_plane(w,h,&inset);
	const char *selected=node_at(w,h,px,py);
	if(!selected && content_contains(frame,inset,px,py)) {
		const char *path;
		// Wi-Fi paints over Bluetooth, so its beacons hit first.
		if(wifi_at(px,py,&path)) {
			open_wifi_detail(path,FALSE);
			return;
		}
		enum map_device_hit hit=planet_at(px,py,&path);
		if(hit==MAP_DEVICE_PLANET) open_planet_detail(path,FALSE);
		if(hit!=MAP_DEVICE_MISS) return;
	}
	map_hud_select_contact(selected);
}

typedef GtkWidget MapSteadyFrame;
typedef GtkWidgetClass MapSteadyFrameClass;
G_DEFINE_TYPE(MapSteadyFrame,map_steady_frame,GTK_TYPE_WIDGET)
static void push_route_clip(GtkSnapshot *snap,struct plane frame,double inset);

/* Blur's HUD scrim, the lowest HUD layer inside the frame: a light uniform
 * scrim, a vignette that darkens the frame edges and a darker lower band, so
 * the HUD reads over a detailed wallpaper. Gradient render nodes, redrawn only
 * with the frame (resize, background or a window grab), never per frame. */
static void snapshot_blur_scrim(GtkSnapshot *snap,struct plane frame,double inset) {
	graphene_rect_t bounds=GRAPHENE_RECT_INIT(frame.x,frame.y,frame.width,frame.height);
	double W=frame.width,H=frame.height;
	push_route_clip(snap,frame,inset);
	if(shell.machined) {
		GdkRGBA tint={((shell.metal>>16)&255)/255.,((shell.metal>>8)&255)/255.,(shell.metal&255)/255.,.24};
		GskColorStop stops[]={{0,tint},{1,tint}};
		stops[1].color.alpha=.68;
		gtk_snapshot_append_linear_gradient(snap,&bounds,&GRAPHENE_POINT_INIT(frame.x,frame.y),
			&GRAPHENE_POINT_INIT(frame.x+W,frame.y+H*.3),stops,G_N_ELEMENTS(stops));
		gtk_snapshot_pop(snap);
		return;
	}
	const GdkRGBA scrim=shell_rgba(shell.well,.26);
	gtk_snapshot_append_color(snap,&scrim,&bounds);
	double radius=MAX(1,.62*W),inner=CLAMP(.25*H/radius,0,.99);
	const GskColorStop vignette[]={
		{0,{2/255.,6/255.,10/255.,0}},
		{1,{2/255.,6/255.,10/255.,.55}},
	};
	gtk_snapshot_append_radial_gradient(snap,&bounds,
		&GRAPHENE_POINT_INIT(frame.x+.5*W,frame.y+.45*H),radius,radius,inner,1,
		vignette,G_N_ELEMENTS(vignette));
	const GskColorStop band[]={
		{0,{2/255.,6/255.,10/255.,0}},
		{1,{2/255.,6/255.,10/255.,.5}},
	};
	gtk_snapshot_append_linear_gradient(snap,&bounds,
		&GRAPHENE_POINT_INIT(frame.x,frame.y+.62*H),&GRAPHENE_POINT_INIT(frame.x,frame.y+H),
		band,G_N_ELEMENTS(band));
	gtk_snapshot_pop(snap);
}

static void steady_frame_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	int w=gtk_widget_get_width(widget),h=gtk_widget_get_height(widget);
	if (!map_frame_available(w,h,panel_home_gap())) return;
	double inset;
	struct plane frame=border_plane(w,h,&inset);
	graphene_rect_t bounds=GRAPHENE_RECT_INIT(frame.x,frame.y,frame.width,frame.height);
	// Like Color, the scrim fills the whole frame interior.
	if(map_background==MAP_BACKGROUND_BLUR) snapshot_blur_scrim(snap,frame,0);
	if(map_background==MAP_BACKGROUND_COLOR || home_dragging) {
		cairo_t *cr=gtk_snapshot_append_cairo(snap,&bounds);
		if(map_background==MAP_BACKGROUND_COLOR) {
			plane_outline(cr,frame,0);
			source(cr,map_background_color,1);
			cairo_fill(cr);
		}
		if(home_dragging) {
			plane_outline(cr,frame,inset);
			shell_ink(cr,shell.well,.42);
			cairo_fill(cr);
		}
		cairo_destroy(cr);
	}
	// The plate is drawn around the opening, on the full frame box.
	const struct map_frame_box outer=map_frame_layout(w,h,outer_margin,panel_home_gap());
	bounds=GRAPHENE_RECT_INIT(outer.x,outer.y,outer.width,outer.height);
	map_frame_snapshot(snap,bounds,&border_color,tray_corner);
}
static void map_steady_frame_class_init(MapSteadyFrameClass *c) {
	GTK_WIDGET_CLASS(c)->snapshot=steady_frame_snapshot;
}
static void map_steady_frame_init(MapSteadyFrame *self) {
	gtk_widget_set_can_target(GTK_WIDGET(self),FALSE);
}
typedef GtkWidget MapAnnotations;
typedef GtkWidgetClass MapAnnotationsClass;
G_DEFINE_TYPE(MapAnnotations,map_annotations,GTK_TYPE_WIDGET)

static void map_hud_rendered(void);

/* Two passes keep labels above every icon. */
// Slot zero is shared by the hull, all routes and Default Node detail.
static void map_origin_point(double *x,double *y) {
	struct map_drift_pose pose;
	if(ship_pose("",&pose)) {*x=pose.x;*y=pose.y;return;}
	fleet_point(node_plane(view_w,view_h),0,x,y);
}

static gboolean route_endpoint(struct plane map,struct plane frame,double inset,const char *name,double *x,double *y) {
	if(!name || !*name || !marker(map,name,x,y)) return FALSE;
	return content_contains(frame,inset+3,*x,*y);
}

struct route_span { double first,last; };

// Compute the parameter of the ray where it reaches the padded painted
// outline, not the icon's bounding box or a fixed pixel distance.
static gboolean route_visible_span(double hx,double hy,double x,double y,struct route_span *span) {
	double length=hypot(x-hx,y-hy);
	if(length<=0.01) return FALSE;
	double dx=(x-hx)/length,dy=(y-hy)/length;
	const double clear=3*fleet.hull_scale, half_route=.65*fleet.hull_scale;
	double border=selection_ring_radius()+NODE_SELECTION_WIDTH*.5*fleet.hull_scale+clear+half_route;
	// Measure the exit in hull coordinates: undo Mothership's heading.
	double h=ship_heading(""),c=cos(h),s=sin(h);
	span->first=fleet_route_exit(fleet_mothership,FLEET_COUNT(fleet_mothership),
		fleet.hull_scale*FLEET_MOTHERSHIP_SIZE,dx*c+dy*s,-dx*s+dy*c,clear+half_route+FLEET_SHIP_EDGE*.5);
	span->last=length-border;
	return span->last>span->first;
}

enum { PIN_MAP_PER_SHIP=3, PIN_MAP_GAP=6, PIN_MAP_COUNT_HEIGHT=21 };

struct map_pin_group {
	uint64_t ids[PIN_MAP_PER_SHIP];
	unsigned count;
};

struct map_pin_count {
	int x,y,w;
	unsigned count;
};

struct map_pin_route { double x0,y0,x1,y1; };

static gboolean map_pin_route_overlap(const struct map_pin_route *route,int x,int y,int w,int h) {
	if(!route) return FALSE;
	double l=x-3,r=x+w+3,t=y-3,b=y+h+3;
	double dx=route->x1-route->x0, dy=route->y1-route->y0;
	if(fabs(dx)<.01)
		return route->x0>=l && route->x0<=r &&
			MAX(route->y0,route->y1)>=t && MIN(route->y0,route->y1)<=b;
	double enter=(l-route->x0)/dx, exit=(r-route->x0)/dx;
	double start=MAX(0,MIN(enter,exit)), end=MIN(1,MAX(enter,exit));
	if(start>end) return FALSE;
	double y0=route->y0+start*dy,y1=route->y0+end*dy;
	return MAX(y0,y1)>=t && MIN(y0,y1)<=b;
}

static gboolean map_pin_overlap(const struct profile_rect *box,double pad,int x,int y,int w,int h) {
	return box && x<box->x+box->w+pad && x+w>box->x-pad &&
		y<box->y+box->h+pad && y+h>box->y-pad;
}

// On compact outputs, a row can use the gap between ship slots. Reserve
// the next ship's paint and room for its own side-mounted row.
static gboolean map_pin_place(struct plane cell,const struct profile_rect *detail,
		const struct map_pin_route *route,struct profile_rect marker,
		const struct profile_rect *next,double below,double y,gboolean compact,
		int w,int h,int *row_x,int *row_y) {
	int min_x=(int)ceil(cell.x+3),max_x=(int)floor(cell.x+cell.width-3)-w;
	int min_y=(int)ceil(cell.y+3),max_y=(int)floor(cell.y+cell.height-3)-h;
	if(max_x<min_x) return FALSE;
	const int left=(int)round(marker.x),beside=(int)ceil(marker.x+marker.w+7);
	int ys[]={(int)ceil(marker.y+marker.h+(compact?4:7)),(int)floor(marker.y-7)-h,(int)round(y-h*.5)};
	for(unsigned i=0;i<G_N_ELEMENTS(ys);i++) {
		if(compact && i==1) continue;
		int py=ys[i],first=i<2?min_x:MAX(min_x,beside);
		int last_y=i==0 && compact?(int)floor(below)-h:max_y;
		if(py<min_y || py>last_y || first>max_x) continue;
		int preferred=CLAMP(i<2?left:beside,first,max_x);
		for(int step=0;step<=max_x-first;step++) {
			int candidates[]={preferred-step,preferred+step};
			for(unsigned j=0;j<(step?2u:1u);j++) {
				int px=candidates[j];
				if(px<first || px>max_x || map_pin_overlap(detail,PROFILE_RIM_GAP+8,px,py,w,h) ||
						map_pin_overlap(next,3,px,py,w,h) ||
						map_pin_route_overlap(route,px,py,w,h)) continue;
				*row_x=px; *row_y=py;
				return TRUE;
			}
		}
	}
	return FALSE;
}

static struct profile_rect map_pin_marker(const char *name,double x,double y) {
	gboolean is_default=!*name;
	double radius=is_default?FLEET_MOTHERSHIP_REACH*fleet.hull_scale:painted_marker_radius(name)+1;
	double upper=radius,lower=radius;
	if(!is_default && comms_nodes && g_hash_table_contains(comms_nodes,name))
		upper=MAX(upper,comms_reach(name));
	if(!is_default && music_nodes && g_hash_table_contains(music_nodes,name))
		upper=lower=MAX(upper,music_reach(name));
	const struct map_label *label=is_default?mothership_tag():map_label_for(name);
	double reach=is_default?radius:annotation_reach(name);
	graphene_rect_t label_bounds=label_box(label,x,y,reach,0);
	double top=MIN(y-upper,label_bounds.origin.y);
	double bottom=MAX(y+lower,label_bounds.origin.y+label_bounds.size.height);
	double right=MAX(x+radius,label_bounds.origin.x+label_bounds.size.width);
	return (struct profile_rect){x-radius,top,right-(x-radius),bottom-top};
}

static void map_pin_ship(const char *name,unsigned slot,const struct map_pin_group *group,
		struct plane plane,double safe_bottom,const struct profile_rect *detail,const struct map_pin_route *route,
		struct map_pin_tile *tiles,size_t *used,GArray *counts) {
	double x,y;
	if(*name) marker(plane,name,&x,&y);
	else map_origin_point(&x,&y);
	// A slot-sized cell around the live ship; with Motion Off it is the slot.
	struct plane cell={CLAMP(x-fleet.offset,plane.x,plane.x+plane.width-fleet.cell_w),
		CLAMP(y-fleet.cell_h*.5,plane.y,plane.y+plane.height-fleet.cell_h),fleet.cell_w,fleet.cell_h};
	struct profile_rect marker=map_pin_marker(name,x,y),next_rect,*next=NULL;
	gboolean compact=fleet.cell_w<264 || fleet.cell_h<136;
	int tile_w=compact?42:74, tile_h=compact?23:44;
	double below=safe_bottom;
	if(compact && !drift_live() && cell.y+cell.height<plane.y+plane.height-.5) {
		below=MIN(below,y+fleet.cell_h-tile_h*.5-3);
		unsigned next_slot=((slot/fleet.columns+1)%fleet.rows)*fleet.columns+slot%fleet.columns;
		if(next_slot==0 || (names && next_slot<=g_strv_length(names))) {
			next_rect=map_pin_marker(next_slot?names[next_slot-1]:"",x,y+fleet.cell_h);
			next=&next_rect;
		}
	}
	unsigned available=MIN(group->count,(unsigned)(MAP_PIN_TILE_LIMIT-*used));
	unsigned limit=MIN(available,compact?1u:PIN_MAP_PER_SHIP);
	for(int visible=(int)limit;visible>=0;visible--) {
		unsigned remaining=group->count-visible;
		// The chip reserves space for all the digits at the shell text size.
		int chip_w=remaining<10?27:remaining<100?32:42;
		int run_w=visible?visible*(tile_w+PIN_MAP_GAP)-PIN_MAP_GAP:0;
		int w=run_w+(remaining?chip_w+(visible?PIN_MAP_GAP:0):0);
		int h=visible?tile_h:PIN_MAP_COUNT_HEIGHT;
		int px,py;
		if(!map_pin_place(cell,detail,route,marker,next,below,y,compact,w,h,&px,&py)) continue;
		for(int i=0;i<visible;i++) {
			tiles[*used]=(struct map_pin_tile){group->ids[i],px+i*(tile_w+PIN_MAP_GAP),py,tile_w,tile_h};
			(*used)++;
		}
		if(remaining) {
			struct map_pin_count count={px+run_w+(visible?PIN_MAP_GAP:0),
				py+(h-PIN_MAP_COUNT_HEIGHT)/2,chip_w,remaining};
			g_array_append_val(counts,count);
		}
		break;
	}
}

static void draw_pin_counts(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)w;(void)h;(void)data;
	if(!pin_counts || !pin_counts->len) return;
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(shell_font_family(),12,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);
	pango_font_description_free(font);
	for(guint i=0;i<pin_counts->len;i++) {
		struct map_pin_count c=g_array_index(pin_counts,struct map_pin_count,i);
		const int cut=3,r=c.x+c.w,b=c.y+PIN_MAP_COUNT_HEIGHT;
		cairo_move_to(cr,c.x+cut,c.y);
		cairo_line_to(cr,r,c.y);
		cairo_line_to(cr,r,b-cut);
		cairo_line_to(cr,r-cut,b);
		cairo_line_to(cr,c.x,b);
		cairo_line_to(cr,c.x,c.y+cut);
		cairo_close_path(cr);
		shell_ink(cr,shell.header,1);
		cairo_fill(cr);
		char label[16];
		g_snprintf(label,sizeof label,"+%u",c.count);
		pango_layout_set_text(layout,label,-1);
		int tw,th;
		pango_layout_get_pixel_size(layout,&tw,&th);
		shell_ink(cr,shell.text,1);
		cairo_move_to(cr,c.x+(c.w-tw)*.5,c.y+(PIN_MAP_COUNT_HEIGHT-th)*.5);
		pango_cairo_show_layout(cr,layout);
	}
	g_object_unref(layout);
}

static gboolean pins_visible(void) {
	return on_home && showing_map && !intro_tick && !intro_suppressed &&
		!arcade_playing && !relay_node && !retract_tick && !pins_covered && !planet_confirming && !wifi_confirming &&
		hud && gtk_widget_get_mapped(GTK_WIDGET(hud)) && map_frame_available(view_w,view_h,panel_home_gap());
}

struct home_marker {
	GtkIconPaintable *icon;
	double red,green,blue;
};

struct home_window {
	uint64_t id;
	unsigned place;
	char *app;
	struct home_marker marker;
};
static GPtrArray *home_windows;
static GtkWidget *home_aim_layer;
static char *home_window_session;
static uint64_t home_selected, home_hovered, home_pressed, home_docking;
static double home_press_x,home_press_y,home_fly_x,home_fly_y;
static double home_drag_x,home_drag_y;
static struct home_drag_geometry {
	double source_x,source_y,end_x,end_y;
	double ship_x,ship_y,ring;
	graphene_rect_t label;
} home_drag_geometry;
static char *home_drop_node;
static struct home_marker home_fly_marker;
static gint64 home_fly_last;
static double home_fly_progress;
static guint home_fly_tick;
static gint64 home_trace_start;
static double home_trace_progress;
static guint home_trace_tick;
enum { HOME_TRACE_US=480000, HOME_MARKER_SIZE=36, HOME_MARKER_CUT=7 };
static struct profile_rect home_preview;
static uint64_t home_preview_id;
extern void panelDockHomeWindow(const char *,uint64_t);
extern int panelHomeNodeAcceptsWindow(const char *);

enum home_void_phase { VOID_HIDDEN, VOID_AIM, VOID_WAIT, VOID_SWALLOW, VOID_COLLAPSE };
static const double home_void_pull_seconds=.760;
static const double home_void_capture_collapse_seconds=.260;
static const double home_void_cancel_collapse_seconds=.200;
static struct {
	enum home_void_phase phase;
	double x,y,scale,age,orbit,shudder;
	gint64 last;
	guint tick;
	gboolean armed;
	uint64_t window;
	struct home_marker marker;
	double source_x,source_y,source_size;
} home_void;

static gboolean home_void_captured(uint64_t id) {
	return id && id==home_void.window &&
		(home_void.phase==VOID_SWALLOW || home_void.phase==VOID_COLLAPSE);
}

static double home_void_collapse_seconds(void) {
	return home_void.window?home_void_capture_collapse_seconds:home_void_cancel_collapse_seconds;
}

static gboolean home_void_motion(void) {
	return route_allowed && transit_motion();
}

static void stop_home_void(void) {
	if(home_void.phase==VOID_HIDDEN) return;
	if(home_void.tick) gtk_widget_remove_tick_callback(home_aim_layer,home_void.tick);
	g_clear_object(&home_void.marker.icon);
	home_void.phase=VOID_HIDDEN;
	home_void.tick=0;
	home_void.window=0;
	gtk_widget_queue_draw(home_aim_layer);
}

static void free_home_window(gpointer p) {
	struct home_window *w=p;
	g_clear_object(&w->marker.icon);
	g_free(w->app);
	g_free(w);
}

static GDesktopAppInfo *app_info(const char *app) {
	g_autofree char *entry=g_str_has_suffix(app,".desktop")?g_strdup(app):g_strconcat(app,".desktop",NULL);
	GDesktopAppInfo *info=g_desktop_app_info_new(entry);
	if(info) return info;
	g_autofree char *matched=app_catalog_desktop_id_for(app);
	return matched?g_desktop_app_info_new(matched):NULL;
}

char *map_hud_app_name(const char *app) {
	if(!*app) return NULL;
	g_autoptr(GDesktopAppInfo) info=app_info(app);
	return info?g_strdup(g_app_info_get_name(G_APP_INFO(info))):NULL;
}

GtkIconPaintable *map_hud_app_icon(GtkWidget *widget,const char *app,int size,int scale) {
	if(!*app || !widget) return NULL;
	GtkIconTheme *theme=gtk_icon_theme_get_for_display(gtk_widget_get_display(widget));
	g_autoptr(GDesktopAppInfo) info=app_info(app);
	GIcon *icon=info?g_app_info_get_icon(G_APP_INFO(info)):NULL;
	if(icon && gtk_icon_theme_has_gicon(theme,icon))
		return gtk_icon_theme_lookup_by_gicon(theme,icon,size,scale,GTK_TEXT_DIR_NONE,0);
	g_autofree char *name=g_str_has_suffix(app,".desktop")?g_strndup(app,strlen(app)-strlen(".desktop")):g_strdup(app);
	if(gtk_icon_theme_has_icon(theme,name))
		return gtk_icon_theme_lookup_icon(theme,name,NULL,size,scale,GTK_TEXT_DIR_NONE,0);
	return NULL;
}

static GtkIconPaintable *home_app_icon(GtkWidget *widget,const char *app) {
	return widget?map_hud_app_icon(widget,app,24,gtk_widget_get_scale_factor(widget)):NULL;
}

static struct home_marker home_marker_for(const char *app) {
	g_autofree char *lower=g_ascii_strdown(app,-1);
	gboolean files=strstr(lower,"files") || strstr(lower,"nautilus") || strstr(lower,"thunar") || strstr(lower,"dolphin");
	gboolean notes=strstr(lower,"note") || strstr(lower,"edit") || strstr(lower,"gedit") || strstr(lower,"mousepad");
	return (struct home_marker){home_app_icon(home_window_layer,app),
		files?.57:notes?.80:.55,files?.95:notes?.75:.91,files?.83:1};
}

static void home_marker_scale_changed(GtkWidget *widget,GParamSpec *spec,gpointer data) {
	(void)spec;(void)data;
	for(guint i=0;home_windows && i<home_windows->len;i++) {
		struct home_window *w=g_ptr_array_index(home_windows,i);
		g_clear_object(&w->marker.icon);
		w->marker.icon=home_app_icon(widget,w->app);
	}
	gtk_widget_queue_draw(widget);
}

static struct home_window *home_window_find(uint64_t id) {
	for(guint i=0;id && home_windows && i<home_windows->len;i++) {
		struct home_window *w=g_ptr_array_index(home_windows,i);
		if(w->id==id) return w;
	}
	return NULL;
}

static double home_window_size(void) {
	return CLAMP(view_w*.037,24,36);
}

static struct profile_rect home_space(void) {
	double inset;
	struct plane frame=border_plane(view_w,view_h,&inset);
	const double pad=inset+18;
	double top=frame.y+pad+tray_top_space();
	return (struct profile_rect){frame.x+pad,top,frame.width-2*pad,
		pip_safe_height(top,frame.height-2*pad-MIN(guide_height,frame.height*.33)-tray_top_space()-tray_bottom_space())};
}

static gboolean home_window_box(const struct home_window *w,struct profile_rect *box) {
	const struct profile_rect space=home_space();
	double size=home_window_size(),x,y;
	if(space.w<size || space.h<size) return FALSE;
	// Stable cells in frame coordinates, independent of roaming ship poses.
	unsigned cols=MAX(1,(int)(space.w/(size+12)));
	unsigned rows=MAX(1,(int)(space.h/(size+12)));
	if(w->place>=cols*rows) return FALSE;
	// Spread the first few windows across separate parts of the map.
	// A frame-derived stride coprime to capacity visits each cell once.
	unsigned capacity=cols*rows,stride=MAX(1,capacity/3+cols/2);
	for(unsigned a=stride,b=capacity;;) {
		if(b==0) {
			if(a==1) break;
			a=++stride;
			b=capacity;
		} else {
			unsigned remainder=a%b;
			a=b;b=remainder;
		}
	}
	unsigned cell=(uint64_t)w->place*stride%capacity;
	unsigned column=(cell%cols+cols/3)%cols,row=(cell/cols+rows/3)%rows;
	x=space.x+(column+.5)*space.w/cols-size*.5;
	y=space.y+(row+.5)*space.h/rows-size*.5;
	x=CLAMP(x,space.x,space.x+space.w-size);
	y=CLAMP(y,space.y,space.y+space.h-size);
	*box=(struct profile_rect){x,y,size,size};
	return TRUE;
}

static gboolean home_window_covered(double x,double y) {
	struct profile_layout detail;
	return detail_at(view_w,view_h,x,y,&detail) ||
		profile_contains(planet_layout.card,PROFILE_CORNER,x,y) ||
		profile_contains(wifi_layout.card,PROFILE_CORNER,x,y);
}

static uint64_t home_window_at(double x,double y) {
	if(!pins_visible() || home_window_covered(x,y)) return 0;
	for(guint i=0;home_windows && i<home_windows->len;i++) {
		struct home_window *w=g_ptr_array_index(home_windows,i);
		struct profile_rect box;
		if(w->id!=home_docking && !home_void_captured(w->id) &&
				home_window_box(w,&box) && profile_contains(box,box.w*.23,x,y))
			return w->id;
	}
	return 0;
}

static void sync_home_aim(void);
static GArray *map_avoid(gboolean include_cards);

static struct profile_rect home_void_box(void) {
	double half_w=MAP_VOID_HALF_WIDTH*home_void.scale;
	double half_h=MAP_VOID_HALF_HEIGHT*home_void.scale;
	return (struct profile_rect){home_void.x-half_w,home_void.y-half_h,2*half_w,2*half_h};
}

static gboolean home_void_place(double x,double y,const GArray *obstacles) {
	home_void.x=x;
	home_void.y=y;
	struct profile_rect box=home_void_box();
	for(guint i=0;i<obstacles->len;i++) {
		struct map_devices_rect r=g_array_index(obstacles,struct map_devices_rect,i);
		struct profile_rect area={r.x,r.y,r.width,r.height};
		if(map_pin_overlap(&area,5,floor(box.x),floor(box.y),ceil(box.w),ceil(box.h)))
			return FALSE;
	}
	return TRUE;
}

static void home_void_begin(void) {
	stop_home_void();
	if(!map_pointer_home_close_available()) return;
	struct profile_rect space=home_space();
	home_void.scale=CLAMP(view_w/950.,.66,1);
	double hw=MAP_VOID_HALF_WIDTH*home_void.scale,hh=MAP_VOID_HALF_HEIGHT*home_void.scale;
	if(space.w<2*hw || space.h<2*hh) return;
	g_autoptr(GArray) avoid=map_avoid(TRUE);
	for(guint i=0;home_windows && i<home_windows->len;i++) {
		struct profile_rect box;
		if(home_window_box(g_ptr_array_index(home_windows,i),&box))
			g_array_append_val(avoid,((struct map_devices_rect){box.x,box.y,box.w,box.h}));
	}
	for(size_t i=0;i<pin_tile_count;i++) {
		const struct map_pin_tile *tile=&pin_tiles[i];
		g_array_append_val(avoid,((struct map_devices_rect){tile->x,tile->y,tile->w,tile->h}));
	}
	const double cols[]={.90,.74,.58,.42,.26,.10},rows[]={.82,.64,.46,.28,.10};
	for(guint row=0;row<G_N_ELEMENTS(rows);row++) {
		double y=space.y+CLAMP(rows[row]*space.h,hh,space.h-hh);
		for(guint col=0;col<G_N_ELEMENTS(cols);col++) {
			double x=space.x+CLAMP(cols[col]*space.w,hw,space.w-hw);
			if(!home_void_place(x,y,avoid)) continue;
			home_void.phase=VOID_AIM;
			home_void.age=home_void.orbit=0;
			home_void.armed=FALSE;
			return;
		}
	}
}

static gboolean home_void_hit(double x,double y) {
	if(home_void.phase!=VOID_AIM || home_window_covered(x,y)) return FALSE;
	double dx=(x-home_void.x)/(MAP_VOID_RADIUS_X*home_void.scale);
	double dy=(y-home_void.y)/(MAP_VOID_RADIUS_Y*home_void.scale);
	return dx*dx+dy*dy<=1 && !node_at(view_w,view_h,x,y) && !home_window_at(x,y);
}

static void collapse_home_void(void) {
	if(home_void.phase==VOID_HIDDEN) return;
	if(!home_void_motion()) {
		stop_home_void();
		return;
	}
	g_clear_object(&home_void.marker.icon);
	home_void.window=0;
	home_void.phase=VOID_COLLAPSE;
	home_void.age=0;
	home_void.armed=FALSE;
}

static gboolean home_void_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer unused) {
	(void)unused;
	if(!map_hud_animation_frame(clock)) return G_SOURCE_CONTINUE;
	gint64 now=gdk_frame_clock_get_frame_time(clock),elapsed=home_void.last?now-home_void.last:0;
	home_void.last=now;
	double dt=elapsed>0 && elapsed<=250000?elapsed/1e6:0;
	home_void.age+=dt;
	home_void.shudder+=dt;
	double orbit_speed=home_void.armed?4.27:1.75;
	if(home_void_captured(home_void.window)) orbit_speed=9;
	home_void.orbit=fmod(home_void.orbit+dt*orbit_speed,2*M_PI);
	gboolean motion=pins_visible() && home_void_motion();
	if(motion && home_void.phase==VOID_WAIT && home_void.age>=.42) collapse_home_void();
	if(motion && home_void.phase==VOID_SWALLOW && home_void.age>=home_void_pull_seconds) {
		home_void.phase=VOID_COLLAPSE;
		home_void.age=0;
	}
	if(!motion || (home_void.phase==VOID_COLLAPSE && home_void.age>=home_void_collapse_seconds())) {
		home_void.tick=0;
		if(home_void.phase!=VOID_AIM || !pins_visible()) stop_home_void();
		sync_home_windows(TRUE);
		return G_SOURCE_REMOVE;
	}
	gtk_widget_queue_draw(widget);
	return G_SOURCE_CONTINUE;
}

static void close_home_window(uint64_t id) {
	struct home_window *w=home_window_find(id);
	struct profile_rect box;
	if(!w || !home_window_box(w,&box) || !map_pointer_close_home_window(id)) {
		collapse_home_void();
		return;
	}
	if(!home_void_motion()) {
		stop_home_void();
		return;
	}
	home_void.phase=VOID_WAIT;
	home_void.age=0;
	home_void.armed=TRUE;
	home_void.window=id;
	home_void.marker=w->marker;
	if(home_void.marker.icon) g_object_ref(home_void.marker.icon);
	home_void.source_x=box.x+box.w*.5;
	home_void.source_y=box.y+box.h*.5;
	home_void.source_size=box.w;
}

void map_hud_home_window_closed(uint64_t id) {
	if(home_void.phase!=VOID_WAIT || id!=home_void.window) return;
	if(pins_visible() && home_void_motion()) {
		home_void.phase=VOID_SWALLOW;
		home_void.age=0;
	} else stop_home_void();
	sync_home_windows(TRUE);
}

static void stop_home_trace(void) {
	if(!home_trace_tick) return;
	gtk_widget_remove_tick_callback(home_window_layer,home_trace_tick);
	home_trace_tick=0;
	gtk_widget_queue_draw(home_window_layer);
}

static gboolean home_trace_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer unused) {
	(void)unused;
	if(!map_hud_animation_frame(clock)) return G_SOURCE_CONTINUE;
	gint64 now=gdk_frame_clock_get_frame_time(clock);
	if(!home_trace_start) home_trace_start=now;
	home_trace_progress=(now-home_trace_start)/(double)HOME_TRACE_US;
	gtk_widget_queue_draw(widget);
	if(home_trace_progress<1 && home_hovered && route_allowed && transit_motion() && pins_visible())
		return G_SOURCE_CONTINUE;
	home_trace_tick=0;
	return G_SOURCE_REMOVE;
}

static void sync_home_windows(gboolean changed) {
	if(!home_window_layer) return;
	gboolean visible=home_windows && home_windows->len && pins_visible();
	if(!visible || !home_hovered || home_pressed) stop_home_trace();
	gtk_widget_set_visible(home_window_layer,visible);
	uint64_t id=visible && !home_dragging?(home_selected?home_selected:home_hovered):0;
	struct home_window *w=home_window_find(id);
	struct profile_rect next={0},anchor;
	if(w && id!=home_docking && home_window_box(w,&anchor)) {
		struct profile_rect space=home_space();
		double width=MIN(128,space.w),height=MIN(76,space.h*.32);
		double y=anchor.y+anchor.h+5;
		if(y+height+18>space.y+space.h) y=anchor.y-height-20;
		double x=CLAMP(anchor.x+(anchor.w-width)*.5,space.x,space.x+space.w-width);
		if(width>=32 && height>=24 && y>=space.y && !home_window_covered(x+width*.5,y+height*.5))
			next=(struct profile_rect){round(x),round(y),round(width),round(height)};
	}
	if(!next.w) id=0;
	if(home_preview_id!=id || memcmp(&home_preview,&next,sizeof next)) {
		home_preview_id=id;
		home_preview=next;
		map_pointer_set_home_preview(id,next.x,next.y,next.w,next.h);
		changed=TRUE;
	}
	if(changed && visible) gtk_widget_queue_draw(home_window_layer);
	sync_home_aim();
}

static void clear_home_drop(void) {
	g_clear_pointer(&home_drop_node,g_free);
}

static void set_home_dragging(gboolean dragging) {
	if(home_dragging==dragging) return;
	home_dragging=dragging;
	GtkWidget *context[]={origin_layer,zone_layer,device_layer,wifi_layer,route_layer,notice_layer,pin_count_layer};
	for(guint i=0;i<G_N_ELEMENTS(context);i++)
		gtk_widget_set_opacity(context[i],dragging?HOME_DRAG_CONTEXT_OPACITY:1);
	gtk_widget_queue_draw(canvas);
	gtk_widget_queue_draw(annotations);
}

gboolean map_hud_window_cancel(void) {
	gboolean had=home_pressed || home_selected || home_hovered;
	if(home_dragging) collapse_home_void();
	home_pressed=home_selected=home_hovered=0;
	set_home_dragging(FALSE);
	if(had) sync_home_windows(TRUE);
	return had;
}

// Ship hover: a hull or its tag on the visible Home, under no card or marker.
static void set_hover_ship(const char *name) {
	if(g_strcmp0(hover_ship,name)==0) return;
	g_free(hover_ship);
	hover_ship=g_strdup(name);
	hover_start=name?fx_start():0;
	fx_kick();
}

static const char *ship_hover_target(double x,double y) {
	if(!fx_visible() || relay_node || retract_tick || home_dragging || home_window_covered(x,y)) return NULL;
	return node_at(view_w,view_h,x,y);
}

void map_hud_window_hover(gboolean valid,double x,double y) {
	uint64_t id=valid && !home_pressed?home_window_at(x,y):0;
	set_hover_ship(valid && !id && !home_pressed?ship_hover_target(x,y):NULL);
	if(id==home_hovered) return;
	stop_home_trace();
	home_hovered=id;
	sync_home_windows(TRUE);
	if(id && route_allowed && transit_motion()) {
		home_trace_start=0;
		home_trace_progress=0;
		home_trace_tick=gtk_widget_add_tick_callback(home_window_layer,home_trace_frame,NULL,NULL);
	}
}

static const char *home_node_target(double x,double y) {
	if(home_window_covered(x,y)) return NULL;
	const char *node=node_at(view_w,view_h,x,y);
	return node && panelHomeNodeAcceptsWindow(node)?node:NULL;
}

static double home_target_radius(const char *node) {
	return MAX(17*fleet.hull_scale,painted_marker_radius(node)+5*fleet.hull_scale);
}

static void sync_home_aim(void) {
	if(!home_aim_layer) return;
	gboolean available=pins_visible();
	if(!available && home_dragging) {
		map_hud_window_cancel();
		return;
	}
	if(!available) stop_home_void();
	gboolean visible=available && (home_dragging || home_selected || home_docking ||
		home_void.phase!=VOID_HIDDEN);
	gtk_widget_set_visible(home_aim_layer,visible);
	if(visible && home_void.phase!=VOID_HIDDEN && home_void_motion() && !home_void.tick) {
		home_void.last=0;
		home_void.tick=gtk_widget_add_tick_callback(home_aim_layer,home_void_frame,NULL,NULL);
	}
	if(!home_dragging || !visible) {
		home_drag_geometry=(struct home_drag_geometry){0};
		if(visible && !home_fly_tick) gtk_widget_queue_draw(home_aim_layer);
		return;
	}
	struct home_drag_geometry next={0};
	gboolean armed=FALSE;
	struct home_window *w=home_window_find(home_pressed);
	struct profile_rect box;
	if(w && home_window_box(w,&box)) {
		next.source_x=box.x+box.w*.5;
		next.source_y=box.y+box.h*.5;
		next.end_x=home_drag_x;
		next.end_y=home_drag_y;
		const char *node=home_node_target(home_drag_x,home_drag_y);
		armed=home_void_hit(home_drag_x,home_drag_y);
		if(armed) {
			double dx=next.source_x-home_void.x,dy=next.source_y-home_void.y;
			double length=hypot(dx/MAP_VOID_RADIUS_X,dy/MAP_VOID_RADIUS_Y);
			double edge=(home_void.scale+.03)/MAX(length,home_void.scale);
			next.end_x=home_void.x+dx*edge;
			next.end_y=home_void.y+dy*edge;
		} else if(node && marker(node_plane(view_w,view_h),node,&next.ship_x,&next.ship_y)) {
			next.ring=home_target_radius(node);
			next.label=label_box(map_label_for(node),next.ship_x,next.ship_y,annotation_reach(node),2);
			double dx=next.ship_x-next.source_x,dy=next.ship_y-next.source_y;
			double length=hypot(dx,dy);
			double travel=length>next.ring+1?1-(next.ring+1)/length:0;
			next.end_x=next.source_x+dx*travel;
			next.end_y=next.source_y+dy*travel;
		} else {
			double inset;
			struct plane frame=border_plane(view_w,view_h,&inset);
			if(!content_contains(frame,inset,next.end_x,next.end_y)) {
				double pad=inset+map_frame_cut_at(inset);
				next.end_x=CLAMP(next.end_x,frame.x+pad,frame.x+frame.width-pad);
				next.end_y=CLAMP(next.end_y,frame.y+pad,frame.y+frame.height-pad);
			}
		}
	}
	// GTK coalesces pointer updates into one snapshot per frame. Keep the
	// existing render node when the line endpoints and target ring are unchanged.
	if(armed!=home_void.armed || memcmp(&home_drag_geometry,&next,sizeof next)!=0) {
		if(next.ring!=home_drag_geometry.ring || next.ship_x!=home_drag_geometry.ship_x ||
				next.ship_y!=home_drag_geometry.ship_y) gtk_widget_queue_draw(annotations);
		if(armed && !home_void.armed) home_void.shudder=0;
		home_void.armed=armed;
		home_drag_geometry=next;
		gtk_widget_queue_draw(home_aim_layer);
	}
}

static void stop_home_flight(void) {
	if(home_fly_tick) gtk_widget_remove_tick_callback(home_aim_layer,home_fly_tick);
	home_fly_tick=0;
	home_fly_last=0;
	home_fly_progress=0;
	home_docking=0;
	g_clear_object(&home_fly_marker.icon);
	clear_home_drop();
}

static void dock_home_window(uint64_t id,const char *node) {
	struct home_window *w=home_window_find(id);
	struct profile_rect box;
	if(home_docking || !node || !w || !home_window_box(w,&box)) return;
	clear_home_drop();
	home_drop_node=g_strdup(node);
	home_fly_marker=w->marker;
	if(home_fly_marker.icon) g_object_ref(home_fly_marker.icon);
	home_fly_x=box.x+box.w*.5;
	home_fly_y=box.y+box.h*.5;
	home_docking=id;
	home_selected=home_hovered=0;
	sync_home_windows(TRUE);
	panelDockHomeWindow(node,id);
}

static gboolean home_dock_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer unused) {
	(void)unused;
	if(!map_hud_animation_frame(clock)) return G_SOURCE_CONTINUE;
	gint64 now=gdk_frame_clock_get_frame_time(clock),elapsed=now-home_fly_last;
	// Like the fleet, ignore the time spent with no frames.
	if(home_fly_last && elapsed>0 && elapsed<=250000 && route_allowed)
		home_fly_progress+=elapsed/(G_USEC_PER_SEC*MAP_DRIFT_RETURN_SECONDS);
	home_fly_last=now;
	double x,y;
	gboolean target=marker(node_plane(view_w,view_h),home_drop_node,&x,&y);
	if(!pins_visible() || !transit_motion() || home_fly_progress>=1 || !target) {
		// After the fly-in, the closing ring lands on the ship and its edge flashes.
		if(home_fly_progress>=1 && target && pins_visible()) {
			struct ship_fx *fx=ship_fx_for(home_drop_node);
			fx->dock=fx_start();
			if(fx->dock) fx_kick();
		}
		home_fly_tick=0;
		stop_home_flight();
		sync_home_windows(FALSE);
		return G_SOURCE_REMOVE;
	}
	gtk_widget_queue_draw(widget);
	return G_SOURCE_CONTINUE;
}

void map_hud_window_docked(uint64_t id,int ok) {
	if(id!=home_docking) return;
	if(ok) {
		// The reply and the membership stream can arrive in either order.
		// The transit owns its icon, independently of the unassigned list.
		struct home_window *w=home_window_find(id);
		if(w) g_ptr_array_remove(home_windows,w);
	}
	if(ok && pins_visible() && transit_motion()) {
		home_fly_tick=gtk_widget_add_tick_callback(home_aim_layer,home_dock_frame,NULL,NULL);
	} else stop_home_flight();
	sync_home_windows(TRUE);
	if(home_fly_tick) gtk_widget_queue_draw(home_aim_layer);
}

gboolean map_hud_window_contact(uint32_t phase,double x,double y) {
	if(!pins_visible()) return map_hud_window_cancel();
	if(home_docking) return phase==0 && home_window_at(x,y)!=0;
	if(phase==0) {
		if(home_void.phase!=VOID_HIDDEN) {
			stop_home_void();
			sync_home_windows(TRUE);
		}
		home_pressed=home_window_at(x,y);
		if(!home_pressed && home_selected) {
			if(home_node_target(x,y)) return TRUE;
			map_hud_window_cancel();
			return FALSE;
		}
		if(!home_pressed) return FALSE;
		home_press_x=x;home_press_y=y;
		stop_home_trace();
		gtk_widget_queue_draw(home_window_layer);
		return TRUE;
	}
	if(!home_pressed && !home_selected) return FALSE;
	if(phase==1 && home_pressed) {
		if(home_dragging || hypot(x-home_press_x,y-home_press_y)>=6) {
			home_drag_x=x;
			home_drag_y=y;
			if(home_dragging) sync_home_aim();
			else {
				set_home_dragging(TRUE);
				home_void_begin();
				sync_home_windows(TRUE);
			}
		}
	} else if(phase==2) {
		uint64_t id=home_pressed;
		gboolean was_dragging=home_dragging;
		home_pressed=0;
		set_home_dragging(FALSE);
		if(was_dragging && home_void_hit(x,y)) {
			home_selected=home_hovered=0;
			close_home_window(id);
		} else if(was_dragging || !id) {
			if(was_dragging) collapse_home_void();
			const char *node=home_node_target(x,y);
			if(node) dock_home_window(id?id:home_selected,node);
			if(!home_docking) home_selected=0;
		} else if(home_window_at(x,y)==id && hypot(x-home_press_x,y-home_press_y)<6) {
			home_selected=home_selected==id?0:id;
		}
		sync_home_windows(TRUE);
	}
	return TRUE;
}

static double home_marker_cut(double inset) {
	return HOME_MARKER_CUT+inset*(M_SQRT2-1);
}

static void home_marker_path(cairo_t *cr,double inset) {
	double cut=home_marker_cut(inset),far=HOME_MARKER_SIZE-inset;
	cairo_move_to(cr,cut,inset);
	cairo_line_to(cr,far,inset);
	cairo_line_to(cr,far,HOME_MARKER_SIZE-cut);
	cairo_line_to(cr,HOME_MARKER_SIZE-cut,far);
	cairo_line_to(cr,inset,far);
	cairo_line_to(cr,inset,cut);
	cairo_close_path(cr);
}

enum home_marker_feedback {
	HOME_MARKER_IDLE=0,
	HOME_MARKER_HOVER=1<<0,
	HOME_MARKER_SELECTED=1<<1,
	HOME_MARKER_PRESSED=1<<2,
};

static void paint_home_marker(cairo_t *cr,const struct home_marker *marker,double x,double y,
		double size,unsigned feedback,double trace) {
	cairo_save(cr);
	cairo_translate(cr,x,y);
	cairo_scale(cr,size/HOME_MARKER_SIZE,size/HOME_MARKER_SIZE);
	home_marker_path(cr,.5);
	cairo_pattern_t *face=cairo_pattern_create_linear(0,0,27,36);
	if(feedback&HOME_MARKER_PRESSED)
		shell_stop(face,0,shell_mix(shell.active_header,shell.edge,.1),1);
	else shell_stop(face,0,shell.active_header,1);
	shell_stop(face,1,shell_mix(shell.well,shell.glass,.5),1);
	cairo_set_source(cr,face);
	cairo_fill_preserve(cr);
	cairo_pattern_destroy(face);
	if(feedback) shell_ink(cr,shell_mix(shell.focus,shell.text,.3),1);
	else shell_ink(cr,shell_mix(shell.edge,shell.glass,.25),1);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
	if(feedback&HOME_MARKER_SELECTED) {
		const double inset=2.5,far=HOME_MARKER_SIZE-inset,cut=home_marker_cut(inset);
		cairo_move_to(cr,inset,13);
		cairo_line_to(cr,inset,cut);
		cairo_line_to(cr,cut,inset);
		cairo_line_to(cr,15,inset);
		cairo_move_to(cr,far,HOME_MARKER_SIZE-13);
		cairo_line_to(cr,far,HOME_MARKER_SIZE-cut);
		cairo_line_to(cr,HOME_MARKER_SIZE-cut,far);
		cairo_line_to(cr,HOME_MARKER_SIZE-15,far);
		cairo_set_line_width(cr,1.1);
		cairo_stroke(cr);
	}
	if(trace>0 && trace<1) {
		const double perimeter=4*(HOME_MARKER_SIZE-1)-2*(home_marker_cut(.5)-.5)*(2-M_SQRT2);
		const double dash[]={.18*perimeter,.82*perimeter};
		double eased=1-(1-trace)*(1-trace);
		double alpha=MIN(1,MIN(trace/.16,(1-trace)/.28));
		home_marker_path(cr,.5);
		cairo_save(cr);
		cairo_set_dash(cr,dash,G_N_ELEMENTS(dash),perimeter*(.18-.82*eased));
		signal_ink(cr,.6,alpha);
		cairo_set_line_width(cr,1.55);
		cairo_stroke(cr);
		cairo_restore(cr);
	}
	if(!marker->icon) {
		cairo_set_source_rgb(cr,marker->red,marker->green,marker->blue);
		cairo_set_line_width(cr,1.7);
		cairo_set_line_join(cr,CAIRO_LINE_JOIN_ROUND);
		cairo_rectangle(cr,9,10,18,16);
		cairo_move_to(cr,9,15);cairo_line_to(cr,27,15);
		cairo_stroke(cr);
	}
	cairo_restore(cr);
}

typedef GtkWidget MapHomeWindows;
typedef GtkWidgetClass MapHomeWindowsClass;
G_DEFINE_TYPE(MapHomeWindows,map_home_windows,GTK_TYPE_WIDGET)

static void snapshot_home_marker(GtkSnapshot *snap,const struct home_marker *marker,
		double x,double y,double size,unsigned feedback,double trace,double alpha) {
	if(alpha<=0) return;
	if(alpha<1) gtk_snapshot_push_opacity(snap,alpha);
	graphene_rect_t bounds=GRAPHENE_RECT_INIT(x-1,y-1,size+2,size+2);
	cairo_t *cr=gtk_snapshot_append_cairo(snap,&bounds);
	paint_home_marker(cr,marker,x,y,size,feedback,trace);
	cairo_destroy(cr);
	if(marker->icon) {
		float padding=size/6;
		double side=size-2*padding;
		gtk_snapshot_save(snap);
		gtk_snapshot_translate(snap,&GRAPHENE_POINT_INIT(x+padding,y+padding));
		gdk_paintable_snapshot(GDK_PAINTABLE(marker->icon),snap,side,side);
		gtk_snapshot_restore(snap);
	}
	if(alpha<1) gtk_snapshot_pop(snap);
}

static void snapshot_home_ring(GtkSnapshot *snap,double x,double y,double radius,double alpha) {
	const float dash[]={3*fleet.hull_scale,3*fleet.hull_scale};
	const GdkRGBA ink=signal_rgba(.3,alpha);
	GskPathBuilder *builder=gsk_path_builder_new();
	gsk_path_builder_add_circle(builder,&GRAPHENE_POINT_INIT(x,y),radius);
	g_autoptr(GskPath) path=gsk_path_builder_free_to_path(builder);
	g_autoptr(GskStroke) stroke=gsk_stroke_new(1.2*fleet.hull_scale);
	gsk_stroke_set_dash(stroke,dash,G_N_ELEMENTS(dash));
	gtk_snapshot_append_stroke(snap,path,stroke,&ink);
}

static void snapshot_home_dock_hint(GtkWidget *widget,GtkSnapshot *snap,const struct home_drag_geometry *aim) {
	g_autoptr(PangoLayout) label=gtk_widget_create_pango_layout(widget,"Release to dock");
	PangoFontDescription *font=shell_font_description(NULL, 10.67, PANGO_WEIGHT_NORMAL);
	pango_layout_set_font_description(label,font);
	pango_font_description_free(font);
	int width,height;
	pango_layout_get_pixel_size(label,&width,&height);
	double inset;
	struct plane frame=border_plane(view_w,view_h,&inset);
	double left=frame.x+inset+8,right=frame.x+frame.width-inset-8;
	double top=frame.y+inset+8,bottom=frame.y+frame.height-inset-8;
	double x=aim->ship_x+aim->ring+6;
	if(x+width>right) x=aim->ship_x-aim->ring-6-width;
	gboolean beam_below=aim->source_y>=aim->ship_y && (x-aim->ship_x)*(aim->source_x-aim->ship_x)>0;
	double y=beam_below || aim->ship_y+7+height>bottom?aim->ship_y-12-height:aim->ship_y+7;
	if(x<left || y<top) return;
	gtk_snapshot_save(snap);
	gtk_snapshot_translate(snap,&GRAPHENE_POINT_INIT(x,y));
	const GdkRGBA label_ink=selected_text;
	gtk_snapshot_append_layout(snap,label,&label_ink);
	gtk_snapshot_restore(snap);
}

static void snapshot_home_beam(GtkSnapshot *snap,const struct home_drag_geometry *aim) {
	if(aim->source_x==aim->end_x && aim->source_y==aim->end_y) return;
	const float dash[]={5,4};
	const GdkRGBA ink=home_void.armed?shell_rgba(shell.danger,.96):signal_rgba(0,.9);
	const GdkRGBA shadow=shell_rgba(shell.well,.95);
	GskPathBuilder *builder=gsk_path_builder_new();
	gsk_path_builder_move_to(builder,aim->source_x,aim->source_y);
	gsk_path_builder_line_to(builder,aim->end_x,aim->end_y);
	g_autoptr(GskPath) path=gsk_path_builder_free_to_path(builder);
	g_autoptr(GskStroke) stroke=gsk_stroke_new(3.5);
	gsk_stroke_set_dash(stroke,dash,G_N_ELEMENTS(dash));
	if(home_void.armed && home_void.tick)
		gsk_stroke_set_dash_offset(stroke,-fmod(home_void.age*27,9));
	if(aim->ring) {
		GskPathBuilder *clip=gsk_path_builder_new();
		gsk_path_builder_add_rect(clip,&GRAPHENE_RECT_INIT(0,0,view_w,view_h));
		gsk_path_builder_add_rect(clip,&aim->label);
		g_autoptr(GskPath) outside_label=gsk_path_builder_free_to_path(clip);
		gtk_snapshot_push_fill(snap,outside_label,GSK_FILL_RULE_EVEN_ODD);
	}
	gtk_snapshot_append_stroke(snap,path,stroke,&shadow);
	gsk_stroke_set_line_width(stroke,1.5);
	gtk_snapshot_append_stroke(snap,path,stroke,&ink);
	if(aim->ring) gtk_snapshot_pop(snap);
}

static void snapshot_home_void(GtkSnapshot *snap) {
	if(home_void.phase==VOID_HIDDEN) return;
	double age=home_void.age,scale_x=1,scale_y=1,alpha=1,dx=0,dy=0;
	if(home_void.phase==VOID_AIM && home_void.tick) {
		double t=CLAMP(age/.29,0,1);
		double p=1-pow(1-t,3);
		scale_x=.08+.92*p+.09*sin(M_PI*t)*p;
		scale_y=.24+.76*p;
		alpha=p;
		if(home_void.armed && home_void.shudder<.42) {
			double s=home_void.shudder/.42;
			double decay=(1-s)*(1-s);
			dx=2.4*decay*sin(-6*M_PI*s);
			dy=1.1*decay*sin(4*M_PI*s);
		}
	} else if(home_void.phase==VOID_COLLAPSE) {
		double p=CLAMP(age/home_void_collapse_seconds(),0,1);
		scale_x=1-.97*p*p;
		scale_y=1-.99*(home_void.window?p*p:p);
		alpha=1-p*p;
	}
	struct profile_rect box=home_void_box();
	graphene_rect_t bounds=GRAPHENE_RECT_INIT(box.x,box.y,box.w,box.h);
	cairo_t *cr=gtk_snapshot_append_cairo(snap,&bounds);
	cairo_translate(cr,home_void.x,home_void.y);
	cairo_scale(cr,home_void.scale,home_void.scale);
	cairo_save(cr);
	cairo_translate(cr,dx,dy);
	cairo_scale(cr,scale_x,scale_y);
	if(alpha<1) cairo_push_group(cr);
	map_void_paint(cr,home_void.orbit,home_void.armed,home_void.phase==VOID_AIM && home_void.armed);
	if(alpha<1) {
		cairo_pop_group_to_source(cr);
		cairo_paint_with_alpha(cr,alpha);
	}
	cairo_restore(cr);
	cairo_destroy(cr);

	if(home_void.phase==VOID_SWALLOW) {
		double t=CLAMP(age/home_void_pull_seconds,0,1),travel=pow(t,1.6);
		double from_x=home_void.source_x-home_void.x,from_y=home_void.source_y-home_void.y;
		double radius=hypot(from_x,from_y)*(1-travel);
		double capture=MAX(0,1-radius/(50*home_void.scale));
		double bearing=atan2(from_y,from_x)+.62*travel*travel+1.5*capture*capture;
		double x=home_void.x+radius*cos(bearing),y=home_void.y+radius*sin(bearing);
		double size=home_void.source_size*(1-.97*pow(capture,1.2));
		double stretch=sin(M_PI*capture);
		stretch=.28*stretch*stretch;
		gtk_snapshot_save(snap);
		gtk_snapshot_translate(snap,&GRAPHENE_POINT_INIT(x,y));
		gtk_snapshot_rotate(snap,145*t*t);
		gtk_snapshot_scale(snap,1+stretch,1-stretch);
		snapshot_home_marker(snap,&home_void.marker,-size*.5,-size*.5,size,
			HOME_MARKER_IDLE,0,1-capture*capture*capture);
		gtk_snapshot_restore(snap);
	}
}

typedef GtkWidget MapHomeAim;
typedef GtkWidgetClass MapHomeAimClass;
G_DEFINE_TYPE(MapHomeAim,map_home_aim,GTK_TYPE_WIDGET)

static void home_aim_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	if(!pins_visible()) return;
	if(home_dragging) {
		const struct home_drag_geometry *aim=&home_drag_geometry;
		snapshot_home_beam(snap,aim);
		if(aim->ring) {
			snapshot_home_ring(snap,aim->ship_x,aim->ship_y,aim->ring,.95);
			snapshot_home_dock_hint(widget,snap,aim);
		}
		snapshot_home_void(snap);
		return;
	}
	snapshot_home_void(snap);
	struct plane plane=node_plane(view_w,view_h);
	double tx,ty;
	gboolean target=home_drop_node && marker(plane,home_drop_node,&tx,&ty);
	double size=home_window_size();
	if(home_fly_tick && target) {
		struct map_drift_return_frame frame=map_drift_return_frame(home_fly_progress);
		double x=home_fly_x+(tx-home_fly_x)*frame.travel;
		double y=home_fly_y+(ty-home_fly_y)*frame.travel;
		size*=frame.scale;
		snapshot_home_marker(snap,&home_fly_marker,x-size*.5,y-size*.5,size,HOME_MARKER_IDLE,0,frame.alpha);
	} else if(home_docking && !home_fly_tick) {
		snapshot_home_marker(snap,&home_fly_marker,home_fly_x-size*.5,home_fly_y-size*.5,size,HOME_MARKER_IDLE,0,1);
		if(target) snapshot_home_ring(snap,tx,ty,home_target_radius(home_drop_node),.95);
	}
	if(home_selected) {
		for(char **n=names;n && *n;n++) {
			double nx,ny;
			if(**n && panelHomeNodeAcceptsWindow(*n) && marker(plane,*n,&nx,&ny))
				snapshot_home_ring(snap,nx,ny,home_target_radius(*n),.52);
		}
	}
}

static void map_home_aim_class_init(MapHomeAimClass *c) {
	GTK_WIDGET_CLASS(c)->snapshot=home_aim_snapshot;
}

static void map_home_aim_init(MapHomeAim *w) {
	gtk_widget_set_can_target(GTK_WIDGET(w),FALSE);
	gtk_widget_set_hexpand(GTK_WIDGET(w),TRUE);
	gtk_widget_set_vexpand(GTK_WIDGET(w),TRUE);
}

static void home_windows_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	(void)widget;
	if(!pins_visible()) return;
	for(guint i=0;home_windows && i<home_windows->len;i++) {
		struct home_window *w=g_ptr_array_index(home_windows,i);
		struct profile_rect box;
		if(w->id==home_docking || home_void_captured(w->id)) continue;
		if(home_window_box(w,&box)) {
			unsigned feedback=HOME_MARKER_IDLE;
			if(w->id==home_selected || (home_dragging && w->id==home_pressed)) feedback|=HOME_MARKER_SELECTED;
			if(w->id==home_hovered) feedback|=HOME_MARKER_HOVER;
			if(w->id==home_pressed) feedback|=HOME_MARKER_PRESSED;
			double trace=w->id==home_hovered && home_trace_tick?home_trace_progress:0;
			double alpha=home_dragging && w->id!=home_pressed?HOME_DRAG_CONTEXT_OPACITY:1;
			snapshot_home_marker(snap,&w->marker,box.x,box.y,box.w,feedback,trace,alpha);
		}
	}
	if(home_preview_id) {
		const struct home_window *w=home_window_find(home_preview_id);
		if(w) {
			graphene_rect_t bounds=GRAPHENE_RECT_INIT(home_preview.x,home_preview.y+home_preview.h,home_preview.w,15);
			cairo_t *cr=gtk_snapshot_append_cairo(snap,&bounds);
			PangoLayout *label=pango_cairo_create_layout(cr);
			PangoFontDescription *font=shell_font_description(NULL, 10.67, PANGO_WEIGHT_NORMAL);
			pango_layout_set_font_description(label,font);
			pango_font_description_free(font);
			pango_layout_set_text(label,"Move to a Node to work",-1);
			pango_layout_set_width(label,home_preview.w*PANGO_SCALE);
			pango_layout_set_ellipsize(label,PANGO_ELLIPSIZE_END);
			pango_layout_set_alignment(label,PANGO_ALIGN_CENTER);
			cairo_rectangle(cr,home_preview.x,home_preview.y+home_preview.h,home_preview.w,15);
			shell_ink(cr,shell.well,.97);
			cairo_fill(cr);
			cairo_move_to(cr,home_preview.x,home_preview.y+home_preview.h+1);
			shell_ink(cr,shell.text,1);
			pango_cairo_show_layout(cr,label);
			g_object_unref(label);
			cairo_destroy(cr);
		}
	}
}
static void map_home_windows_class_init(MapHomeWindowsClass *c) {
	GTK_WIDGET_CLASS(c)->snapshot=home_windows_snapshot;
}
static void map_home_windows_init(MapHomeWindows *w) {
	gtk_widget_set_can_target(GTK_WIDGET(w),FALSE);
	gtk_widget_set_hexpand(GTK_WIDGET(w),TRUE);
	gtk_widget_set_vexpand(GTK_WIDGET(w),TRUE);
}

static void clear_pin_layout(void) {
	pin_tile_count=0;
	map_pointer_set_pin_layout(NULL,0,view_w,view_h);
	if(pin_count_layer) gtk_widget_set_visible(pin_count_layer,FALSE);
	g_clear_pointer(&pin_counts,g_array_unref);
}

static gboolean apply_pin_layout(gpointer unused) {
	(void)unused;
	pin_layout_idle=0;
	if(!pins_visible() || !pinned_windows || !pinned_windows->len || !pin_members) {
		clear_pin_layout();
		return G_SOURCE_REMOVE;
	}
	GHashTable *groups=g_hash_table_new_full(g_str_hash,g_str_equal,NULL,g_free);
	for(guint i=pinned_windows->len;i>0;i--) {
		uint64_t id=g_array_index(pinned_windows,uint64_t,i-1);
		const char *name=g_hash_table_lookup(pin_members,&id);
		if(!name || !*name) continue;
		struct map_pin_group *group=g_hash_table_lookup(groups,name);
		if(!group) {
			group=g_new0(struct map_pin_group,1);
			g_hash_table_insert(groups,(gpointer)name,group);
		}
		if(group->count<PIN_MAP_PER_SHIP) group->ids[group->count]=id;
		group->count++;
	}
	size_t used=0;
	GArray *counts=g_array_new(FALSE,FALSE,sizeof(struct map_pin_count));
	struct plane plane=node_plane(view_w,view_h);
	struct profile_layout layout;
	struct profile_data *record;
	struct profile_rect *detail=profile_layout_at(view_w,view_h,&layout,&record)?&layout.card:
		planet_layout.confirmation.w>0?&planet_layout.confirmation:planet_layout.card.w>0?&planet_layout.card:
		wifi_layout.confirmation.w>0?&wifi_layout.confirmation:wifi_layout.card.w>0?&wifi_layout.card:NULL;
	double hx,hy,x,y,inset;
	struct plane frame=border_plane(view_w,view_h,&inset);
	struct map_pin_route span, *route=NULL;
	struct route_span visible;
	map_origin_point(&hx,&hy);
	if(route_endpoint(plane,frame,inset,selected_node,&x,&y) &&
			route_visible_span(hx,hy,x,y,&visible)) {
		double length=hypot(x-hx,y-hy);
		double dx=(x-hx)/length,dy=(y-hy)/length;
		span=(struct map_pin_route){hx+dx*visible.first,hy+dy*visible.first,
			hx+dx*visible.last,hy+dy*visible.last};
		route=&span;
	}
	// The dock reserves one extra gap above the guide when fitting ships.
	// A compact preview can use that gap and still clear the guide's paint.
	double safe_bottom=frame.y+frame.height-MAX(guide_height-MAP_PANEL_GAP,inset+map_frame_cut_at(inset))-3-tray_bottom_space();
	safe_bottom=frame.y+pip_safe_height(frame.y,safe_bottom-frame.y);
	for(unsigned i=0;names && names[i];i++) {
		struct map_pin_group *group=g_hash_table_lookup(groups,names[i]);
		if(group && *names[i]) map_pin_ship(names[i],i+1,group,plane,safe_bottom,detail,route,pin_tiles,&used,counts);
	}
	g_hash_table_unref(groups);
	pin_tile_count=used;
	map_pointer_set_pin_layout(pin_tiles,used,view_w,view_h);
	if(!pin_counts || pin_counts->len!=counts->len || (counts->len &&
			memcmp(pin_counts->data,counts->data,counts->len*sizeof(struct map_pin_count))!=0)) {
		g_clear_pointer(&pin_counts,g_array_unref);
		pin_counts=counts;
		gtk_widget_set_visible(pin_count_layer,counts->len>0);
		gtk_widget_queue_draw(pin_count_layer);
	} else g_array_unref(counts);
	return G_SOURCE_REMOVE;
}

static void sync_pip_home_cover(void) {
	if(pip_home_area.w<=0 && !pip_home_covered) return;
	gboolean covered=FALSE;
	if(pip_home_area.w>0) {
		struct profile_layout detail;
		struct profile_data *record;
		struct profile_rect candidates[]={planet_layout.card,planet_layout.confirmation,
			wifi_layout.card,wifi_layout.confirmation,{0}};
		if(detail_layer && gtk_widget_get_visible(detail_layer) &&
				profile_layout_at(view_w,view_h,&detail,&record))
			candidates[G_N_ELEMENTS(candidates)-1]=detail.card;
		for(unsigned i=0;i<G_N_ELEMENTS(candidates);i++) {
			const struct profile_rect *card=&candidates[i];
			if(card->w>0 && map_pin_overlap(card,2,pip_home_area.x,pip_home_area.y,pip_home_area.w,pip_home_area.h)) {
				covered=TRUE;
				break;
			}
		}
	}
	if(pip_home_covered!=covered) {
		pip_home_covered=covered;
		map_pointer_pip_home_cover(covered);
	}
}

static void sync_pin_layout(void) {
	sync_pip_home_cover();
	sync_home_windows(FALSE);
	if(!pins_visible()) {
		g_clear_handle_id(&pin_layout_idle,g_source_remove);
		clear_pin_layout();
	} else if(!pin_layout_idle && pinned_windows && pinned_windows->len) {
		pin_layout_idle=g_idle_add(apply_pin_layout,NULL);
	} else if(!pinned_windows || !pinned_windows->len) {
		clear_pin_layout();
	}
}

static void pin_hud_mapped(GtkWidget *widget,gpointer data) {
	(void)widget;(void)data;
	sync_pin_layout();
}

void map_hud_pin_window(uint64_t id,gboolean pinned) {
	if(!id) return;
	if(!pinned_windows) pinned_windows=g_array_new(FALSE,FALSE,sizeof(uint64_t));
	for(guint i=0;i<pinned_windows->len;i++) {
		if(g_array_index(pinned_windows,uint64_t,i)!=id) continue;
		if(!pinned) {
			g_array_remove_index(pinned_windows,i);
			sync_pin_layout();
		}
		return;
	}
	if(pinned) {
		// Wayland replays oldest first. The last pin is shown first.
		g_array_append_val(pinned_windows,id);
		sync_pin_layout();
	}
}

void map_hud_pin_reset(void) {
	g_clear_pointer(&pinned_windows,g_array_unref);
	sync_pin_layout();
}

void map_hud_pin_membership(const char *mapped_windows) {
	if(g_strcmp0(pin_membership_rows,mapped_windows)==0) return;
	g_free(pin_membership_rows);
	pin_membership_rows=g_strdup(mapped_windows);
	if(!pin_members) pin_members=g_hash_table_new_full(g_int64_hash,g_int64_equal,g_free,g_free);
	g_hash_table_remove_all(pin_members);
	g_auto(GStrv) lines=g_strsplit(mapped_windows?mapped_windows:"","\n",-1);
	if(g_strcmp0(home_window_session,lines[0])!=0) {
		map_hud_window_cancel();
		stop_home_void();
		stop_home_flight();
		g_clear_pointer(&home_windows,g_ptr_array_unref);
		g_free(home_window_session);
		home_window_session=g_strdup(lines[0]);
	}
	GPtrArray *next=g_ptr_array_new_with_free_func(free_home_window);
	gboolean markers_changed=FALSE;
	for(char **line=*lines?lines+1:lines;*line;line++) {
		g_auto(GStrv) fields=g_strsplit(*line,"\t",3);
		if(g_strv_length(fields)!=3) continue;
		uint64_t id=g_ascii_strtoull(fields[0],NULL,10);
		if(!id) continue;
		uint64_t *key=g_new(uint64_t,1);
		*key=id;
		g_hash_table_replace(pin_members,key,g_strdup(fields[1]));
		if(*fields[1]) continue;
		struct home_window *old=home_window_find(id),*w=g_new0(struct home_window,1);
		w->id=id;
		w->app=g_strdup(fields[2]);
		w->place=old?old->place:G_MAXUINT;
		if(old && g_str_equal(old->app,w->app)) {
			w->marker=old->marker;
			old->marker.icon=NULL;
		} else {
			w->marker=home_marker_for(w->app);
			markers_changed=TRUE;
		}
		g_ptr_array_add(next,w);
	}
	GHashTable *used=g_hash_table_new(g_direct_hash,g_direct_equal);
	for(guint i=0;i<next->len;i++) {
		struct home_window *w=g_ptr_array_index(next,i);
		if(w->place!=G_MAXUINT) g_hash_table_add(used,GUINT_TO_POINTER(w->place+1));
	}
	unsigned free_place=0;
	for(guint i=0;i<next->len;i++) {
		struct home_window *w=g_ptr_array_index(next,i);
		if(w->place!=G_MAXUINT) continue;
		while(g_hash_table_contains(used,GUINT_TO_POINTER(free_place+1))) free_place++;
		w->place=free_place++;
	}
	g_hash_table_unref(used);
	markers_changed|=next->len!=(home_windows?home_windows->len:0);
	g_clear_pointer(&home_windows,g_ptr_array_unref);
	home_windows=next;
	if(!home_window_find(home_selected)) home_selected=0;
	if(!home_window_find(home_hovered)) home_hovered=0;
	if(home_pressed && !home_window_find(home_pressed)) map_hud_window_cancel();
	if(markers_changed && home_window_layer) gtk_widget_queue_draw(home_window_layer);
	if(home_dragging) gtk_widget_queue_draw(annotations);
	sync_pin_layout();
}

void map_hud_pin_default_changed(void) { sync_pin_layout(); }

void map_hud_pin_covered(gboolean covered) {
	if(pins_covered==covered) return;
	pins_covered=covered;
	sync_pin_layout();
}

static double music_boost(const char *name);
#define DEVICE_AVOID_MAX 24
#define WIFI_AVOID_MAX 24
static guint device_avoid(struct map_drift_area *out,guint max);
static guint wifi_avoid(struct map_drift_area *out,guint max);
static void sync_device_tick(void);
static void sync_wifi_tick(void);

// Roaming fleet. The tick runs only on focused, settled Home with motion;
// focus loss, overlays that pause the route, the radar and Arcade freeze it.
static guint drift_tick;
static gint64 drift_last;

static gboolean drift_can_move(void) {
	return route_allowed && transit_motion() && showing_map && on_home && !arcade_playing &&
		!intro_tick && !intro_suppressed && annotations && gtk_widget_get_visible(annotations);
}

// Start every ship from its slot, so the first frame matches Motion Off.
static void drift_seed(void) {
	struct plane p=node_plane(view_w,view_h);
	double x,y;
	map_drift_clear();
	fleet_point(p,0,&x,&y);
	map_drift_place("",x,y);
	for(char **n=names;n&&*n;++n)
		if(**n && marker(p,*n,&x,&y)) map_drift_place(*n,x,y);
	map_drift_set_docked(map_ship_mode==MAP_SHIPS_DOCKED,FALSE);
	drift_started=TRUE;
}

// The painted box a ship keeps clear: hull, label, badge, comms or music
// zone, and its pinned preview row below.
static struct map_drift_box drift_box(const char *name,GHashTable *pinned) {
	struct map_drift_pose pose;
	if(!map_drift_pose(name,&pose)) return (struct map_drift_box){0};
	struct profile_rect r=map_pin_marker(name,pose.x,pose.y);
	struct map_drift_box box={pose.x-r.x,pose.y-r.y,r.x+r.w-pose.x,r.y+r.h-pose.y};
	if(g_hash_table_contains(pinned,name))
		box.bottom+=(fleet.cell_w<264 || fleet.cell_h<136?23:44)+7;
	return box;
}

static GHashTable *drift_pinned_names(void) {
	GHashTable *pinned=g_hash_table_new(g_str_hash,g_str_equal);
	for(guint i=0;pinned_windows && pin_members && i<pinned_windows->len;i++) {
		uint64_t id=g_array_index(pinned_windows,uint64_t,i);
		const char *name=g_hash_table_lookup(pin_members,&id);
		if(name && *name) g_hash_table_add(pinned,(gpointer)name);
	}
	return pinned;
}

static void fit_drift_poses(struct plane p,gboolean reflow) {
	struct map_drift_area area={p.x,p.y,p.width,p.height};
	g_autoptr(GHashTable) pinned=drift_pinned_names();
	map_drift_set_box("",drift_box("",pinned));
	for(char **n=names;n&&*n;++n)
		if(**n && map_drift_known(*n)) map_drift_set_box(*n,drift_box(*n,pinned));
	if(reflow) map_drift_fit(area);
	if(map_ship_mode!=MAP_SHIPS_DOCKED) return;
	for(char **n=names;n&&*n;++n) {
		double x,y;
		if(!**n || map_drift_known(*n) || !marker(p,*n,&x,&y)) continue;
		map_drift_place(*n,x,y);
		map_drift_set_box(*n,drift_box(*n,pinned));
		map_drift_place_free(*n,area);
	}
}

static gboolean fleet_should_tick(void) {
	return drift_can_move() && (map_ship_mode==MAP_SHIPS_FREELY || map_drift_settling());
}

static gboolean drift_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer unused) {
	(void)widget;(void)unused;
	if(!fleet_should_tick()) {
		drift_tick=0;drift_last=0;
		return G_SOURCE_REMOVE;
	}
	if(!map_hud_animation_frame(clock)) return G_SOURCE_CONTINUE;
	gint64 now=gdk_frame_clock_get_frame_time(clock),elapsed=now-drift_last;
	drift_last=now;
	if(!drift_started) drift_seed();
	// Do not jump through an interval without frames (occluded, paused).
	if(elapsed<=0 || elapsed>250000) return G_SOURCE_CONTINUE;
	struct plane p=node_plane(view_w,view_h);
	struct map_drift_area area={p.x,p.y,p.width,p.height};
	if(map_ship_mode==MAP_SHIPS_DOCKED) {
		// Only the heading and engine thrust change while ships settle.
		map_drift_step(area,elapsed/1e6,1,NULL,FALSE,NULL,0);
		gtk_widget_queue_draw(annotations);
		if(origin_layer) gtk_widget_queue_draw(origin_layer);
		if(zone_layer && music_nodes && g_hash_table_size(music_nodes)) gtk_widget_queue_draw(zone_layer);
		if(route_layer && selected_node && *selected_node) gtk_widget_queue_draw(route_layer);
		if(map_drift_settling()) return G_SOURCE_CONTINUE;
		drift_tick=0;drift_last=0;
		return G_SOURCE_REMOVE;
	}
	g_autoptr(GHashTable) pinned=drift_pinned_names();
	map_drift_set_box("",drift_box("",pinned));
	for(char **n=names;n&&*n;++n) {
		if(!**n) continue;
		if(!map_drift_known(*n)) map_drift_release(*n);
		map_drift_set_box(*n,drift_box(*n,pinned));
		map_drift_set_boost(*n,music_boost(*n));
	}
	struct map_drift_area avoid[6+DEVICE_AVOID_MAX+WIFI_AVOID_MAX+32];
	guint avoid_count=0;
	struct profile_layout card;
	struct profile_data *record;
	gboolean card_open=detail_layer && gtk_widget_get_visible(detail_layer) &&
		profile_layout_at(view_w,view_h,&card,&record);
	if(card_open) avoid[avoid_count++]=(struct map_drift_area){card.card.x,card.card.y,card.card.w,card.card.h};
	struct profile_rect device_card=planet_layout.card;
	if(device_card.w>0) avoid[avoid_count++]=(struct map_drift_area){device_card.x,device_card.y,device_card.w,device_card.h};
	device_card=planet_layout.confirmation;
	if(device_card.w>0) avoid[avoid_count++]=(struct map_drift_area){device_card.x,device_card.y,device_card.w,device_card.h};
	device_card=wifi_layout.confirmation.w>0?wifi_layout.confirmation:wifi_layout.card;
	if(device_card.w>0) avoid[avoid_count++]=(struct map_drift_area){device_card.x,device_card.y,device_card.w,device_card.h};
	// Ships steer around Bluetooth bubbles and planets and Wi-Fi beacons too.
	avoid_count+=device_avoid(avoid+avoid_count,DEVICE_AVOID_MAX);
	avoid_count+=wifi_avoid(avoid+avoid_count,WIFI_AVOID_MAX);
	if(home_void.phase!=VOID_HIDDEN) {
		struct profile_rect box=home_void_box();
		avoid[avoid_count++]=(struct map_drift_area){box.x,box.y,box.w,box.h};
	}
	guint windows=0;
	for(guint i=0;home_windows && i<home_windows->len && windows<32;i++) {
		struct home_window *w=g_ptr_array_index(home_windows,i);
		struct profile_rect box;
		if(home_window_box(w,&box)) {
			avoid[avoid_count++]=(struct map_drift_area){box.x-4,box.y-4,box.w+8,box.h+8};
			windows++;
		}
	}
	for(char **n=names;n && *n;++n) map_drift_set_stasis(*n,node_asleep(*n));
	map_drift_step(area,elapsed/1e6,MAX(.6,fleet.scale),relay_node?relay_node:selected_node,home_dragging,
		avoid,avoid_count);
	gtk_widget_queue_draw(annotations);
	if(origin_layer) gtk_widget_queue_draw(origin_layer);
	if(zone_layer && gtk_widget_get_visible(zone_layer) && music_nodes && g_hash_table_size(music_nodes))
		gtk_widget_queue_draw(zone_layer);
	if(route_layer && gtk_widget_get_visible(route_layer) && selected_node && *selected_node)
		gtk_widget_queue_draw(route_layer);
	if(relay_node && relay_layer) gtk_widget_queue_draw(relay_layer);
	if(card_open) {
		// The selected ship and Mothership brake to a stop under the card.
		struct map_drift_pose ship,mother;
		if((map_drift_pose(selected_node,&ship) && ship.speed>0) ||
				(map_drift_pose("",&mother) && mother.speed>0))
			gtk_widget_queue_draw(detail_layer);
	}
	sync_pin_layout();
	return G_SOURCE_CONTINUE;
}

static void sync_drift_motion(void) {
	if(drift_started && !transit_motion()) {
		if(map_ship_mode==MAP_SHIPS_FREELY) {
			map_drift_clear();
			drift_started=FALSE;
			redraw_fleet();
		} else if(map_drift_settling()) {
			map_drift_set_docked(TRUE,FALSE);
			redraw_fleet();
		}
	}
	if(!drift_started && map_ship_mode==MAP_SHIPS_DOCKED && showing_map && on_home &&
			!intro_tick && !intro_suppressed && view_w>0 && view_h>0) drift_seed();
	if(fleet_should_tick()) {
		if(!drift_tick) drift_tick=gtk_widget_add_tick_callback(annotations,drift_frame,NULL,NULL);
	} else if(drift_tick) {
		gtk_widget_remove_tick_callback(annotations,drift_tick);
		drift_tick=0;drift_last=0;
	}
	sync_device_tick();
	sync_wifi_tick();
}

// Bluetooth devices (map-devices.c). The scene is the roam area with the
// ships, their labels, an open Detail card and the open Systems board kept
// clear. The board lives in the Panel window, which shares output logical
// coordinates with this HUD.
static guint device_tick;
static gint64 device_last;

// Ships, their labels, an open Detail card and the board; with cards, the
// open Map device or network card too.
static GArray *map_avoid(gboolean include_cards) {
	GArray *avoid=g_array_new(FALSE,FALSE,sizeof(struct map_devices_rect));
	struct plane p=node_plane(view_w,view_h);
	double hx,hy;
	map_origin_point(&hx,&hy);
	struct profile_rect r=map_pin_marker("",hx,hy);
	g_array_append_val(avoid,((struct map_devices_rect){r.x,r.y,r.w,r.h}));
	for(char **n=names;n&&*n;++n) {
		double x,y;
		if(!**n || !marker(p,*n,&x,&y)) continue;
		r=map_pin_marker(*n,x,y);
		g_array_append_val(avoid,((struct map_devices_rect){r.x,r.y,r.w,r.h}));
	}
	struct profile_layout card;
	struct profile_data *record;
	if(detail_layer && gtk_widget_get_visible(detail_layer) && profile_layout_at(view_w,view_h,&card,&record))
		g_array_append_val(avoid,((struct map_devices_rect){card.card.x,card.card.y,card.card.w,card.card.h}));
	struct map_devices_rect board;
	if(systems_board_bounds(&board.x,&board.y,&board.width,&board.height)) g_array_append_val(avoid,board);
	if(include_cards) {
		const struct profile_rect popups[]={planet_layout.card,planet_layout.confirmation,wifi_layout.card,wifi_layout.confirmation};
		for(guint i=0;i<G_N_ELEMENTS(popups);i++)
			if(popups[i].w>0) g_array_append_val(avoid,((struct map_devices_rect){popups[i].x,popups[i].y,popups[i].w,popups[i].h}));
	}
	return avoid;
}

static struct map_devices_scene map_scene(const GArray *avoid) {
	struct plane p=node_plane(view_w,view_h);
	double hx,hy;
	map_origin_point(&hx,&hy);
	return (struct map_devices_scene){
		.area={p.x,p.y,p.width,p.height},.scale=fleet.scale,.mothership_scale=fleet.hull_scale,
		.mx=hx,.my=hy,.heading=ship_heading(""),
		.avoid=(const struct map_devices_rect *)avoid->data,.avoid_count=avoid->len,
		.ink={text_color.red,text_color.green,text_color.blue},
	};
}

// Mount the ruler inside the frame's bottom edge, beside the Home guide.
static struct map_devices_rect wifi_ruler(void) {
	double inset;
	struct plane frame=border_plane(view_w,view_h,&inset);
	if(frame.height-2*inset<480) return (struct map_devices_rect){0};
	const double frame_inset=map_frame_content_inset(0);
	const double side=frame_inset+map_frame_cut_at(frame_inset)+1;
	const double strip_height=42,guide_gap=8,min_width=160;
	double left=frame.x+side,right=frame.x+frame.width-side;
	double bottom=frame.y+frame.height-frame_inset-2;
	if(guide_width>0) {
		double left_end=CLAMP(guide_x-guide_gap,left,right);
		double right_start=CLAMP(guide_x+guide_width+guide_gap,left,right);
		double left_width=left_end-left,right_width=right-right_start;
		if(MAX(left_width,right_width)<min_width) {
			// A narrow frame needs its full width for all three bands.
			bottom=frame.y+frame.height-guide_height+MAP_PANEL_GAP-guide_gap;
		} else if(left_width>right_width) {
			right=left_end;
		} else {
			left=right_start;
		}
	}
	return (struct map_devices_rect){left,bottom-strip_height,right-left,strip_height};
}

// Bluetooth devices keep clear of Wi-Fi beacons and the other way round.
static GArray *device_scene(struct map_devices_scene *scene,gboolean include_cards) {
	GArray *avoid=map_avoid(include_cards);
	if(map_wifi_visible()) {
		struct map_wifi_scene other={.map=map_scene(avoid)};
		struct map_devices_rect boxes[32];
		guint n=map_wifi_avoid(&other,boxes,G_N_ELEMENTS(boxes));
		g_array_append_vals(avoid,boxes,n);
	}
	*scene=map_scene(avoid);
	return avoid;
}

static GArray *wifi_scene(struct map_wifi_scene *scene,gboolean include_cards) {
	GArray *avoid=map_avoid(include_cards);
	if(map_devices_visible()) {
		struct map_devices_scene other=map_scene(avoid);
		struct map_devices_rect boxes[48];
		guint n=map_devices_avoid(&other,boxes,G_N_ELEMENTS(boxes));
		g_array_append_vals(avoid,boxes,n);
	}
	scene->map=map_scene(avoid);
	scene->ruler=wifi_ruler();
	return avoid;
}

static const struct bt_device *planet_device(void) {
	if(!planet_path || bt_state(NULL)!=BT_ON) return NULL;
	GPtrArray *paired=bt_paired();
	for(guint i=0;i<paired->len;i++) {
		const struct bt_device *device=g_ptr_array_index(paired,i);
		if(g_str_equal(device->path,planet_path)) return device;
	}
	return NULL;
}

static void reset_planet_target(void) {
	g_clear_pointer(&planet_path,g_free);
	g_clear_pointer(&planet_focus,g_free);
	planet_confirming=FALSE;
	planet_control=planet_pressed=DEVICE_NO_CONTROL;
}

static gboolean planet_detail_allowed(void) {
	return on_home && showing_map && !intro_tick && !intro_suppressed && !arcade_playing &&
		!relay_node && !retract_tick && map_frame_available(view_w,view_h,panel_home_gap());
}

// The device and network cards share one layer.
static void sync_card_layer(void) {
	gboolean visible=planet_path || planet_focus || wifi_key || wifi_focus;
	gtk_widget_set_visible(planet_detail_layer,visible);
	if(visible) gtk_widget_queue_draw(planet_detail_layer);
}

static void sync_planet_detail(void) {
	if(!planet_detail_layer) return;
	gboolean had_card=planet_layout.card.w>0;
	if(!planet_detail_allowed()) reset_planet_target();
	planet_marker=(struct map_devices_rect){0};
	const char *target=planet_path?planet_path:planet_focus;
	if(target) {
		struct map_devices_scene scene;
		g_autoptr(GArray) avoid=device_scene(&scene,FALSE);
		struct map_devices_rect footprint;
		const struct bt_device *device=planet_device();
		if((planet_path && !device) || !map_devices_planet(&scene,target,&footprint,&planet_marker)) {
			reset_planet_target();
		} else if(device) {
			struct map_devices_rect boxes[48];
			guint count=map_devices_avoid(&scene,boxes,G_N_ELEMENTS(boxes));
			g_array_append_vals(avoid,boxes,count);
			struct map_devices_rect r=scene.area;
			if(!device_detail_layout(&planet_layout,
					(struct profile_rect){r.x+5,r.y+5,r.width-10,r.height-10},
					footprint,avoid,device,planet_confirming))
				planet_confirming=FALSE;
		}
	}
	if(!planet_path) planet_layout=(struct device_detail_layout){0};
	sync_card_layer();
	if(had_card || planet_layout.card.w>0) sync_pin_layout();
}

void map_hud_device_board_changed(void) {
	if(systems_board_visible() && planet_confirming) {
		planet_confirming=FALSE;
		planet_control=DEVICE_FORGET;
	}
	if(systems_board_visible() && wifi_confirming) {
		wifi_confirming=FALSE;
		wifi_control=WIFI_FORGET;
	}
	if(planet_path) sync_planet_detail();
	if(wifi_key) sync_wifi_detail();
}

static gboolean clear_planet_detail(void) {
	if(!planet_path && !planet_focus) return FALSE;
	reset_planet_target();
	sync_planet_detail();
	return TRUE;
}

static enum map_device_hit planet_at(double x,double y,const char **path) {
	if(!map_devices_visible()) return MAP_DEVICE_MISS;
	struct map_devices_scene scene;
	g_autoptr(GArray) avoid=device_scene(&scene,TRUE);
	return map_devices_hit(&scene,x,y,path);
}

static void open_planet_detail(const char *path,gboolean keyboard) {
	map_hud_deselect();
	planet_path=g_strdup(path);
	planet_control=keyboard?DEVICE_CLOSE:DEVICE_NO_CONTROL;
	sync_planet_detail();
}

static enum device_control planet_control_at(double x,double y) {
	if(planet_layout.card.w<=0) return DEVICE_NO_CONTROL;
	enum device_control start=planet_confirming?DEVICE_CANCEL:DEVICE_CLOSE;
	enum device_control end=planet_confirming?DEVICE_REMOVE:DEVICE_FORGET;
	for(enum device_control n=start;n<=end;n++)
		if(profile_contains(planet_layout.controls[n],4,x,y)) return n;
	return DEVICE_NO_CONTROL;
}

static void close_planet_card(gboolean restore_focus) {
	char *path=restore_focus?g_strdup(planet_path):NULL;
	reset_planet_target();
	planet_focus=path;
	sync_planet_detail();
}

static void planet_activate(enum device_control control,gboolean keyboard) {
	const struct bt_device *device=planet_device();
	if(!device) return;
	switch(control) {
	case DEVICE_CLOSE: close_planet_card(keyboard);return;
	case DEVICE_CONNECTION: if(!device->busy) bt_connect(device->path,!device->connected);return;
	case DEVICE_FORGET:
		if(device->busy) return;
		planet_confirming=TRUE;
		planet_control=DEVICE_CANCEL;
		break;
	case DEVICE_CANCEL:
	case DEVICE_REMOVE:
		if(control==DEVICE_REMOVE && !device->busy) bt_forget(device->path);
		planet_confirming=FALSE;
		planet_control=keyboard?DEVICE_FORGET:DEVICE_NO_CONTROL;
		break;
	default: return;
	}
	sync_planet_detail();
}

static gboolean planet_card_click(double x,double y) {
	if(planet_layout.card.w<=0) return FALSE;
	if(!planet_confirming && !profile_contains(planet_layout.card,10,x,y)) return FALSE;
	enum device_control control=planet_control_at(x,y);
	if(!planet_confirming && planet_control!=DEVICE_NO_CONTROL) {
		planet_control=DEVICE_NO_CONTROL;
		gtk_widget_queue_draw(planet_detail_layer);
	}
	planet_activate(control,FALSE);
	return TRUE;
}

static gboolean wifi_type(guint key,GdkModifierType mods);
static gboolean wifi_card_key(guint key,GdkModifierType mods,gboolean reverse);
static gboolean map_focus_next(gboolean reverse);
static gboolean fleet_focus_next(gboolean reverse);

gboolean map_hud_device_key(guint key,GdkModifierType mods) {
	if(!planet_detail_allowed()) return FALSE;
	// The password field takes text first, W, A, S and D included.
	if(wifi_layout.card.w>0 && !wifi_confirming && wifi_control==WIFI_FIELD && wifi_type(key,mods)) return TRUE;
	if(mods & (GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK|GDK_META_MASK|GDK_HYPER_MASK)) return FALSE;
	gboolean reverse=key==GDK_KEY_ISO_Left_Tab || (mods&GDK_SHIFT_MASK)!=0;
	if(wifi_key || wifi_focus) return wifi_card_key(key,mods,reverse);
	if(key==GDK_KEY_Tab || key==GDK_KEY_ISO_Left_Tab) {
		if(planet_layout.card.w>0) {
			const struct bt_device *device=planet_device();
			if(!device) return FALSE;
			enum device_control first=planet_confirming?DEVICE_CANCEL:DEVICE_CLOSE;
			enum device_control last=device->busy?first:planet_confirming?DEVICE_REMOVE:DEVICE_FORGET;
			if(planet_control<first || planet_control>last) planet_control=reverse?last:first;
			else if(reverse) planet_control=planet_control==first?last:planet_control-1;
			else planet_control=planet_control==last?first:planet_control+1;
			gtk_widget_queue_draw(planet_detail_layer);
			return TRUE;
		}
		return fleet_focus_next(reverse);
	}
	if(mods&GDK_SHIFT_MASK) return FALSE;
	if(key==GDK_KEY_Escape) {
		if(planet_confirming) planet_activate(DEVICE_CANCEL,TRUE);
		else if(planet_path) close_planet_card(TRUE);
		else return clear_planet_detail();
		return TRUE;
	}
	if(key==GDK_KEY_Return || key==GDK_KEY_KP_Enter || key==GDK_KEY_space) {
		if(planet_layout.card.w>0) {
			planet_activate(planet_control,TRUE);
			return TRUE;
		}
		if(planet_focus) {
			g_autofree char *path=g_strdup(planet_focus);
			open_planet_detail(path,TRUE);
			return TRUE;
		}
		// Space peeks at the selected ship; Enter connects, in the shell's handler.
		if(key==GDK_KEY_space && !planet_path && toggle_detail()) return TRUE;
	}
	return planet_confirming;
}

static guint device_avoid(struct map_drift_area *out,guint max) {
	if(!map_devices_visible()) return 0;
	struct map_devices_scene scene;
	g_autoptr(GArray) avoid=device_scene(&scene,TRUE);
	struct map_devices_rect rects[DEVICE_AVOID_MAX];
	guint n=map_devices_avoid(&scene,rects,MIN(max,DEVICE_AVOID_MAX));
	for(guint i=0;i<n;i++) out[i]=(struct map_drift_area){rects[i].x,rects[i].y,rects[i].width,rects[i].height};
	return n;
}

static gboolean device_can_move(void) {
	return drift_can_move() && map_devices_animating() && device_layer && gtk_widget_get_mapped(device_layer);
}

static gboolean device_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer unused) {
	(void)unused;
	if(!device_can_move()) {
		device_tick=0;device_last=0;
		gtk_widget_queue_draw(widget);
		return G_SOURCE_REMOVE;
	}
	if(!map_hud_animation_frame(clock)) return G_SOURCE_CONTINUE;
	gint64 now=gdk_frame_clock_get_frame_time(clock),elapsed=device_last?now-device_last:0;
	device_last=now;
	// Do not jump through an interval without frames (occluded, paused).
	if(elapsed>0 && elapsed<=250000) {
		struct map_devices_scene scene;
		g_autoptr(GArray) avoid=device_scene(&scene,TRUE);
		map_devices_place(&scene);
		map_devices_step(elapsed/1e6,&scene);
	}
	gtk_widget_queue_draw(widget);
	return G_SOURCE_CONTINUE;
}

static void sync_device_tick(void) {
	if(!device_layer) return;
	if(!transit_motion()) map_devices_settle();
	if(device_can_move()) {
		if(!device_tick) device_tick=gtk_widget_add_tick_callback(device_layer,device_frame,NULL,NULL);
	} else if(device_tick) {
		gtk_widget_remove_tick_callback(device_layer,device_tick);
		device_tick=0;device_last=0;
	}
	gtk_widget_queue_draw(device_layer);
}

static void devices_changed(void) {
	map_devices_sync(transit_motion());
	sync_planet_detail();
	sync_device_tick();
}

typedef GtkWidget MapDeviceLayer;
typedef GtkWidgetClass MapDeviceLayerClass;
G_DEFINE_TYPE(MapDeviceLayer,map_device_layer,GTK_TYPE_WIDGET)

// One circle as a GPU border: rings span the map, so no Cairo surface.
static void sonar_circle(GtkSnapshot *snap,double x,double y,double r,float width,GdkRGBA color) {
	if(r<=width) return;
	graphene_rect_t box=GRAPHENE_RECT_INIT(x-r,y-r,2*r,2*r);
	GskRoundedRect circle;
	gsk_rounded_rect_init_from_rect(&circle,&box,r);
	const float widths[4]={width,width,width,width};
	const GdkRGBA colors[4]={color,color,color,color};
	gtk_snapshot_append_border(snap,&circle,widths,colors);
}

// A dark edge and colored center keep the wave front readable over both
// light and dark wallpaper. The echo and trailing tint still fade faster.
static void sonar_ring(GtkSnapshot *snap,double x,double y,double r,double alpha,double k,unsigned signal) {
	double front=sqrt(alpha);
	sonar_circle(snap,x,y,r,3.5,shell_rgba(shell_mix(shell.well,signal,.35),front));
	sonar_circle(snap,x,y,r-1,1.5,shell_rgba(shell_mix(signal,SHELL_WHITE,.18),front));
	GdkRGBA tint=shell_rgba(signal,alpha*.4);
	sonar_circle(snap,x,y,r-6*k,1,tint);
	if(r<4) return;
	graphene_rect_t box=GRAPHENE_RECT_INIT(x-r,y-r,2*r,2*r);
	GskRoundedRect circle;
	gsk_rounded_rect_init_from_rect(&circle,&box,r);
	gtk_snapshot_push_rounded_clip(snap,&circle);
	const GskColorStop stops[2]={{0,{tint.red,tint.green,tint.blue,0}},{1,{tint.red,tint.green,tint.blue,alpha*.12}}};
	gtk_snapshot_append_radial_gradient(snap,&box,&GRAPHENE_POINT_INIT(x,y),r,r,MAX(0,(r-40*k)/r),1,stops,2);
	gtk_snapshot_pop(snap);
}

static void devices_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	if(intro_tick || arcade_playing || relay_node || !map_devices_visible()) return;
	int w=gtk_widget_get_width(widget),h=gtk_widget_get_height(widget);
	if(!map_frame_available(w,h,panel_home_gap())) return;
	double inset;
	struct plane border=border_plane(w,h,&inset);
	struct map_devices_scene scene;
	g_autoptr(GArray) avoid=device_scene(&scene,TRUE);
	map_devices_place(&scene);
	gboolean motion=transit_motion();
	struct map_devices_ring rings[8];
	guint ring_count=map_devices_rings(&scene,motion,rings,G_N_ELEMENTS(rings));
	if(ring_count) {
		graphene_rect_t inside=GRAPHENE_RECT_INIT(border.x+inset,border.y+inset,
			MAX(0,border.width-2*inset),MAX(0,border.height-2*inset));
		gtk_snapshot_push_clip(snap,&inside);
		for(guint i=0;i<ring_count;i++)
			sonar_ring(snap,scene.mx,scene.my,rings[i].radius,rings[i].alpha,MAX(.6,fleet.scale),shell.link);
		gtk_snapshot_pop(snap);
	}
	struct map_devices_rect parts[1+2*48];
	guint n=map_devices_parts(&scene,parts,G_N_ELEMENTS(parts));
	graphene_rect_t screen=GRAPHENE_RECT_INIT(0,0,w,h);
	for(guint i=0;i<n;i++) {
		if(parts[i].width<=0 || parts[i].height<=0) continue;
		graphene_rect_t bounds=GRAPHENE_RECT_INIT(parts[i].x,parts[i].y,parts[i].width,parts[i].height),clipped;
		if(!graphene_rect_intersection(&bounds,&screen,&clipped)) continue;
		cairo_t *cr=gtk_snapshot_append_cairo(snap,&clipped);
		plane_outline(cr,border,inset);
		cairo_clip(cr);
		map_devices_draw_part(cr,&scene,motion,i);
		cairo_destroy(cr);
	}
}

static void devices_layer_mapped(GtkWidget *widget,gpointer unused) {
	(void)widget;(void)unused;
	sync_device_tick();
}

static void map_device_layer_class_init(MapDeviceLayerClass *c) { GTK_WIDGET_CLASS(c)->snapshot=devices_snapshot; }
static void map_device_layer_init(MapDeviceLayer *self) {
	gtk_widget_set_can_target(GTK_WIDGET(self),FALSE);
	gtk_widget_set_hexpand(GTK_WIDGET(self),TRUE);gtk_widget_set_vexpand(GTK_WIDGET(self),TRUE);
	g_signal_connect(self,"map",G_CALLBACK(devices_layer_mapped),NULL);
	g_signal_connect(self,"unmap",G_CALLBACK(devices_layer_mapped),NULL);
}

// Wi-Fi networks (map-wifi.c) and their card (map-wifi-detail.c). The card
// shares the device card layer; opening one Map card closes the other.
static char *wifi_seen_error;
static gboolean wifi_field_open,wifi_reveal;
static GString *wifi_password;
static guint wifi_traffic_timer;
static guint64 wifi_rx_last,wifi_tx_last;
static gint64 wifi_bytes_at;
static double wifi_rx=-1,wifi_tx=-1;

static const struct wifi_network *wifi_card_network(void) {
	if(!wifi_key || wifi_state()!=WIFI_ON) return NULL;
	return wifi_find(wifi_key);
}

static struct wifi_detail_state wifi_card_state(void) {
	return (struct wifi_detail_state){wifi_field_open,wifi_reveal,wifi_confirming,
		wifi_password?wifi_password->str:"",wifi_rx,wifi_tx};
}

static void wipe_password(void) {
	if(!wifi_password) return;
	memset(wifi_password->str,0,wifi_password->len);
	g_string_truncate(wifi_password,0);
}

static void reset_wifi_target(void) {
	g_clear_pointer(&wifi_key,g_free);
	g_clear_pointer(&wifi_focus,g_free);
	g_clear_pointer(&wifi_seen_error,g_free);
	wifi_confirming=wifi_field_open=wifi_reveal=FALSE;
	wipe_password();
	wifi_control=wifi_pressed=WIFI_NO_CONTROL;
	map_wifi_select(NULL);
}

// The connected network's card shows live traffic, sampled once a second.
static gboolean wifi_traffic(gpointer unused) {
	(void)unused;
	guint64 rx,tx;
	gint64 now=g_get_monotonic_time();
	if(wifi_bytes(&rx,&tx)) {
		if(wifi_bytes_at && now>wifi_bytes_at && rx>=wifi_rx_last && tx>=wifi_tx_last) {
			double seconds=(now-wifi_bytes_at)/1e6;
			wifi_rx=(rx-wifi_rx_last)/seconds;
			wifi_tx=(tx-wifi_tx_last)/seconds;
		}
		wifi_rx_last=rx;wifi_tx_last=tx;wifi_bytes_at=now;
	} else {
		wifi_rx=wifi_tx=-1;
		wifi_bytes_at=0;
	}
	if(planet_detail_layer) gtk_widget_queue_draw(planet_detail_layer);
	return G_SOURCE_CONTINUE;
}

static void sync_wifi_traffic(gboolean on) {
	if(on && !wifi_traffic_timer) {
		wifi_bytes_at=0;
		wifi_rx=wifi_tx=-1;
		wifi_traffic(NULL);
		wifi_traffic_timer=g_timeout_add(1000,wifi_traffic,NULL);
	} else if(!on) g_clear_handle_id(&wifi_traffic_timer,g_source_remove);
}

static void sync_wifi_detail(void) {
	if(!planet_detail_layer) return;
	gboolean had_card=wifi_layout.card.w>0;
	if(!planet_detail_allowed()) reset_wifi_target();
	wifi_marker=(struct map_devices_rect){0};
	const char *target=wifi_key?wifi_key:wifi_focus;
	const struct wifi_network *network=NULL;
	if(target) {
		struct map_wifi_scene scene;
		g_autoptr(GArray) avoid=wifi_scene(&scene,FALSE);
		struct map_devices_rect footprint;
		network=wifi_card_network();
		if((wifi_key && !network) || !map_wifi_beacon(&scene,target,&footprint,&wifi_marker)) {
			reset_wifi_target();
			network=NULL;
		} else if(network) {
			struct map_devices_rect boxes[32];
			guint count=map_wifi_avoid(&scene,boxes,G_N_ELEMENTS(boxes));
			g_array_append_vals(avoid,boxes,count);
			struct map_devices_rect r=scene.map.area;
			struct wifi_detail_state state=wifi_card_state();
			if(!wifi_detail_layout(&wifi_layout,(struct profile_rect){r.x+5,r.y+5,r.width-10,r.height-10},
					footprint,avoid,network,&state))
				wifi_confirming=FALSE;
		}
	}
	if(!wifi_key) wifi_layout=(struct wifi_detail_layout){0};
	if(wifi_control!=WIFI_NO_CONTROL && wifi_layout.controls[wifi_control].w<=0) wifi_control=WIFI_NO_CONTROL;
	sync_wifi_traffic(network && network->connected);
	sync_card_layer();
	if(had_card || wifi_layout.card.w>0) sync_pin_layout();
}

static gboolean clear_wifi_detail(void) {
	if(!wifi_key && !wifi_focus) return FALSE;
	reset_wifi_target();
	sync_wifi_detail();
	return TRUE;
}

static gboolean wifi_at(double x,double y,const char **key) {
	if(!map_wifi_visible()) return FALSE;
	struct map_wifi_scene scene;
	g_autoptr(GArray) avoid=wifi_scene(&scene,TRUE);
	return map_wifi_hit(&scene,x,y,key);
}

static void sync_wifi_tick(void);
static void open_wifi_detail(const char *key,gboolean keyboard) {
	g_autofree char *copy=g_strdup(key);
	map_hud_deselect();
	wifi_key=g_steal_pointer(&copy);
	map_wifi_select(wifi_key);
	const struct wifi_network *network=wifi_card_network();
	wifi_seen_error=g_strdup(network?network->error:NULL);
	wifi_control=keyboard?WIFI_CLOSE:WIFI_NO_CONTROL;
	sync_wifi_detail();
	sync_wifi_tick();
}

static enum wifi_control wifi_control_at(double x,double y) {
	if(wifi_layout.card.w<=0) return WIFI_NO_CONTROL;
	enum wifi_control start=wifi_confirming?WIFI_CANCEL:WIFI_CLOSE;
	enum wifi_control end=wifi_confirming?WIFI_REMOVE:WIFI_FORGET;
	for(enum wifi_control n=start;n<=end;n++)
		if(wifi_layout.controls[n].w>0 && profile_contains(wifi_layout.controls[n],4,x,y)) return n;
	return WIFI_NO_CONTROL;
}

static void close_wifi_card(gboolean restore_focus) {
	char *key=restore_focus?g_strdup(wifi_key):NULL;
	reset_wifi_target();
	wifi_focus=key;
	sync_wifi_detail();
	sync_wifi_tick();
}

// A wrong password opens the field with focus; joining closes it.
static void wifi_card_changed(void) {
	const struct wifi_network *n=wifi_card_network();
	if(!n) return;
	if(n->error && g_strcmp0(n->error,wifi_seen_error) && n->needs_password &&
			g_str_has_prefix(n->error,"Wrong password")) {
		wifi_field_open=TRUE;
		wifi_control=WIFI_FIELD;
	}
	g_free(wifi_seen_error);
	wifi_seen_error=g_strdup(n->error);
	if(n->connected && wifi_field_open) {
		wifi_field_open=wifi_reveal=FALSE;
		wipe_password();
		if(wifi_control==WIFI_FIELD || wifi_control==WIFI_SHOW) wifi_control=WIFI_NO_CONTROL;
	}
}

static void wifi_activate(enum wifi_control control,gboolean keyboard) {
	const struct wifi_network *n=wifi_card_network();
	if(!n || !wifi_detail_enabled(&wifi_layout,n,control)) return;
	g_autofree char *key=g_strdup(n->key);
	if(!wifi_password) wifi_password=g_string_sized_new(128);
	switch(control) {
	case WIFI_CLOSE: close_wifi_card(keyboard);return;
	case WIFI_FIELD: wifi_control=WIFI_FIELD;break;
	case WIFI_SHOW: wifi_reveal=!wifi_reveal;break;
	case WIFI_PRIMARY:
		if(wifi_detail_connecting(n)) wifi_cancel(key);
		else if(n->connected) wifi_disconnect(key);
		else if(n->needs_password && (!wifi_field_open || !wifi_password->len)) {
			// The password is asked for in the card.
			if(n->error) wifi_clear_error(key);
			wifi_field_open=TRUE;
			wifi_control=WIFI_FIELD;
		} else {
			const char *password=wifi_field_open && wifi_password->len?wifi_password->str:NULL;
			gboolean psk=n->security==WIFI_WPA_PSK || n->security==WIFI_SAE;
			// A short WPA password is refused locally; keep it to correct.
			gboolean keep=password && psk && strlen(password)<8;
			wifi_connect(key,password);
			if(!keep) wipe_password();
		}
		break;
	case WIFI_PORTAL: wifi_open_portal();break;
	case WIFI_FORGET:
		wifi_confirming=TRUE;
		wifi_control=WIFI_CANCEL;
		break;
	case WIFI_CANCEL:
	case WIFI_REMOVE:
		if(control==WIFI_REMOVE) wifi_forget(key);
		wifi_confirming=FALSE;
		wifi_control=keyboard?WIFI_FORGET:WIFI_NO_CONTROL;
		break;
	default: return;
	}
	sync_wifi_detail();
}

static gboolean wifi_card_click(double x,double y) {
	if(wifi_layout.card.w<=0) return FALSE;
	if(!wifi_confirming && !profile_contains(wifi_layout.card,10,x,y)) return FALSE;
	enum wifi_control control=wifi_control_at(x,y);
	if(!wifi_confirming && wifi_control!=WIFI_NO_CONTROL && control!=WIFI_FIELD) {
		wifi_control=WIFI_NO_CONTROL;
		gtk_widget_queue_draw(planet_detail_layer);
	}
	wifi_activate(control,FALSE);
	return TRUE;
}

static void wifi_paste_done(GObject *source,GAsyncResult *result,gpointer unused) {
	(void)unused;
	g_autofree char *text=gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source),result,NULL);
	if(!text) return;
	if(wifi_key && wifi_field_open && wifi_password) {
		for(const char *p=text;*p;p=g_utf8_next_char(p)) {
			gunichar c=g_utf8_get_char(p);
			if(g_unichar_iscntrl(c)) continue;
			if(g_utf8_strlen(wifi_password->str,-1)>=64) break;
			g_string_append_unichar(wifi_password,c);
		}
		gtk_widget_queue_draw(planet_detail_layer);
	}
	memset(text,0,strlen(text));
}

// Typed text for the focused password field; Tab, Enter and Escape pass.
static gboolean wifi_type(guint key,GdkModifierType mods) {
	const GdkModifierType other=GDK_ALT_MASK|GDK_SUPER_MASK|GDK_META_MASK|GDK_HYPER_MASK;
	if(!wifi_password) wifi_password=g_string_sized_new(128);
	if((mods&GDK_CONTROL_MASK) && !(mods&other) && gdk_keyval_to_lower(key)==GDK_KEY_v) {
		gdk_clipboard_read_text_async(gdk_display_get_clipboard(gdk_display_get_default()),NULL,wifi_paste_done,NULL);
		return TRUE;
	}
	if(mods&(GDK_CONTROL_MASK|other)) return FALSE;
	if(key==GDK_KEY_BackSpace) {
		if(wifi_password->len) {
			const char *prev=g_utf8_find_prev_char(wifi_password->str,wifi_password->str+wifi_password->len);
			gsize cut=prev?(gsize)(prev-wifi_password->str):0;
			memset(wifi_password->str+cut,0,wifi_password->len-cut);
			g_string_truncate(wifi_password,cut);
		}
		gtk_widget_queue_draw(planet_detail_layer);
		return TRUE;
	}
	gunichar c=gdk_keyval_to_unicode(key);
	if(!c || g_unichar_iscntrl(c)) return FALSE;
	if(g_utf8_strlen(wifi_password->str,-1)<64) g_string_append_unichar(wifi_password,c);
	gtk_widget_queue_draw(planet_detail_layer);
	return TRUE;
}

// IM-4 on Home: Tab walks the fleet in number order, then the planets and
// beacons, then leaves the map for the dock; Shift+Tab walks back. A walked
// ship is selected without its Detail.
static gboolean fleet_focus_next(gboolean reverse) {
	gboolean device=planet_focus || wifi_focus;
	gboolean ship=selected_node && *selected_node;
	const char *next=NULL;
	if(!reverse) {
		if(device) return map_focus_next(FALSE);
		if((next=fleet_next(selected_node,FALSE))) {
			select_contact(next,FALSE);
			return TRUE;
		}
		if(ship) map_hud_deselect();
		return map_focus_next(FALSE);
	}
	if(ship) {
		if((next=fleet_next(selected_node,TRUE))) select_contact(next,FALSE);
		else map_hud_deselect();
		return next!=NULL;
	}
	// From a device, or from nothing: back through the devices, then the last ship.
	if(map_focus_next(TRUE)) return TRUE;
	if((next=fleet_next(NULL,TRUE))) select_contact(next,FALSE);
	return next!=NULL;
}

// Tab walks the planets, then the Wi-Fi beacons; Shift+Tab walks back.
static gboolean map_focus_next(gboolean reverse) {
	const char *next=NULL;
	gboolean network=FALSE;
	if(!reverse) {
		if(wifi_focus) {next=map_wifi_next(wifi_focus,FALSE);network=TRUE;}
		else if(!(next=map_devices_next_planet(planet_focus,FALSE))) {next=map_wifi_next(NULL,FALSE);network=TRUE;}
	} else if(planet_focus) next=map_devices_next_planet(planet_focus,TRUE);
	else if((next=map_wifi_next(wifi_focus,TRUE))) network=TRUE;
	else next=map_devices_next_planet(NULL,TRUE);
	char *copy=g_strdup(next);
	g_clear_pointer(&planet_focus,g_free);
	g_clear_pointer(&wifi_focus,g_free);
	if(network) wifi_focus=copy;
	else planet_focus=copy;
	sync_planet_detail();
	sync_wifi_detail();
	return copy!=NULL;
}

static gboolean wifi_card_key(guint key,GdkModifierType mods,gboolean reverse) {
	if(key==GDK_KEY_Tab || key==GDK_KEY_ISO_Left_Tab) {
		if(wifi_layout.card.w<=0) return fleet_focus_next(reverse);
		const struct wifi_network *n=wifi_card_network();
		if(!n) return FALSE;
		static const enum wifi_control card_order[]={WIFI_CLOSE,WIFI_FIELD,WIFI_SHOW,WIFI_PRIMARY,WIFI_PORTAL,WIFI_FORGET};
		static const enum wifi_control confirm_order[]={WIFI_CANCEL,WIFI_REMOVE};
		const enum wifi_control *order=wifi_confirming?confirm_order:card_order;
		guint count=wifi_confirming?G_N_ELEMENTS(confirm_order):G_N_ELEMENTS(card_order);
		enum wifi_control live[G_N_ELEMENTS(card_order)];
		guint n_live=0;
		int at=-1;
		for(guint i=0;i<count;i++) {
			if(!wifi_detail_enabled(&wifi_layout,n,order[i])) continue;
			if(order[i]==wifi_control) at=n_live;
			live[n_live++]=order[i];
		}
		if(!n_live) return TRUE;
		if(at<0) wifi_control=live[reverse?n_live-1:0];
		else wifi_control=live[(at+(reverse?n_live-1:1))%n_live];
		gtk_widget_queue_draw(planet_detail_layer);
		return TRUE;
	}
	if(mods&GDK_SHIFT_MASK) return FALSE;
	if(key==GDK_KEY_Escape) {
		if(wifi_confirming) wifi_activate(WIFI_CANCEL,TRUE);
		else if(wifi_key) close_wifi_card(TRUE);
		else return clear_wifi_detail();
		return TRUE;
	}
	if(key==GDK_KEY_Return || key==GDK_KEY_KP_Enter || key==GDK_KEY_space) {
		if(wifi_layout.card.w>0) {
			// Enter in the password field connects; it never cancels.
			const struct wifi_network *n=wifi_card_network();
			if(wifi_control!=WIFI_FIELD) wifi_activate(wifi_control,TRUE);
			else if(n && !n->connected && !wifi_detail_connecting(n)) wifi_activate(WIFI_PRIMARY,TRUE);
			return TRUE;
		}
		if(wifi_focus) {
			g_autofree char *key_copy=g_strdup(wifi_focus);
			open_wifi_detail(key_copy,TRUE);
			return TRUE;
		}
	}
	return wifi_confirming;
}

static guint wifi_avoid(struct map_drift_area *out,guint max) {
	if(!map_wifi_visible()) return 0;
	struct map_wifi_scene scene;
	g_autoptr(GArray) avoid=wifi_scene(&scene,TRUE);
	struct map_devices_rect rects[WIFI_AVOID_MAX];
	guint n=map_wifi_avoid(&scene,rects,MIN(max,WIFI_AVOID_MAX));
	for(guint i=0;i<n;i++) out[i]=(struct map_drift_area){rects[i].x,rects[i].y,rects[i].width,rects[i].height};
	return n;
}

// Frames run while something moves. A still map wakes only when a band light
// blinks or traffic is due a sample, so an idle Home does not redraw.
static guint wifi_tick,wifi_wake_timer,wifi_fade_timer;
static gint64 wifi_last;

static gboolean wifi_can_move(void) {
	return drift_can_move() && wifi_layer && gtk_widget_get_mapped(wifi_layer);
}

static void close_hidden_wifi_target(void) {
	const char *target=wifi_key?wifi_key:wifi_focus;
	if(target && !map_wifi_target_available(target)) clear_wifi_detail();
}

static void wifi_advance(gint64 now,gint64 limit) {
	gint64 elapsed=wifi_last?now-wifi_last:0;
	wifi_last=now;
	// Do not jump through an interval without frames (occluded, paused).
	if(elapsed<=0 || elapsed>limit) return;
	struct map_wifi_scene scene;
	g_autoptr(GArray) avoid=wifi_scene(&scene,TRUE);
	map_wifi_place(&scene);
	map_wifi_step(elapsed/1e6,&scene);
	close_hidden_wifi_target();
}

static gboolean wifi_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer unused) {
	(void)unused;
	if(!wifi_can_move() || !map_wifi_animating()) {
		wifi_tick=0;
		sync_wifi_tick();
		return G_SOURCE_REMOVE;
	}
	if(!map_hud_animation_frame(clock)) return G_SOURCE_CONTINUE;
	wifi_advance(gdk_frame_clock_get_frame_time(clock),250000);
	gtk_widget_queue_draw(widget);
	return G_SOURCE_CONTINUE;
}

static gboolean wifi_wake(gpointer unused) {
	(void)unused;
	wifi_wake_timer=0;
	if(wifi_can_move()) wifi_advance(g_get_monotonic_time(),2000000);
	sync_wifi_tick();
	return G_SOURCE_REMOVE;
}

static void wifi_changed(void);
static gboolean wifi_fade_done(gpointer unused) {
	(void)unused;
	wifi_fade_timer=0;
	map_wifi_expire();
	wifi_changed();
	return G_SOURCE_REMOVE;
}

static void sync_wifi_tick(void) {
	if(!wifi_layer) return;
	gboolean motion=transit_motion();
	if(!motion) {
		map_wifi_settle();
		close_hidden_wifi_target();
	}
	gboolean can=wifi_can_move();
	g_clear_handle_id(&wifi_wake_timer,g_source_remove);
	if(can && map_wifi_animating()) {
		if(!wifi_tick) wifi_tick=gtk_widget_add_tick_callback(wifi_layer,wifi_frame,NULL,NULL);
	} else {
		if(wifi_tick) {
			gtk_widget_remove_tick_callback(wifi_layer,wifi_tick);
			wifi_tick=0;
		}
		double wake=can?map_wifi_wake():-1;
		if(wake>=0) {
			if(!wifi_last) wifi_last=g_get_monotonic_time();
			wifi_wake_timer=g_timeout_add((guint)ceil(wake*1000),wifi_wake,NULL);
		}
	}
	if(!can) wifi_last=0;
	// Motion Off has no Wi-Fi clock: a timer ends the wait after a scan.
	double left=motion?-1:map_wifi_fade_left();
	if(left<=0) g_clear_handle_id(&wifi_fade_timer,g_source_remove);
	else if(!wifi_fade_timer) wifi_fade_timer=g_timeout_add((guint)ceil(left*1000),wifi_fade_done,NULL);
	gtk_widget_queue_draw(wifi_layer);
}

static void wifi_changed(void) {
	map_wifi_sync(transit_motion());
	wifi_card_changed();
	sync_wifi_detail();
	sync_wifi_tick();
}

typedef GtkWidget MapWifiLayer;
typedef GtkWidgetClass MapWifiLayerClass;
G_DEFINE_TYPE(MapWifiLayer,map_wifi_layer,GTK_TYPE_WIDGET)

static void wifi_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	if(intro_tick || arcade_playing || relay_node || !map_wifi_visible()) return;
	int w=gtk_widget_get_width(widget),h=gtk_widget_get_height(widget);
	if(!map_frame_available(w,h,panel_home_gap())) return;
	double inset;
	struct plane border=border_plane(w,h,&inset);
	struct map_wifi_scene scene;
	g_autoptr(GArray) avoid=wifi_scene(&scene,TRUE);
	map_wifi_place(&scene);
	gboolean motion=transit_motion();
	struct map_devices_ring rings[8];
	guint ring_count=map_wifi_rings(&scene,motion,rings,G_N_ELEMENTS(rings));
	if(ring_count) {
		graphene_rect_t inside=GRAPHENE_RECT_INIT(border.x+inset,border.y+inset,
			MAX(0,border.width-2*inset),MAX(0,border.height-2*inset));
		gtk_snapshot_push_clip(snap,&inside);
		for(guint i=0;i<ring_count;i++)
			sonar_ring(snap,scene.map.mx,scene.map.my,rings[i].radius,rings[i].alpha,MAX(.6,fleet.scale),shell.ok);
		gtk_snapshot_pop(snap);
	}
	struct map_devices_rect parts[2+3*64];
	guint n=map_wifi_parts(&scene,parts,G_N_ELEMENTS(parts));
	graphene_rect_t screen=GRAPHENE_RECT_INIT(0,0,w,h);
	for(guint i=0;i<n;i++) {
		if(parts[i].width<=0 || parts[i].height<=0) continue;
		graphene_rect_t bounds=GRAPHENE_RECT_INIT(parts[i].x,parts[i].y,parts[i].width,parts[i].height),clipped;
		if(!graphene_rect_intersection(&bounds,&screen,&clipped)) continue;
		cairo_t *cr=gtk_snapshot_append_cairo(snap,&clipped);
		plane_outline(cr,border,i==MAP_WIFI_RULER_PART?map_frame_content_inset(0):inset);
		cairo_clip(cr);
		map_wifi_draw_part(cr,&scene,motion,i);
		cairo_destroy(cr);
	}
}

static void wifi_layer_mapped(GtkWidget *widget,gpointer unused) {
	(void)widget;(void)unused;
	sync_wifi_tick();
}

static void map_wifi_layer_class_init(MapWifiLayerClass *c) { GTK_WIDGET_CLASS(c)->snapshot=wifi_snapshot; }
static void map_wifi_layer_init(MapWifiLayer *self) {
	gtk_widget_set_can_target(GTK_WIDGET(self),FALSE);
	gtk_widget_set_hexpand(GTK_WIDGET(self),TRUE);gtk_widget_set_vexpand(GTK_WIDGET(self),TRUE);
	g_signal_connect(self,"map",G_CALLBACK(wifi_layer_mapped),NULL);
	g_signal_connect(self,"unmap",G_CALLBACK(wifi_layer_mapped),NULL);
}

static gboolean route_source_visible(void) {
	double inset,x,y;
	struct plane frame=border_plane(view_w,view_h,&inset);
	return route_endpoint(node_plane(view_w,view_h),frame,inset,selected_node,&x,&y);
}

// Leave the route anchored to the real projected point even offscreen,
// but clip the visible segment and relay glyphs to the Map content.
static void push_route_clip(GtkSnapshot *snap,struct plane frame,double inset) {
	if(notch()!=MAP_TRAY_HIDDEN) {
		cairo_surface_t *surface=cairo_recording_surface_create(CAIRO_CONTENT_ALPHA,NULL);
		cairo_t *cr=cairo_create(surface);
		plane_outline(cr,frame,inset);
		cairo_path_t *outline=cairo_copy_path(cr);
		GskPathBuilder *builder=gsk_path_builder_new();
		gsk_path_builder_add_cairo_path(builder,outline);
		GskPath *path=gsk_path_builder_free_to_path(builder);
		gtk_snapshot_push_fill(snap,path,GSK_FILL_RULE_WINDING);
		gsk_path_unref(path);
		cairo_path_destroy(outline);
		cairo_destroy(cr);
		cairo_surface_destroy(surface);
		return;
	}
	float l=frame.x+.5+inset,r=frame.x+frame.width-.5-inset;
	float t=frame.y+.5+inset,b=frame.y+frame.height-.5-inset;
	float cut=map_frame_cut_at(inset);
	GskPathBuilder *p=gsk_path_builder_new();
	gsk_path_builder_move_to(p,l+cut,t);
	gsk_path_builder_line_to(p,r-cut,t);
	gsk_path_builder_line_to(p,r,t+cut);
	gsk_path_builder_line_to(p,r,b-cut);
	gsk_path_builder_line_to(p,r-cut,b);
	gsk_path_builder_line_to(p,l+cut,b);
	gsk_path_builder_line_to(p,l,b-cut);
	gsk_path_builder_line_to(p,l,t+cut);
	gsk_path_builder_close(p);
	GskPath *path=gsk_path_builder_free_to_path(p);
	gtk_snapshot_push_fill(snap,path,GSK_FILL_RULE_WINDING);
	gsk_path_unref(path);
}

void map_hud_settings_room(int w,int h,int *inset,int *width,int *height) {
	struct map_frame_box frame=map_box(w,h);
	*inset=(int)frame.x+MAP_PANEL_GAP;
	*width=MAX(1,(int)frame.width-2*MAP_PANEL_GAP);
	*height=MAX(1,(int)frame.height-2*MAP_PANEL_GAP);
}

typedef GtkWidget MapRelay;
typedef GtkWidgetClass MapRelayClass;
G_DEFINE_TYPE(MapRelay,map_relay,GTK_TYPE_WIDGET)

static void relay_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	int w=gtk_widget_get_width(widget),h=gtk_widget_get_height(widget);
	if(!map_frame_available(w,h,panel_home_gap()) || !relay_node) return;
	double inset,x,y,hx,hy;
	struct plane frame=border_plane(w,h,&inset),map=node_plane(w,h);
	map_origin_point(&hx,&hy);
	struct route_span span;
	if(route_endpoint(map,frame,inset,relay_node,&x,&y) &&
			route_visible_span(hx,hy,x,y,&span)) {
		push_route_clip(snap,frame,inset);
		map_relay_draw(snap,hx,hy,x,y,span.first,span.last,fleet.hull_scale,&relay_motion);
		gtk_snapshot_pop(snap);
	}
}
static void map_relay_class_init(MapRelayClass *c) { GTK_WIDGET_CLASS(c)->snapshot=relay_snapshot; }
static void map_relay_init(MapRelay *self) {
	gtk_widget_set_can_target(GTK_WIDGET(self),FALSE);
	gtk_widget_set_hexpand(GTK_WIDGET(self),TRUE);gtk_widget_set_vexpand(GTK_WIDGET(self),TRUE);
}

enum { MAP_RETRACT_US=200000 };

typedef GtkWidget MapStage;
typedef GtkWidgetClass MapStageClass;
G_DEFINE_TYPE(MapStage,map_stage,GTK_TYPE_WIDGET)

static void map_stage_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	GtkWidget *child=gtk_widget_get_first_child(widget);
	if(!child || retract_scale<=0) return;
	if(retract_scale>=1) {gtk_widget_snapshot_child(widget,child,snap);return;}
	double x=gtk_widget_get_width(widget)*.5,y=gtk_widget_get_height(widget)*.5;
	graphene_point_t center=GRAPHENE_POINT_INIT(x,y),back=GRAPHENE_POINT_INIT(-x,-y);
	gtk_snapshot_save(snap);
	gtk_snapshot_translate(snap,&center);
	gtk_snapshot_scale(snap,retract_scale,retract_scale);
	gtk_snapshot_translate(snap,&back);
	gtk_widget_snapshot_child(widget,child,snap);
	gtk_snapshot_restore(snap);
}

static void map_stage_dispose(GObject *object) {
	GtkWidget *child=gtk_widget_get_first_child(GTK_WIDGET(object));
	if(child) gtk_widget_unparent(child);
	G_OBJECT_CLASS(map_stage_parent_class)->dispose(object);
}
static void map_stage_class_init(MapStageClass *c) {
	GTK_WIDGET_CLASS(c)->snapshot=map_stage_snapshot;
	G_OBJECT_CLASS(c)->dispose=map_stage_dispose;
	gtk_widget_class_set_layout_manager_type(GTK_WIDGET_CLASS(c),GTK_TYPE_BIN_LAYOUT);
}
static void map_stage_init(MapStage *self) {(void)self;}

static gboolean retract_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer data) {
	(void)widget;(void)data;
	if(!map_hud_animation_frame(clock)) return G_SOURCE_CONTINUE;
	gint64 now=gdk_frame_clock_get_frame_time(clock);
	if(!retract_start) retract_start=now;
	double t=CLAMP((now-retract_start)/(double)MAP_RETRACT_US,0,1);
	retract_scale=1-t*t*(3-2*t);
	gtk_widget_queue_draw(stage_widget);
	if(t<1) return G_SOURCE_CONTINUE;
	void (*finish)(void)=retract_finish;
	retract_tick=0;
	if(finish) finish();
	return G_SOURCE_REMOVE;
}

void map_hud_retract(void (*finish)(void)) {
	if(retract_tick) gtk_widget_remove_tick_callback(wallpaper_clock(),retract_tick);
	retract_start=0;
	retract_scale=1;
	retract_finish=finish;
	retract_tick=gtk_widget_add_tick_callback(wallpaper_clock(),retract_frame,NULL,NULL);
	sync_pin_layout();
}

void map_hud_relay_cancel(void) {
	if(retract_tick) {
		gtk_widget_remove_tick_callback(wallpaper_clock(),retract_tick);
		retract_tick=0;
	}
	if(retract_scale!=1 && stage_widget) gtk_widget_queue_draw(stage_widget);
	retract_start=0;
	retract_scale=1;
	retract_finish=NULL;
	if(relay_tick) gtk_widget_remove_tick_callback(wallpaper_clock(),relay_tick);
	relay_tick=0;
	relay_motion=(struct map_relay_motion){0};
	g_clear_pointer(&relay_node,g_free);
	relay_finish=NULL;
	if(relay_layer) gtk_widget_set_visible(relay_layer,FALSE);
	sync_pin_layout();
	sync_route_motion();
}

static gboolean advance_relay(GtkWidget *widget,GdkFrameClock *clock,gpointer data) {
	(void)widget;(void)data;
	if(relay_motion.phase==RELAY_DONE) {
		void (*finish)(void)=relay_finish;
		relay_tick=0;
		map_hud_relay_cancel();
		if(finish) finish();
		return G_SOURCE_REMOVE;
	}
	if(!map_hud_animation_frame(clock)) return G_SOURCE_CONTINUE;
	map_relay_advance(&relay_motion,gdk_frame_clock_get_frame_time(clock));
	gtk_widget_queue_draw(relay_layer);
	if(relay_motion.phase==RELAY_WAIT) {
		relay_tick=0;
		return G_SOURCE_REMOVE;
	}
	return G_SOURCE_CONTINUE;
}

gboolean map_hud_relay_begin(const char *name,void (*finish)(void)) {
	int w=gtk_widget_get_width(annotations),h=gtk_widget_get_height(annotations);
	if(!map_frame_available(w,h,panel_home_gap())) return FALSE;
	double inset,x,y,hx,hy;
	struct plane frame=border_plane(w,h,&inset);
	map_origin_point(&hx,&hy);
	struct route_span span;
	if(!route_endpoint(node_plane(w,h),frame,inset,name,&x,&y) ||
			!route_visible_span(hx,hy,x,y,&span) || span.last-span.first<25*fleet.hull_scale) return FALSE;
	map_hud_relay_cancel();
	relay_node=g_strdup(name);
	map_hud_finish_effect();
	map_hud_restore_selection(name);
	relay_motion.phase=RELAY_OUT;
	relay_finish=finish;
	gtk_widget_set_visible(relay_layer,TRUE);
	gtk_widget_queue_draw(relay_layer);
	relay_tick=gtk_widget_add_tick_callback(wallpaper_clock(),advance_relay,NULL,NULL);
	return TRUE;
}

void map_hud_relay_ack(void) {
	if(!relay_node) return;
	map_relay_accept(&relay_motion);
	if(!relay_tick && relay_motion.phase==RELAY_IN)
		relay_tick=gtk_widget_add_tick_callback(wallpaper_clock(),advance_relay,NULL,NULL);
}

// Still dashes from Mothership to name. open (0..1) draws the run out from
// Mothership; an erased route also fades.
static void map_route_to(GtkSnapshot *snap,struct plane map,struct plane frame,double inset,
		const char *name,double open,double alpha) {
	double hx,hy,x,y;
	if(open<=0) return;
	map_origin_point(&hx,&hy);
	if (route_endpoint(map,frame,inset,name,&x,&y)) {
		struct route_span span;
		if(route_visible_span(hx,hy,x,y,&span)) {
			graphene_point_t start=GRAPHENE_POINT_INIT(hx,hy);
			double k=fleet.hull_scale,length=(span.last-span.first)*ease3(open);
			if(length<=.5) return;
			graphene_rect_t run=GRAPHENE_RECT_INIT(span.first,-.65*k,length,1.3*k);
			graphene_rect_t tile=GRAPHENE_RECT_INIT(span.first,-.65*k,ROUTE_DASH_PITCH*k,1.3*k);
			graphene_rect_t dash=GRAPHENE_RECT_INIT(span.first,-.65*k,5.5*k,1.3*k);
			GdkRGBA ink=shell_rgba(shell_mix(map_signal(),shell.edge,.3),1);
			ink.alpha=.73*alpha;
			push_route_clip(snap,frame,inset);
			gtk_snapshot_save(snap);gtk_snapshot_translate(snap,&start);
			gtk_snapshot_rotate(snap,atan2(y-hy,x-hx)*180/G_PI);
			gtk_snapshot_push_repeat(snap,&run,&tile);
			gtk_snapshot_append_color(snap,&ink,&dash);
			gtk_snapshot_pop(snap);gtk_snapshot_restore(snap);
			gtk_snapshot_pop(snap);
		}
	}
}

static void map_route(GtkSnapshot *snap,struct plane map,struct plane frame,double inset) {
	gint64 now=fx_now();
	if(unselected_ship && g_strcmp0(unselected_ship,selected_node)!=0) {
		double open=1-fx_progress(unselect_start,now,FX_ROUTE_OUT_US);
		map_route_to(snap,map,frame,inset,unselected_ship,open,open);
	}
	if(selected_node && *selected_node)
		map_route_to(snap,map,frame,inset,selected_node,fx_progress(select_start,now,FX_ROUTE_IN_US),1);
}

static gboolean notice_in_flight(const char *name);

/* The unread compartment shows a count that follows notice_counts. A rise on
 * a focused, visible Home rolls up (240 ms) and flashes (500 ms); from zero
 * the compartment unfolds (180 ms). A notice pulse still flying holds the old
 * count until it arrives. Reading clears at once, and Motion Off sets it. */
static void reconcile_unread(const char *name) {
	unsigned want=notice_count(name);
	struct ship_fx *fx=ship_fx_get(name);
	unsigned shown=fx?fx->count:0;
	if(want==shown) return;
	if(want>shown && transit_motion()) {
		// Plays on the next focused Home, after its pulse lands.
		if(!fx_animate() || notice_in_flight(name)) return;
		fx=ship_fx_for(name);
		gint64 now=MAX(1,fx_now());
		fx->from=shown;
		fx->count=want;
		fx->roll=now;
		if(!shown) fx->unfold=now;
		fx_kick();
		return;
	}
	fx=ship_fx_for(name);
	fx->count=want;
	fx->from=0;
	fx->roll=fx->unfold=0;
	if(annotations) gtk_widget_queue_draw(annotations);
}

static void reconcile_unread_all(void) {
	for(char **n=names;n && *n;n++) if(**n) reconcile_unread(*n);
}

void map_hud_notice_count(const char *node,unsigned count) {
	if (!node) return;
	if(!notice_counts) notice_counts=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
	if(count) g_hash_table_replace(notice_counts,g_strdup(node),GUINT_TO_POINTER(count));
	else {
		g_hash_table_remove(notice_counts,node);
		if(notice_pending) g_hash_table_remove(notice_pending,node);
	}
	clear_intro_labels();
	reconcile_unread(node);
	if(annotations) gtk_widget_queue_draw(annotations);
	if(detail_layer && gtk_widget_get_visible(detail_layer) && g_strcmp0(node,selected_node)==0)
		gtk_widget_queue_draw(detail_layer);
	sync_pin_layout();
}

static void cloak_sync_all(void) {
	if(!cloak_shown) cloak_shown=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
	g_hash_table_remove_all(cloak_shown);
	GHashTableIter it;gpointer key;
	if(silent_nodes) {
		g_hash_table_iter_init(&it,silent_nodes);
		while(g_hash_table_iter_next(&it,&key,NULL)) g_hash_table_add(cloak_shown,g_strdup(key));
	}
}
// Changes made while the Map is closed wait for the next Map open, where a
// command packet carries them from Mothership. The first list at startup,
// or a change while the Map is showing, applies without a packet.
static void queue_cloak_commands(void);
static gboolean notice_frame(GtkWidget *,GdkFrameClock *,gpointer);

// Three short still arcs ahead of the bow, fading outward. A muted Node's
// arcs are struck through. Hidden during the radar, Arcade and relay.
static void draw_comms(cairo_t *cr,const char *name,double x,double y,double bow) {
	int state=comms_nodes?GPOINTER_TO_INT(g_hash_table_lookup(comms_nodes,name)):0;
	if(!state || intro_tick || arcade_playing || relay_node) return;
	gboolean muted=state==2;
	double s=fleet.hull_scale,cy=y-bow+1.5*s;
	cairo_save(cr);
	cairo_new_path(cr);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);
	cairo_set_line_width(cr,1.3*s);
	for(int i=0;i<3;i++) {
		double r=(4+3.6*i)*s,alpha=.9-.2*i;
		signal_ink(cr,0,alpha);
		cairo_arc(cr,x,cy,r,-G_PI*.78,-G_PI*.22);
		cairo_stroke(cr);
	}
	if(muted) {
		double r=(4+3.6*2)*s;
		signal_ink(cr,.55,.85);
		cairo_move_to(cr,x-r*.75,cy-r*.95);
		cairo_line_to(cr,x+r*.75,cy-r*.15);
		cairo_stroke(cr);
	}
	cairo_restore(cr);
}

void map_hud_set_comms(const char *lines) {
	if(!comms_nodes) comms_nodes=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
	if(!music_nodes) music_nodes=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
	g_hash_table_remove_all(comms_nodes);
	g_hash_table_remove_all(music_nodes);
	g_auto(GStrv) rows=g_strsplit(lines?lines:"","\n",-1);
	for(int i=0;rows[i];i++) {
		g_auto(GStrv) f=g_strsplit(rows[i],"\t",3);
		if(g_strv_length(f)!=3 || !*f[0]) continue;
		int comms=(int)g_ascii_strtoll(f[1],NULL,10),music=(int)g_ascii_strtoll(f[2],NULL,10);
		if(comms>=1 && comms<=2) g_hash_table_replace(comms_nodes,g_strdup(f[0]),GINT_TO_POINTER(comms));
		if(music>=1 && music<=2) g_hash_table_replace(music_nodes,g_strdup(f[0]),GINT_TO_POINTER(music));
	}
	if(music_fx) {
		GHashTableIter it;gpointer key;
		g_hash_table_iter_init(&it,music_fx);
		while(g_hash_table_iter_next(&it,&key,NULL))
			if(!g_hash_table_contains(music_nodes,key)) g_hash_table_iter_remove(&it);
	}
	sync_zone_tick();
	sync_pin_layout();
	if(annotations) gtk_widget_queue_draw(annotations);
	if(zone_layer) gtk_widget_queue_draw(zone_layer);
}

static gboolean transit_motion(void);
void map_hud_set_silent(const char *names) {
	if(!silent_nodes) silent_nodes=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
	g_auto(GStrv) list=g_strsplit(names?names:"","\n",-1);
	// The same list is pushed on every view change; only a real change counts,
	// so a pending command is not dropped when the Map opens.
	guint count=0;
	gboolean changed=FALSE;
	for(int i=0;list[i];i++) if(*list[i]) {
		count++;
		changed|=!g_hash_table_contains(silent_nodes,list[i]);
	}
	changed|=count!=g_hash_table_size(silent_nodes);
	if(!changed && cloak_ready) return;
	g_hash_table_remove_all(silent_nodes);
	for(int i=0;list[i];i++) if(*list[i]) g_hash_table_add(silent_nodes,g_strdup(list[i]));
	if(!cloak_ready) {
		cloak_ready=TRUE;
		cloak_sync_all();
	} else if(notice_layer && gtk_widget_get_mapped(notice_layer)) {
		// A change made in the open Map (Node Detail) flies at once.
		if(!transit_motion()) cloak_sync_all();
		else {
			queue_cloak_commands();
			if(!g_queue_is_empty(&notice_transit) && !notice_tick)
				notice_tick=gtk_widget_add_tick_callback(notice_layer,notice_frame,NULL,NULL);
		}
	}
	if(annotations) gtk_widget_queue_draw(annotations);
	if(detail_layer && gtk_widget_get_visible(detail_layer)) gtk_widget_queue_draw(detail_layer);
}

void map_hud_notice_received(const char *node) {
	if(!notice_pending) notice_pending=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
	g_hash_table_add(notice_pending,g_strdup(node));
}

static unsigned notice_count(const char *node) {
	return notice_counts?GPOINTER_TO_UINT(g_hash_table_lookup(notice_counts,node)):0;
}

// Arrival is the last 21% of a packet's phase: a ring at the target, and
// for a command, the hull morph from its painted state to the saved one.
static double cloak_level(const char *name) {
	double shown=cloak_painted(name)?1:0;
	const struct transit *t=g_queue_peek_head(&notice_transit);
	if(!t || t->kind==TRANSIT_NOTICE || !notice_started || notice_phase<TRANSIT_ARRIVAL ||
		g_strcmp0(t->node,name)!=0) return shown;
	double k=(notice_phase-TRANSIT_ARRIVAL)/(1-TRANSIT_ARRIVAL);
	k=k*k*(3-2*k);
	return t->kind==TRANSIT_CLOAK?k:1-k;
}
static gboolean notice_in_flight(const char *name) {
	for(GList *l=notice_transit.head;l;l=l->next) {
		const struct transit *t=l->data;
		if(t->kind!=TRANSIT_NOTICE || g_strcmp0(t->node,name)!=0) continue;
		// A landing pulse has arrived: its count rolls now.
		if(l==notice_transit.head && notice_started && notice_phase>=TRANSIT_ARRIVAL) continue;
		return TRUE;
	}
	return FALSE;
}
// Call after t has left the queue.
static void finish_transit(struct transit *t) {
	if(t->kind!=TRANSIT_NOTICE) {
		cloak_set_shown(t->node,t->kind==TRANSIT_CLOAK);
		if(annotations) gtk_widget_queue_draw(annotations);
	}
	g_autofree char *notice=t->kind==TRANSIT_NOTICE?g_strdup(t->node):NULL;
	transit_free(t);
	if(notice) reconcile_unread(notice);
}
static void end_notice_transit(void) {
	if(notice_tick) gtk_widget_remove_tick_callback(notice_layer,notice_tick);
	notice_tick=0;notice_started=0;notice_phase=0;
	// An interrupted command still lands: the ship shows its saved state.
	struct transit *t;
	while((t=g_queue_pop_head(&notice_transit))) finish_transit(t);
	if(notice_layer) gtk_widget_queue_draw(notice_layer);
}

static gboolean notice_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer unused) {
	(void)unused;
	if(intro_tick) return G_SOURCE_CONTINUE;
	if(!map_hud_animation_frame(clock)) return G_SOURCE_CONTINUE;
	gint64 now=gdk_frame_clock_get_frame_time(clock);
	while (!g_queue_is_empty(&notice_transit)) {
		const struct transit *t=g_queue_peek_head(&notice_transit);
		double inset,x,y,hx,hy;
		struct plane frame=border_plane(view_w,view_h,&inset);
		map_origin_point(&hx,&hy);
		// A packet needs both ends in view; otherwise it lands at once.
		if ((t->kind!=TRANSIT_NOTICE || notice_count(t->node)) &&
			route_endpoint(node_plane(view_w,view_h),frame,inset,t->node,&x,&y) &&
			content_contains(frame,inset+3,hx,hy) && hypot(x-hx,y-hy)>35) {
			if(!notice_started) notice_started=now;
			notice_phase=(now-notice_started)/700000.;
			if(notice_phase<1) {
				if(t->kind!=TRANSIT_NOTICE && notice_phase>=TRANSIT_ARRIVAL && annotations)
					gtk_widget_queue_draw(annotations);
				// The count rolls as the notice pulse lands.
				if(t->kind==TRANSIT_NOTICE && notice_phase>=TRANSIT_ARRIVAL) reconcile_unread(t->node);
				break;
			}
		}
		notice_phase=0;notice_started=0;
		struct transit *done=g_queue_pop_head(&notice_transit);
		gboolean command=done->kind!=TRANSIT_NOTICE;
		finish_transit(done);
		if(command) queue_cloak_commands();
	}
	gtk_widget_queue_draw(widget);
	if(!g_queue_is_empty(&notice_transit)) return G_SOURCE_CONTINUE;
	notice_tick=0;return G_SOURCE_REMOVE;
}

static void push_transit(const char *node,enum transit_kind kind) {
	struct transit *t=g_new(struct transit,1);
	*t=(struct transit){g_strdup(node),kind};
	g_queue_push_tail(&notice_transit,t);
}
static gboolean command_queued(const char *node) {
	for(GList *l=notice_transit.head;l;l=l->next) {
		const struct transit *t=l->data;
		if(t->kind!=TRANSIT_NOTICE && g_str_equal(t->node,node)) return TRUE;
	}
	return FALSE;
}
// Send a command to each Map ship whose painted state differs from its saved
// state and has none in flight. A command that lands stale is followed by
// another, so the ship always ends on the saved state.
static void queue_cloak_commands(void) {
	for(char **n=names;n&&*n;++n)
		if(**n && silent_target(*n)!=cloak_painted(*n) && !command_queued(*n))
			push_transit(*n,silent_target(*n)?TRANSIT_CLOAK:TRANSIT_DECLOAK);
}
static int transit_animation=MAP_ANIMATION_OFF;
void map_hud_motion(int animation) {
	if (transit_animation==animation) return;
	transit_animation=animation;
	if (animation==MAP_ANIMATION_OFF && showing_map) {
		map_hud_finish_effect();
		end_notice_transit();
	}
	fx_sync();
	reconcile_unread_all();
	sync_drift_motion();
}
static gboolean transit_motion(void) {
	gboolean gtk_motion=TRUE;
	if(notice_layer) g_object_get(gtk_widget_get_settings(notice_layer),"gtk-enable-animations",&gtk_motion,NULL);
	return transit_animation!=MAP_ANIMATION_OFF && gtk_motion;
}
static void start_notice_transit(int animation) {
	end_notice_transit();
	transit_animation=animation;
	if(!notice_layer) return;
	gboolean motion=transit_motion();
	// Mothership sends queued Silent running changes before notices return.
	if(motion) queue_cloak_commands();
	// Without motion, and for Nodes not on the Map, show the saved state now.
	if(!motion) cloak_sync_all();
	else {
		GHashTableIter it;gpointer key;
		GPtrArray *stale=g_ptr_array_new_with_free_func(g_free);
		GHashTable *sets[]={silent_nodes,cloak_shown};
		for(int i=0;i<2;i++) if(sets[i]) {
			g_hash_table_iter_init(&it,sets[i]);
			while(g_hash_table_iter_next(&it,&key,NULL))
				if(!names || !g_strv_contains((const char *const *)names,key)) g_ptr_array_add(stale,g_strdup(key));
		}
		for(guint i=0;i<stale->len;i++) cloak_set_shown(g_ptr_array_index(stale,i),silent_target(g_ptr_array_index(stale,i)));
		g_ptr_array_unref(stale);
	}
	if(!notice_pending) notice_pending=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
	if(motion) {
		for(char **n=names;n&&*n;++n)
			if(notice_count(*n) && g_hash_table_contains(notice_pending,*n))
				push_transit(*n,TRANSIT_NOTICE);
	}
	g_hash_table_remove_all(notice_pending);
	if(!g_queue_is_empty(&notice_transit))
		notice_tick=gtk_widget_add_tick_callback(notice_layer,notice_frame,NULL,NULL);
}

typedef GtkWidget MapNotice;
typedef GtkWidgetClass MapNoticeClass;
G_DEFINE_TYPE(MapNotice,map_notice_layer,GTK_TYPE_WIDGET)
static void command_snapshot(GtkWidget *widget,GtkSnapshot *snap,const struct transit *t);
static void notice_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	const struct transit *t=g_queue_peek_head(&notice_transit);
	if(!t||!notice_started||intro_tick) return;
	if(t->kind!=TRANSIT_NOTICE) {command_snapshot(widget,snap,t);return;}
	const char *node=t->node;
	int w=gtk_widget_get_width(widget),h=gtk_widget_get_height(widget);
	double inset,x,y,hx,hy;
	struct plane frame=border_plane(w,h,&inset);
	map_origin_point(&hx,&hy);
	struct route_span span;
	if(!route_endpoint(node_plane(w,h),frame,inset,node,&x,&y) ||
		!route_visible_span(hx,hy,x,y,&span)) return;
	double dist=hypot(x-hx,y-hy),dx=(x-hx)/dist,dy=(y-hy)/dist;
	double run=MAX(0,span.last-span.first),s=fleet.hull_scale;
	double travel=MIN(notice_phase/.79,1);
	double head=span.last-travel*run;
	double tail=MIN(span.last,head+MIN(76*s,run*.55));
	graphene_rect_t area=GRAPHENE_RECT_INIT(
		MIN(hx+dx*head,hx+dx*tail)-16*s,MIN(hy+dy*head,hy+dy*tail)-16*s,
		fabs(dx*(tail-head))+32*s,fabs(dy*(tail-head))+32*s);
	double hull=FLEET_MOTHERSHIP_REACH*s;
	double radius=hull+16*s;
	if(notice_phase>=TRANSIT_ARRIVAL) area=GRAPHENE_RECT_INIT(hx-radius,hy-radius,2*radius,2*radius);
	push_route_clip(snap,frame,inset);
	cairo_t *cr=gtk_snapshot_append_cairo(snap,&area);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);
	cairo_set_line_width(cr,1.7*s);
	if(notice_phase<.79) {
		double prev_x=0,prev_y=0;
		for(int i=0;i<=24;i++) {
			double t=i/24.,d=head+(tail-head)*t;
			double curve=(7+4*sin(t*15.3)*sin(t*G_PI))*s;
			double px=hx+dx*d-dy*curve,py=hy+dy*d+dx*curve;
			if(i) {
				signal_ink(cr,0,.93*(1-t)*MIN(1,travel*10));
				cairo_move_to(cr,prev_x,prev_y);cairo_line_to(cr,px,py);cairo_stroke(cr);
			} else if(tail-head>1) {
				signal_ink(cr,.55,MIN(1,travel*10));
				cairo_arc(cr,px,py,2.3*s,0,2*G_PI);cairo_fill(cr);
			}
			prev_x=px;prev_y=py;
		}
	} else {
		double flash=(notice_phase-.79)/.21;
		signal_ink(cr,0,.85*(1-flash));
		cairo_arc(cr,hx,hy,hull+(3+10*flash)*s,0,2*G_PI);cairo_stroke(cr);
	}
	cairo_destroy(cr);gtk_snapshot_pop(snap);
}
// A Mothership command is a straight steel-cyan signal with a bright head,
// unlike the bent solid-cyan notice tail flying home. On arrival a ring closes on the
// ship while its hull morphs.
static void command_snapshot(GtkWidget *widget,GtkSnapshot *snap,const struct transit *t) {
	int w=gtk_widget_get_width(widget),h=gtk_widget_get_height(widget);
	double inset,x,y,hx,hy,sx,sy;
	struct plane frame=border_plane(w,h,&inset);
	map_origin_point(&hx,&hy);
	struct route_span span;
	if(!route_endpoint(node_plane(w,h),frame,inset,t->node,&x,&y) ||
		!route_visible_span(hx,hy,x,y,&span) ||
		!marker(node_plane(w,h),t->node,&sx,&sy)) return;

	double dist=hypot(x-hx,y-hy),dx=(x-hx)/dist,dy=(y-hy)/dist;
	double run=MAX(0,span.last-span.first),s=fleet.hull_scale;
	double travel=MIN(notice_phase/TRANSIT_ARRIVAL,1);
	travel=1-(1-travel)*(1-travel);
	double head=span.first+travel*run;
	double tail=MAX(span.first,head-MIN(64*s,run*.5));
	graphene_rect_t area=GRAPHENE_RECT_INIT(
		MIN(hx+dx*head,hx+dx*tail)-12*s,MIN(hy+dy*head,hy+dy*tail)-12*s,
		fabs(dx*(head-tail))+24*s,fabs(dy*(head-tail))+24*s);
	double hull=painted_marker_radius(t->node),radius=hull+15*s;
	if(notice_phase>=TRANSIT_ARRIVAL) area=GRAPHENE_RECT_INIT(sx-radius,sy-radius,2*radius,2*radius);
	push_route_clip(snap,frame,inset);
	cairo_t *cr=gtk_snapshot_append_cairo(snap,&area);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);
	if(notice_phase<TRANSIT_ARRIVAL) {
		cairo_pattern_t *fade=cairo_pattern_create_linear(hx+dx*tail,hy+dy*tail,hx+dx*head,hy+dy*head);
		signal_stop(fade,0,0,0);
		signal_stop(fade,1,0,.9);
		cairo_set_source(cr,fade);
		cairo_set_line_width(cr,1.6*s);
		cairo_move_to(cr,hx+dx*tail,hy+dy*tail);cairo_line_to(cr,hx+dx*head,hy+dy*head);
		cairo_stroke(cr);
		cairo_pattern_destroy(fade);
		// A small chevron points the signal at the ship.
		double px=hx+dx*head,py=hy+dy*head;
		signal_ink(cr,.55,MIN(1,travel*8));
		cairo_set_line_width(cr,1.4*s);
		cairo_move_to(cr,px-dx*5*s-dy*3.5*s,py-dy*5*s+dx*3.5*s);
		cairo_line_to(cr,px,py);
		cairo_line_to(cr,px-dx*5*s+dy*3.5*s,py-dy*5*s-dx*3.5*s);
		cairo_stroke(cr);
	} else {
		paint_closing_ring(cr,sx,sy,hull,(notice_phase-TRANSIT_ARRIVAL)/(1-TRANSIT_ARRIVAL));
	}
	cairo_destroy(cr);gtk_snapshot_pop(snap);
}
static void notice_layer_unmap(GtkWidget *widget,gpointer data) {
	(void)widget;(void)data;end_notice_transit();
}
static void map_notice_layer_class_init(MapNoticeClass *c) {GTK_WIDGET_CLASS(c)->snapshot=notice_snapshot;}
static void map_notice_layer_init(MapNotice *self) {
	gtk_widget_set_can_target(GTK_WIDGET(self),FALSE);
	g_signal_connect(self,"unmap",G_CALLBACK(notice_layer_unmap),NULL);
}

typedef GtkWidget MapRoute;
typedef GtkWidgetClass MapRouteClass;
G_DEFINE_TYPE(MapRoute,map_route_layer,GTK_TYPE_WIDGET)

static void route_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	int w=gtk_widget_get_width(widget),h=gtk_widget_get_height(widget);
	if((!selected_node && !unselected_ship && !handoff_start) || !map_frame_available(w,h,panel_home_gap())) return;
	double inset;
	struct plane frame=border_plane(w,h,&inset);
	map_route(snap,node_plane(w,h),frame,inset);
	double ax,ay,bx,by;
	if(!handoff_start || !fx_animate() || !handoff_anchor(handoff_from,&ax,&ay) ||
			!handoff_anchor(handoff_to,&bx,&by)) return;
	double t=fx_progress(handoff_start,fx_now(),HANDOFF_DURATION_US);
	if(t>=1) return;
	double dx=bx-ax,dy=by-ay,length=hypot(dx,dy);
	if(length<1) return;
	double sx=ax+dx*t,sy=ay+dy*t,tail=MIN(.12,t);
	graphene_rect_t area=GRAPHENE_RECT_INIT(MIN(ax,bx)-6,MIN(ay,by)-6,fabs(dx)+12,fabs(dy)+12);
	push_route_clip(snap,frame,inset);
	cairo_t *cr=gtk_snapshot_append_cairo(snap,&area);
	double width=MAX(1.,fleet.hull_scale),alpha=MIN(1.,(1.-t)*10.);
	signal_ink(cr,.4,alpha);
	cairo_set_line_width(cr,2*width);
	cairo_move_to(cr,sx-dx*tail,sy-dy*tail);
	cairo_line_to(cr,sx,sy);
	cairo_stroke(cr);
	cairo_arc(cr,sx,sy,3*width,0,2*G_PI);
	cairo_fill(cr);
	cairo_destroy(cr);
	gtk_snapshot_pop(snap);
}
static void map_route_layer_class_init(MapRouteClass *c) { GTK_WIDGET_CLASS(c)->snapshot=route_snapshot; }
static void route_layer_mapped(GtkWidget *widget,gpointer unused) {
	(void)widget;(void)unused;
	sync_route_motion();
}

static void route_layer_unmapped(GtkWidget *widget,gpointer unused) {
	(void)widget;(void)unused;
	map_hud_pause_route();
}

static void map_route_layer_init(MapRoute *self) {
	gtk_widget_set_can_target(GTK_WIDGET(self),FALSE);
	gtk_widget_set_hexpand(GTK_WIDGET(self),TRUE);gtk_widget_set_vexpand(GTK_WIDGET(self),TRUE);
	g_signal_connect(self,"map",G_CALLBACK(route_layer_mapped),NULL);
	g_signal_connect(self,"unmap",G_CALLBACK(route_layer_unmapped),NULL);
}

/* Music (see the Show ship status flow; option B of the Music spectrum
 * preview). A 13-bar spectrum fan behind the stern turns with the hull: the
 * middle bar is the lowest band and the outer bars the highest, spread ±60°.
 * An engine plume follows the track's sub-bass and flashes on each kick, and
 * each kick sends one thin circular wave out. There is no zone tint, dashed
 * edge, echo or tick halo. Levels come from a live monitor of the Node's
 * music stream (music_bass_native.go); without one the beat is procedural.
 * It never covers the Node's own tag. */
#define ZONE_WAVE_S .85
#define ZONE_BANDS 16
#define ZONE_WAVES 6
#define MUSIC_FAN_BARS 13
#define MUSIC_FAN_SPREAD 1.05
// Owner-approved intensity (2026-11-28): the preview's maximum.
#define MUSIC_GAIN 1.6
static const double zone_still_bands[ZONE_BANDS]={.86,.92,.8,.7,.6,.55,.62,.66,.56,.5,.46,.42,.46,.4,.32,.25};

struct music_fx {
	double sub,kick,bands[ZONE_BANDS]; // latest live levels; kick waits for a frame
	gint64 heard;                      // monotonic time of the last live levels
	double beat_t;                     // procedural beat clock of the previous frame
	double sub_env,flash,disp[ZONE_BANDS];
	double drive,surge,boost;          // roaming speed from the bass and kicks
	struct { double age,k; } waves[ZONE_WAVES];
	int wave_count;
};
static gint64 zone_last;

// A Node playing music cruises faster with its bass; muted or silent does not.
static double music_boost(const char *name) {
	if(!music_fx || !music_nodes || GPOINTER_TO_INT(g_hash_table_lookup(music_nodes,name))!=1) return 1;
	struct music_fx *fx=g_hash_table_lookup(music_fx,name);
	return fx?MAX(1,fx->boost):1;
}

static struct music_fx *music_fx_for(const char *name) {
	if(!music_fx) music_fx=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
	struct music_fx *fx=g_hash_table_lookup(music_fx,name);
	if(!fx) {
		fx=g_new0(struct music_fx,1);
		g_hash_table_insert(music_fx,g_strdup(name),fx);
	}
	return fx;
}

void map_hud_music_levels(const char *name,double sub,double kick,const double *bands) {
	if(!name || !*name) return;
	struct music_fx *fx=music_fx_for(name);
	fx->sub=sub;
	fx->kick=MAX(fx->kick,kick);
	memcpy(fx->bands,bands,sizeof fx->bands);
	fx->heard=g_get_monotonic_time();
}

// Each Node gets its own tempo and phase so two zones never pulse as one.
static double zone_beat(const char *name,double *t) {
	guint h=g_str_hash(name);
	double beat=60./(104+h%17);
	*t=zone_time+(h%1000)/1000.*beat;
	return beat;
}

static double zone_band(double t,double beat,int i) {
	double kick=exp(-fmod(t,beat)/beat*5);
	double snare=exp(-fmod(t+beat/2,beat)/beat*7)*(((long)floor(t/beat))%2?1:.35);
	double hat=exp(-fmod(t,beat/4)/(beat/4)*9),mel=6+4*sin(t*.9);
	double v=.1+.08*(1-i/15.)+.78*kick*exp(-i/2.2)+.5*snare*exp(-pow((i-7)/3.,2))+
		.55*hat*exp(-pow((i-13)/2.2,2))+.45*exp(-pow((i-mel)/1.6,2))*(.7+.3*sin(t*6.1));
	return CLAMP(v,0,1);
}

// Advance one playing Node's envelopes by dt seconds.
static void music_fx_step(const char *name,struct music_fx *fx,double dt) {
	double sub,kick=0,bands[ZONE_BANDS];
	if(fx->heard && g_get_monotonic_time()-fx->heard<300000) {
		sub=fx->sub;
		kick=fx->kick;
		memcpy(bands,fx->bands,sizeof bands);
	} else {
		double t,beat=zone_beat(name,&t);
		if(fx->beat_t>0 && floor(t/beat)>floor(fx->beat_t/beat))
			kick=((long)floor(t/beat))%4==0?1:.75;
		fx->beat_t=t;
		for(int i=0;i<ZONE_BANDS;i++) bands[i]=zone_band(t,beat,i);
		sub=(bands[0]+bands[1]+bands[2])/3;
	}
	fx->kick=0;
	sub=MIN(1,sub*MUSIC_GAIN);
	// Plume: fast attack, about 120 ms release.
	fx->sub_env=sub>fx->sub_env?fx->sub_env+(sub-fx->sub_env)*.7:MAX(sub,fx->sub_env-dt/.12*.5);
	if(kick>0) {
		double k=CLAMP(kick*MUSIC_GAIN,.3,1);
		fx->flash=MAX(fx->flash,k);
		if(fx->wave_count==ZONE_WAVES) {
			memmove(fx->waves,fx->waves+1,sizeof fx->waves[0]*(ZONE_WAVES-1));
			fx->wave_count--;
		}
		fx->waves[fx->wave_count].age=0;
		fx->waves[fx->wave_count++].k=k;
	}
	fx->flash*=exp(-dt*10);
	// Cruise speed: the bass level (fast up, about 0.6 s down) plus a surge on
	// each kick that fades in about 0.35 s, up to three times the cruise.
	fx->drive=sub>fx->drive?fx->drive+(sub-fx->drive)*.5:MAX(sub,fx->drive-dt/.6);
	if(kick>0) fx->surge=MAX(fx->surge,MIN(1,kick*MUSIC_GAIN));
	fx->surge*=exp(-dt/.35);
	fx->boost=MIN(3,1+1.3*fx->drive+.9*fx->surge);
	int kept=0;
	for(int i=0;i<fx->wave_count;i++) {
		fx->waves[i].age+=dt/ZONE_WAVE_S;
		if(fx->waves[i].age<1) fx->waves[kept++]=fx->waves[i];
	}
	fx->wave_count=kept;
	// Fan bars: fast up, slow fall.
	for(int i=0;i<ZONE_BANDS;i++) {
		double v=MIN(1,bands[i]*MUSIC_GAIN);
		fx->disp[i]=v>fx->disp[i]?fx->disp[i]+(v-fx->disp[i])*.6:MAX(v,fx->disp[i]-dt*1.6);
	}
}

// One thin kick wave from near the hull out to 0.9 of the zone radius.
static void zone_wave(cairo_t *cr,double x,double y,double hull,double age,double k) {
	double from=.55*hull,to=.9*ZONE_RADIUS*fleet.hull_scale;
	double r=from+MAX(0,to-from)*ease3(age)*(.55+.45*k);
	double alpha=k*MIN(1,age/.08)*pow(1-age,1.4)*.9;
	if(alpha<=.005) return;
	cairo_new_path(cr);
	cairo_arc(cr,x,y,r,0,2*G_PI);
	if(age<.25) signal_ink(cr,.3,alpha);
	else signal_ink(cr,0,alpha);
	cairo_set_line_width(cr,MAX(.7,(.8+1.8*k)*(1-age))*music_fan_scale());
	cairo_stroke(cr);
}

// Tapered plume behind the Node's single engine, under the hull.
static void draw_plume(cairo_t *cr,double x,double y,double heading,double length,double flash) {
	const double stern=FLEET_NODE_STERN;
	cairo_save(cr);
	cairo_translate(cr,x,y);
	cairo_rotate(cr,heading);
	cairo_scale(cr,node_hull_scale(),node_hull_scale());
	cairo_pattern_t *fade=cairo_pattern_create_linear(0,stern,0,stern+length);
	signal_stop(fade,0,0,.85);
	signal_stop(fade,1,0,0);
	cairo_new_path(cr);
	cairo_move_to(cr,-1.9,stern);cairo_line_to(cr,1.9,stern);
	cairo_line_to(cr,1,stern+length*.55);cairo_line_to(cr,0,stern+length);
	cairo_line_to(cr,-1,stern+length*.55);cairo_close_path(cr);
	cairo_set_source(cr,fade);
	cairo_fill(cr);
	cairo_pattern_destroy(fade);
	if(flash>.05) {
		cairo_move_to(cr,-.9,stern);cairo_line_to(cr,.9,stern);
		cairo_line_to(cr,0,stern+length*.6*flash);cairo_close_path(cr);
		signal_ink(cr,.55,.95*flash);
		cairo_fill(cr);
	}
	cairo_restore(cr);
}

// A muted Node shows no fan and no plume: one short strike across the stern.
static void draw_muted_stern(cairo_t *cr,double x,double y,double heading,double stern) {
	double s=fleet.hull_scale;
	cairo_save(cr);
	cairo_translate(cr,x,y);
	cairo_rotate(cr,heading);
	cairo_new_path(cr);
	cairo_move_to(cr,-5*s,stern+6*s);
	cairo_line_to(cr,5*s,stern+1*s);
	signal_ink(cr,.55,.85);
	cairo_set_line_width(cr,1.6*s);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);
	cairo_stroke(cr);
	cairo_restore(cr);
}

// A band at f (0 lows .. 1 highs), eased between the 16 envelopes.
static double fan_band(const double *bands,double f) {
	double x=CLAMP(f,0,1)*(ZONE_BANDS-1),u;
	int i=(int)floor(x);
	u=x-i;
	double v0=bands[i],v1=bands[MIN(ZONE_BANDS-1,i+1)];
	return v0+(v1-v0)*(.5-.5*cos(u*G_PI));
}

static void draw_fan(cairo_t *cr,double x,double y,double heading,double hull,const double *bands) {
	double s=music_fan_scale(),r0=.62*hull;
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_BUTT);
	for(int i=0;i<MUSIC_FAN_BARS;i++) {
		double u=i/(double)(MUSIC_FAN_BARS-1)*2-1,f=fabs(u),v=fan_band(bands,f);
		// The bow points along heading from up, so the stern is straight down.
		double a=heading+G_PI/2+u*MUSIC_FAN_SPREAD,len=(2+15*v)*s,ca=cos(a),sa=sin(a);
		cairo_new_path(cr);
		cairo_move_to(cr,x+ca*r0,y+sa*r0);
		cairo_line_to(cr,x+ca*(r0+len),y+sa*(r0+len));
		if(v>.75) signal_ink(cr,.3,.35+.55*v);
		else signal_ink(cr,0,.35+.55*v);
		cairo_set_line_width(cr,(2.2-.8*f)*s);
		cairo_stroke(cr);
	}
}

static void draw_zone(cairo_t *cr,const char *name,double x,double y,double heading) {
	int state=GPOINTER_TO_INT(g_hash_table_lookup(music_nodes,name));
	struct music_fx *fx=music_fx?g_hash_table_lookup(music_fx,name):NULL;
	gboolean muted=state==2,moving=!muted && zone_tick && fx;
	gboolean hull_art=!custom_marker(name);
	double hull=music_hull_reach(name);
	if(muted) {
		if(hull_art) draw_muted_stern(cr,x,y,heading,FLEET_NODE_STERN*node_hull_scale());
		return;
	}
	if(moving) for(int i=0;i<fx->wave_count;i++) zone_wave(cr,x,y,hull,fx->waves[i].age,fx->waves[i].k);
	double engine=drift_started?map_drift_engine_level():map_ship_mode==MAP_SHIPS_DOCKED?0:1;
	if(engine>0 && hull_art)
		draw_plume(cr,x,y,heading,(moving?3+15*fx->sub_env+4*fx->flash:7)*engine,
			moving?fx->flash*engine:0);
	draw_fan(cr,x,y,heading,hull,moving?fx->disp:zone_still_bands);
}

typedef GtkWidget MapZone;
typedef GtkWidgetClass MapZoneClass;
G_DEFINE_TYPE(MapZone,map_zone,GTK_TYPE_WIDGET)

static void zone_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	if(!music_nodes || !g_hash_table_size(music_nodes) || intro_tick || arcade_playing || relay_node) return;
	int w=gtk_widget_get_width(widget),h=gtk_widget_get_height(widget);
	if(!map_frame_available(w,h,panel_home_gap())) return;
	double inset;
	struct plane plane=node_plane(w,h),border=border_plane(w,h,&inset);
	graphene_rect_t screen=GRAPHENE_RECT_INIT(0,0,w,h);
	for(char **n=names;n&&*n;++n) {
		double x,y;
		if(!**n || !g_hash_table_contains(music_nodes,*n) || !marker(plane,*n,&x,&y)) continue;

		double R=music_reach(*n)+2;
		graphene_rect_t bounds=GRAPHENE_RECT_INIT(x-R,y-R,2*R,2*R),clipped;
		if(!graphene_rect_intersection(&bounds,&screen,&clipped)) continue;
		cairo_t *cr=gtk_snapshot_append_cairo(snap,&clipped);
		plane_outline(cr,border,inset);
		cairo_clip(cr);
		// Keep 3 px clear around the Node's own tag.
		const struct map_label *label=map_label_for(*n);
		double reach=annotation_reach(*n),pad=3;
		graphene_rect_t clear=label_box(label,x,y,reach,pad);
		cairo_rectangle(cr,x-R,y-R,2*R,2*R);
		cairo_rectangle(cr,clear.origin.x,clear.origin.y,clear.size.width,clear.size.height);
		cairo_set_fill_rule(cr,CAIRO_FILL_RULE_EVEN_ODD);
		cairo_clip(cr);
		cairo_set_fill_rule(cr,CAIRO_FILL_RULE_WINDING);
		// A custom SVG keeps its upright artwork, so its fan does too.
		draw_zone(cr,*n,x,y,custom_marker(*n)?0:ship_heading(*n));
		cairo_destroy(cr);
	}
}

static gboolean zone_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer unused) {
	(void)unused;
	if(!map_hud_animation_frame(clock)) return G_SOURCE_CONTINUE;
	gint64 now=gdk_frame_clock_get_frame_time(clock);
	double dt=zone_last?(now-zone_last)/1e6:0;
	zone_last=now;
	zone_time=now/1e6;
	if(dt>0 && dt<.25 && music_nodes) {
		GHashTableIter it;gpointer key,value;
		g_hash_table_iter_init(&it,music_nodes);
		while(g_hash_table_iter_next(&it,&key,&value))
			if(GPOINTER_TO_INT(value)==1) music_fx_step(key,music_fx_for(key),dt);
	}
	gtk_widget_queue_draw(widget);
	return G_SOURCE_CONTINUE;
}

// The zone moves only while a music Node is playing, the Map is shown with
// motion, and the route may move (focus loss pauses both).
static void sync_zone_tick(void) {
	gboolean playing=FALSE;
	if(music_nodes) {
		GHashTableIter it;gpointer value;
		g_hash_table_iter_init(&it,music_nodes);
		while(g_hash_table_iter_next(&it,NULL,&value)) playing|=GPOINTER_TO_INT(value)==1;
	}
	gboolean want=playing && route_allowed && zone_layer && gtk_widget_get_mapped(zone_layer) && transit_motion();
	if(want && !zone_tick) zone_tick=gtk_widget_add_tick_callback(zone_layer,zone_frame,NULL,NULL);
	else if(!want && zone_tick) {
		gtk_widget_remove_tick_callback(zone_layer,zone_tick);
		zone_tick=0;
		zone_last=0;
		if(zone_layer) gtk_widget_queue_draw(zone_layer);
	}
}

static void zone_layer_mapped(GtkWidget *widget,gpointer unused) {
	(void)widget;(void)unused;
	sync_zone_tick();
}

static void map_zone_class_init(MapZoneClass *c) { GTK_WIDGET_CLASS(c)->snapshot=zone_snapshot; }
static void map_zone_init(MapZone *self) {
	gtk_widget_set_can_target(GTK_WIDGET(self),FALSE);
	gtk_widget_set_hexpand(GTK_WIDGET(self),TRUE);gtk_widget_set_vexpand(GTK_WIDGET(self),TRUE);
	g_signal_connect(self,"map",G_CALLBACK(zone_layer_mapped),NULL);
	g_signal_connect(self,"unmap",G_CALLBACK(zone_layer_mapped),NULL);
}

typedef GtkWidget MapOrigin;
typedef GtkWidgetClass MapOriginClass;
G_DEFINE_TYPE(MapOrigin,map_origin,GTK_TYPE_WIDGET)

static void origin_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	int w=gtk_widget_get_width(widget),h=gtk_widget_get_height(widget);
	if(!map_frame_available(w,h,panel_home_gap())) return;
	double hx,hy,inset;
	struct plane frame=border_plane(w,h,&inset);
	map_origin_point(&hx,&hy);
	if(!content_contains(frame,inset,hx,hy)) return;
	double half=FLEET_MOTHERSHIP_REACH*fleet.hull_scale;
	const struct map_label *label=mothership_tag();
	graphene_rect_t tag=label_box(label,hx,hy,half,2);
	// Room for the focus outline and the longest thrust cone behind the stern.
	double ring=MAX(half*FLEET_FOCUS_SCALE,(16+10)*FLEET_MOTHERSHIP_SIZE*fleet.hull_scale)+2;
	double left=hx-ring,top=MIN(hy-ring,tag.origin.y);
	double right=MAX(hx+ring,tag.origin.x+tag.size.width);
	double bottom=MAX(hy+ring,tag.origin.y+tag.size.height);
	graphene_rect_t bounds=GRAPHENE_RECT_INIT(left,top,right-left,bottom-top);
	gboolean selected=selected_node && !*selected_node;
	double scale=fleet.hull_scale*FLEET_MOTHERSHIP_SIZE,heading=ship_heading(""),thrust=ship_thrust("");
	double density=widget_density(widget),plating_half;
	cairo_t *cr;
	if(content_holds(frame,inset,&bounds) &&
			hull_plating_texture(TRUE,scale*density*HULL_PLATING_SUPERSAMPLE,&plating_half)) {
		// draw_fleet_ship_as with the plating as a rotated texture.
		if(selected || thrust>0) {
			cr=gtk_snapshot_append_cairo(snap,&bounds);
			fleet_hull_space(cr,hx,hy,scale,heading);
			draw_fleet_ship_under(cr,TRUE,selected,thrust);
			cairo_destroy(cr);
		}
		snapshot_fleet_plating(snap,density,TRUE,hx,hy,scale,heading,1);
		cr=gtk_snapshot_append_cairo(snap,&bounds);
		cairo_save(cr);
		fleet_hull_space(cr,hx,hy,scale,heading);
		draw_fleet_edge(cr,TRUE,scale,0,ship_edge);
		cairo_restore(cr);
	} else {
		cr=gtk_snapshot_append_cairo(snap,&bounds);
		plane_outline(cr,frame,inset);
		cairo_clip(cr);
		draw_fleet_ship_as(cr,hx,hy,scale,heading,TRUE,FALSE,selected,FALSE,0,thrust,NULL);
	}
	// Mothership's name is a tag too; Default Node can be active or selected.
	struct map_tag_style style;
	map_tag_style_init(&style,MAP_TAG_HEIGHT);
	if(text_color.alpha>0) style.ink=text_color;
	style.edge=selected?map_tag_bright:map_tag_steel;
	style.bar=active_name && !*active_name;
	style.printed=shell.machined;
	chart_leader(cr,hx,hy,half,1);
	map_tag_draw(cr,hx+half+MAP_TAG_GAP,chart_baseline(hy,half),label->layout,NULL,0,&style);
	cairo_destroy(cr);
}

static void map_origin_class_init(MapOriginClass *c) { GTK_WIDGET_CLASS(c)->snapshot=origin_snapshot; }
static void map_origin_init(MapOrigin *self) {
	gtk_widget_set_can_target(GTK_WIDGET(self),FALSE);
	gtk_widget_set_hexpand(GTK_WIDGET(self),TRUE);
	gtk_widget_set_vexpand(GTK_WIDGET(self),TRUE);
}

// One streak at a jump point, reaching out past the edge along the travel
// axis with a short cross flash; (dx, dy) points into the map. It plays once
// and fades over MAP_DRIFT_STREAK_SECONDS.
static void paint_jump_streak(GtkSnapshot *snap,const struct map_drift_pose *pose) {
	double p=pose->streak,k=fleet.hull_scale;
	if(p<0 || p>=1) return;
	double x=pose->edge_x,y=pose->edge_y,dx=pose->edge_dx,dy=pose->edge_dy;
	double len=90*k*(1-.4*p),a=1-p,w=8*k*a,pad=w+4;
	graphene_rect_t box=GRAPHENE_RECT_INIT(MIN(x,x-dx*len)-pad,MIN(y,y-dy*len)-pad,
		fabs(dx*len)+2*pad,fabs(dy*len)+2*pad);
	cairo_t *cr=gtk_snapshot_append_cairo(snap,&box);
	cairo_pattern_t *g=cairo_pattern_create_linear(x,y,x-dx*len,y-dy*len);
	signal_stop(g,0,.8,a);
	signal_stop(g,.3,0,.6*a);
	signal_stop(g,1,0,0);
	cairo_move_to(cr,x,y);cairo_line_to(cr,x-dx*len,y-dy*len);
	cairo_set_source(cr,g);
	cairo_set_line_width(cr,2.2*k*(1-.5*p));
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);
	cairo_stroke(cr);
	cairo_pattern_destroy(g);
	cairo_move_to(cr,x-dy*w,y+dx*w);cairo_line_to(cr,x+dy*w,y-dx*w);
	signal_ink(cr,.8,.8*a);
	cairo_set_line_width(cr,k);
	cairo_stroke(cr);
	cairo_destroy(cr);
}

// Mothership's one comms pulse toward a summoned or dismissed ship: three
// short arcs that travel out and fade over MAP_DRIFT_PULSE_SECONDS.
static void paint_command_pulse(GtkSnapshot *snap,struct plane border,double inset,const struct map_drift_pose *pose) {
	double p=pose->pulse,k=fleet.hull_scale;
	if(p<0 || p>=1) return;
	double hx,hy;
	map_origin_point(&hx,&hy);
	double r0=FLEET_MOTHERSHIP_REACH*fleet.hull_scale+4*k,outer=r0+(2*3.4+18*p)*k+2;
	double ang=atan2(pose->x-hx,-(pose->y-hy))-G_PI/2;
	graphene_rect_t box=GRAPHENE_RECT_INIT(hx-outer,hy-outer,2*outer,2*outer);
	cairo_t *cr=gtk_snapshot_append_cairo(snap,&box);
	plane_outline(cr,border,inset);
	cairo_clip(cr);
	cairo_set_line_width(cr,1.1*k);
	for(int i=0;i<3;i++) {
		cairo_new_sub_path(cr);
		cairo_arc(cr,hx,hy,r0+(i*3.4+p*18)*k,ang-.42,ang+.42);
		signal_ink(cr,0,(1-p)*(.9-i*.22));
		cairo_stroke(cr);
	}
	cairo_destroy(cr);
}

static void paint_jump_effects(GtkSnapshot *snap,struct plane border,double inset,const char *name) {
	struct map_drift_pose pose;
	if(!map_drift_pose(name,&pose)) return;
	paint_jump_streak(snap,&pose);
	paint_command_pulse(snap,border,inset,&pose);
}

static void draw_receiving_corners(cairo_t *cr,double x,double y,double radius) {
	const int side[]={-1,1};
	double s=fleet.hull_scale;
	for(guint i=0;i<G_N_ELEMENTS(side);i++) {
		for(guint j=0;j<G_N_ELEMENTS(side);j++) {
			double cx=x+side[i]*radius,cy=y+side[j]*radius;
			cairo_move_to(cr,cx,cy-side[j]*7*s);
			cairo_line_to(cr,cx,cy-side[j]*3*s);
			cairo_line_to(cr,cx-side[i]*3*s,cy);
			cairo_line_to(cr,cx-side[i]*7*s,cy);
		}
	}
	source(cr,selected_outline,.88);
	cairo_set_line_width(cr,s);
	cairo_stroke(cr);
}

// Pass 0 paints the hull, pass 1 the tag. A summoned or dismissed ship fades
// its hull and unfolds or folds its tag (see map-drift.c).
static gboolean paint_ship_pass(GtkSnapshot *snap,int pass,const char *name,double x,double y,
		struct plane border,double inset,const graphene_rect_t *screen,double density,
		gboolean revealing,struct map_intro_beats beats,gint64 now) {
	struct map_drift_pose pose;
	ship_pose(name,&pose);
	gboolean receiving=home_dragging && pose.phase!=DRIFT_RETURN && panelHomeNodeAcceptsWindow(name);
	gboolean aimed=receiving && home_drag_geometry.ring && x==home_drag_geometry.ship_x && y==home_drag_geometry.ship_y;
	double alpha=pass?1:pose.alpha,reveal=pass?pose.label_alpha:1;
	if(home_dragging && !receiving) alpha*=HOME_DRAG_CONTEXT_OPACITY;
	if(alpha<=0 || reveal<=0 || !(pass ? beats.label : beats.icon)) return FALSE;
	double radius=painted_marker_radius(name)+1;
	if(receiving) radius=MAX(radius,home_target_radius(name)+1);
	if(comms_nodes && g_hash_table_contains(comms_nodes,name))
		radius=MAX(radius,comms_reach(name));
	// The longest thrust cone reaches 12 hull units past the stern.
	radius=MAX(radius,(FLEET_NODE_STERN+12)*node_hull_scale()+1);
	// An erasing ring and a docking ring reach past the idle hull.
	if(ship_ring_open(name,now)>0) radius=MAX(radius,selection_ring_radius()+NODE_SELECTION_WIDTH*fleet.hull_scale+1);
	const struct ship_fx *fx=ship_fx_get(name);
	if(fx && fx->dock && now-fx->dock<FX_DOCK_RING_US) radius=MAX(radius,painted_marker_radius(name)+13*fleet.hull_scale+1);
	double reach=annotation_reach(name);
	graphene_rect_t bounds=GRAPHENE_RECT_INIT(x-radius,y-radius,2*radius,2*radius);
	if(pass) {
		// Room for compartments that are still folding away.
		bounds=label_box(map_label_for(name),x,y,reach,2);
		bounds.size.width+=MAP_TAG_COUNT_WIDTH+MAP_TAG_MARK_WIDTH+8;
		if(shell.machined) {
			graphene_rect_t leader=GRAPHENE_RECT_INIT(x,y-MIN(22.,reach*.57)-2,reach+MAP_TAG_GAP+2,MIN(22.,reach*.57)+4);
			graphene_rect_union(&bounds,&leader,&bounds);
		}
	}
	graphene_rect_t clipped;
	if(!graphene_rect_intersection(&bounds,screen,&clipped)) return FALSE;
	if (pass && revealing) {
		snapshot_intro_label(snap,&clipped,border,inset,name,x,y,reach,beats.label);
		return TRUE;
	}
	double grow=beats.icon*pose.scale;
	if(!pass && !custom_marker(name) && content_holds(border,inset,&bounds)) {
		// Same layers as below, but the opacity group, the grow and the
		// textured plating are render nodes; the box needs no frame clip.
		if(alpha<1) gtk_snapshot_push_opacity(snap,alpha);
		gtk_snapshot_save(snap);
		if(grow<1) {
			gtk_snapshot_translate(snap,&GRAPHENE_POINT_INIT(x,y));
			gtk_snapshot_scale(snap,grow,grow);
			gtk_snapshot_translate(snap,&GRAPHENE_POINT_INIT(-x,-y));
		}
		cairo_t *cr=snapshot_symbol_hull(snap,&bounds,density,name,x,y,receiving,now);
		if(cr) {
			if(receiving && !aimed) draw_receiving_corners(cr,x,y,home_target_radius(name)-1);
			if(fx && fx->dock) paint_closing_ring(cr,x,y,painted_marker_radius(name),fx_progress(fx->dock,now,FX_DOCK_RING_US));
			cairo_destroy(cr);
		}
		gtk_snapshot_restore(snap);
		if(alpha<1) gtk_snapshot_pop(snap);
		if(cr) return TRUE;
	}
	cairo_t *cr=gtk_snapshot_append_cairo(snap,&clipped);
	plane_outline(cr,border,inset);
	cairo_clip(cr);
	if(alpha<1) cairo_push_group(cr);
	if (!pass) {
		if (grow<1) {
			cairo_translate(cr,x,y);
			cairo_scale(cr,grow,grow);
			cairo_translate(cr,-x,-y);
		}
		draw_symbol(cr,name,x,y,receiving,now);
		if(receiving && !aimed) draw_receiving_corners(cr,x,y,home_target_radius(name)-1);
		if(fx && fx->dock) paint_closing_ring(cr,x,y,painted_marker_radius(name),fx_progress(fx->dock,now,FX_DOCK_RING_US));
	} else {
		draw_label(cr,name,x,y,reach,receiving,reveal,now);
	}
	if(alpha<1) {
		cairo_pop_group_to_source(cr);
		cairo_paint_with_alpha(cr,alpha);
	}
	cairo_destroy(cr);
	return TRUE;
}

static void annotations_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	int w=gtk_widget_get_width(widget),h=gtk_widget_get_height(widget);
	if(!map_frame_available(w,h,panel_home_gap())) return;
	static int last_width,last_height;
	if (w!=last_width || h!=last_height) clear_intro_labels();
	last_width=w;last_height=h;
	gboolean revealing=intro_tick!=0;
	struct map_intro_beats beats=revealing ?
		map_intro_beats_at(intro_elapsed-MAP_INTRO_FRAME_US-intro_scan_us) :
		(struct map_intro_beats){1,1};
	double inset;
	struct plane plane=node_plane(w,h),border=border_plane(w,h,&inset);
	graphene_rect_t screen=GRAPHENE_RECT_INIT(0,0,w,h);
	double density=widget_density(widget);
	gboolean drew=FALSE;
	gint64 now=fx_now();
	// Deleted Nodes still leaving the map; they take no clicks.
	GPtrArray *returning=drift_live()?map_drift_returning():NULL;
	for (int pass=0;pass<2;pass++) {
		for(char **n=names;n&&*n;++n) {
			double x,y;
			if(!**n || !marker(plane,*n,&x,&y))continue;
			drew|=paint_ship_pass(snap,pass,*n,x,y,border,inset,&screen,density,revealing,beats,now);
		}
		for(guint i=0;returning && i<returning->len;i++) {
			struct map_drift_pose pose;
			const char *name=g_ptr_array_index(returning,i);
			if(map_drift_pose(name,&pose))
				drew|=paint_ship_pass(snap,pass,name,pose.x,pose.y,border,inset,&screen,density,FALSE,beats,now);
		}
	}
	if(drift_live()) {
		for(char **n=names;n&&*n;++n)
			if(**n) paint_jump_effects(snap,border,inset,*n);
		for(guint i=0;returning && i<returning->len;i++)
			paint_jump_effects(snap,border,inset,g_ptr_array_index(returning,i));
	}
	if(returning) g_ptr_array_unref(returning);
	if (drew) map_hud_rendered();
}
static void map_annotations_class_init(MapAnnotationsClass *class) {
	GTK_WIDGET_CLASS(class)->snapshot=annotations_snapshot;
}
static void map_annotations_init(MapAnnotations *self) {
	gtk_widget_set_can_target(GTK_WIDGET(self),FALSE);
	gtk_widget_set_hexpand(GTK_WIDGET(self),TRUE);
	gtk_widget_set_vexpand(GTK_WIDGET(self),TRUE);
}

typedef GtkWidget MapDetail;
typedef GtkWidgetClass MapDetailClass;
G_DEFINE_TYPE(MapDetail,map_detail,GTK_TYPE_WIDGET)

// Detail unfolds from the ship's tag, width first and then height; open is
// 0..1. Returns whether a clip was pushed.
static gboolean push_detail_unfold(GtkSnapshot *snap,struct profile_rect card,double ax,double ay,double open) {
	if(open>=1) return FALSE;
	const double m=4;
	double ex=ease3(open*1.7),ey=ease3(open*1.7-.7);
	double cy=CLAMP(ay,card.y+MAP_TAG_HEIGHT*.5,card.y+card.h-MAP_TAG_HEIGHT*.5);
	double y0=cy-MAP_TAG_HEIGHT*.5-(cy-MAP_TAG_HEIGHT*.5-card.y+m)*ey;
	double y1=cy+MAP_TAG_HEIGHT*.5+(card.y+card.h+m-cy-MAP_TAG_HEIGHT*.5)*ey;
	double w=(card.w+2*m)*ex;
	// From the side that faces the ship.
	double x0=ax<=card.x+card.w*.5?card.x-m:card.x+card.w+m-w;
	gtk_snapshot_push_clip(snap,&GRAPHENE_RECT_INIT(x0,y0,w,y1-y0));
	return TRUE;
}

static void detail_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	struct profile_layout profile;
	struct profile_data *record;
	int w=gtk_widget_get_width(widget),h=gtk_widget_get_height(widget);
	gint64 now=fx_now();
	double ax,ay;
	// The card of the ship that was selected folds back as the next unfolds.
	if (detail_fold && profile_layout_for(detail_fold,w,h,&profile,&record,&ax,&ay)) {
		double open=1-fx_progress(detail_fold_start,now,FX_DETAIL_OUT_US);
		if(open>0) {
			gboolean clip=push_detail_unfold(snap,profile.card,ax,ay,open);
			profile_snapshot(snap,widget,profile,*detail_fold?detail_fold:"Mothership",record,
				GTK_STATE_FLAG_NORMAL,(*detail_fold && silent_target(detail_fold))?GTK_STATE_FLAG_CHECKED:0,
				GTK_STATE_FLAG_NORMAL,node_asleep(detail_fold)?GTK_STATE_FLAG_CHECKED:0);
			if(clip) gtk_snapshot_pop(snap);
		}
	}
	if (detail_open && selected_node && profile_layout_for(selected_node,w,h,&profile,&record,&ax,&ay)) {
		double open=fx_progress(detail_start,now,FX_DETAIL_IN_US);
		if(open<=0) return;
		gboolean clip=push_detail_unfold(snap,profile.card,ax,ay,open);
		profile_snapshot(snap,widget,profile,*selected_node?selected_node:"Mothership",record,
			detail_pressed==1?GTK_STATE_FLAG_ACTIVE:GTK_STATE_FLAG_NORMAL,
			// The button shows the saved mode at once; the ship waits for the packet.
			(detail_pressed==2?GTK_STATE_FLAG_ACTIVE:0)|((*selected_node && silent_target(selected_node))?GTK_STATE_FLAG_CHECKED:0),
			detail_pressed==3?GTK_STATE_FLAG_ACTIVE:GTK_STATE_FLAG_NORMAL,
			(detail_pressed==4?GTK_STATE_FLAG_ACTIVE:0)|(node_asleep(selected_node)?GTK_STATE_FLAG_CHECKED:0));
		if(clip) gtk_snapshot_pop(snap);
	}
}

static void map_detail_class_init(MapDetailClass *c) { GTK_WIDGET_CLASS(c)->snapshot=detail_snapshot; }
static void map_detail_init(MapDetail *self) {
	gtk_widget_set_can_target(GTK_WIDGET(self),FALSE);
	gtk_widget_set_hexpand(GTK_WIDGET(self),TRUE);gtk_widget_set_vexpand(GTK_WIDGET(self),TRUE);
}

typedef GtkWidget MapPlanetDetail;
typedef GtkWidgetClass MapPlanetDetailClass;
G_DEFINE_TYPE(MapPlanetDetail,map_planet_detail,GTK_TYPE_WIDGET)

static void planet_detail_snapshot(GtkWidget *widget,GtkSnapshot *snap) {
	(void)widget;
	device_detail_focus(snap,planet_marker);
	const struct bt_device *device=planet_device();
	if(device) device_detail_snapshot(snap,&planet_layout,device,planet_control,planet_pressed);
	device_detail_focus(snap,wifi_marker);
	const struct wifi_network *network=wifi_card_network();
	struct wifi_detail_state state=wifi_card_state();
	if(network) wifi_detail_snapshot(snap,&wifi_layout,network,&state,wifi_control,wifi_pressed);
}

static void map_planet_detail_class_init(MapPlanetDetailClass *c) { GTK_WIDGET_CLASS(c)->snapshot=planet_detail_snapshot; }
static void map_planet_detail_init(MapPlanetDetail *self) {
	gtk_widget_set_can_target(GTK_WIDGET(self),FALSE);
	gtk_widget_set_hexpand(GTK_WIDGET(self),TRUE);gtk_widget_set_vexpand(GTK_WIDGET(self),TRUE);
}

static gboolean fps_idle_check(gpointer unused) {
	(void)unused;
	fps_idle=0;
	gint64 remaining=350000-(g_get_monotonic_time()-fps_latest);
	if (remaining>0) {
		fps_idle=g_timeout_add((remaining+999)/1000,fps_idle_check,NULL);
		return G_SOURCE_REMOVE;
	}
	gtk_label_set_text(GTK_LABEL(fps),"Render FPS: idle");
	fps_frames=0;
	fps_start=0;
	return G_SOURCE_REMOVE;
}

static gboolean fps_label_apply(gpointer unused) {
	(void)unused;
	fps_label_update=0;
	if (fps_enabled) gtk_label_set_text(GTK_LABEL(fps),fps_label_next);
	return G_SOURCE_REMOVE;
}

static void map_hud_rendered(void) {
	if (!fps_enabled) return;
	gint64 now=g_get_monotonic_time();
	fps_latest=now;
	if (!fps_idle) fps_idle=g_timeout_add(350,fps_idle_check,NULL);
	if (!fps_start) {
		fps_start=now;
		return;
	}
	fps_frames++;
	if (now-fps_start>=200000) {
		g_snprintf(fps_label_next,sizeof fps_label_next,"Render FPS: %.0f",
			fps_frames*1000000./(now-fps_start));
		if (!fps_label_update) fps_label_update=g_idle_add(fps_label_apply,NULL);
		fps_frames=0;
		fps_start=now;
	}
}

void map_hud_show_fps(gboolean enabled) {
	if (!fps || fps_enabled==enabled) return;
	fps_enabled=enabled;
	if (fps_idle) g_source_remove(fps_idle);
	if (fps_label_update) g_source_remove(fps_label_update);
	fps_idle=0;fps_label_update=0;
	fps_frames=0;
	fps_start=0;
	gtk_label_set_text(GTK_LABEL(fps),"Render FPS: idle");
	sync_layers();
}

static void install_fps(GtkOverlay *overlay) {
	fps=gtk_label_new("Render FPS: idle");
	gtk_widget_set_can_target(fps,FALSE);
	gtk_widget_set_focusable(fps,FALSE);
	gtk_widget_set_halign(fps,GTK_ALIGN_END);
	gtk_widget_set_valign(fps,GTK_ALIGN_START);
	gtk_widget_set_margin_end(fps,24);
	gtk_widget_set_margin_top(fps,24);
	gtk_widget_add_css_class(fps,"mothership-render-fps");
	gtk_overlay_add_overlay(overlay,fps);
	gtk_widget_set_visible(fps,FALSE);
}

void map_hud_init(void) {
	annotations=g_object_new(map_annotations_get_type(),NULL);
	GtkWidget *overlay=gtk_overlay_new();
	hud=paint_only_layer("mothership-center-map","Mothership Center Map",NULL,NULL);
	g_signal_connect(hud,"map",G_CALLBACK(pin_hud_mapped),NULL);
	g_signal_connect(hud,"unmap",G_CALLBACK(pin_hud_mapped),NULL);
	map_radar_init(hud);
	canvas=g_object_new(map_steady_frame_get_type(),NULL);
	gtk_widget_set_hexpand(canvas,TRUE);
	gtk_widget_set_vexpand(canvas,TRUE);
	stage_widget=g_object_new(map_stage_get_type(),NULL);
	gtk_widget_set_parent(overlay,stage_widget);
	gtk_window_set_child(hud,stage_widget);
	gtk_overlay_set_child(GTK_OVERLAY(overlay),canvas);
	intro_layer=g_object_new(map_opening_get_type(),NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),intro_layer);
	gtk_widget_set_visible(intro_layer,FALSE);
	// Music zones paint under every ship, label, route and badge.
	zone_layer=g_object_new(map_zone_get_type(),NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),zone_layer);
	gtk_widget_set_visible(zone_layer,FALSE);
	// Bluetooth devices and Wi-Fi networks paint under the ships and labels too.
	device_layer=g_object_new(map_device_layer_get_type(),NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),device_layer);
	gtk_widget_set_visible(device_layer,FALSE);
	wifi_layer=g_object_new(map_wifi_layer_get_type(),NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),wifi_layer);
	gtk_widget_set_visible(wifi_layer,FALSE);
	origin_layer=g_object_new(map_origin_get_type(),NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),origin_layer);
	gtk_widget_set_visible(origin_layer,FALSE);
	route_layer=g_object_new(map_route_layer_get_type(),NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),route_layer);
	gtk_widget_set_visible(route_layer,FALSE);
	notice_layer=g_object_new(map_notice_layer_get_type(),NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),notice_layer);
	gtk_widget_set_visible(notice_layer,FALSE);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),annotations);
	pin_count_layer=gtk_drawing_area_new();
	gtk_widget_set_can_target(pin_count_layer,FALSE);
	gtk_widget_set_hexpand(pin_count_layer,TRUE);
	gtk_widget_set_vexpand(pin_count_layer,TRUE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(pin_count_layer),draw_pin_counts,NULL,NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),pin_count_layer);
	gtk_widget_set_visible(pin_count_layer,FALSE);
	home_aim_layer=g_object_new(map_home_aim_get_type(),NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),home_aim_layer);
	gtk_widget_set_visible(home_aim_layer,FALSE);
	home_window_layer=g_object_new(map_home_windows_get_type(),NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),home_window_layer);
	gtk_widget_set_visible(home_window_layer,FALSE);
	g_signal_connect(home_window_layer,"notify::scale-factor",G_CALLBACK(home_marker_scale_changed),NULL);
	relay_layer=g_object_new(map_relay_get_type(),NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),relay_layer);
	gtk_widget_set_visible(relay_layer,FALSE);
	detail_layer=g_object_new(map_detail_get_type(),NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),detail_layer);
	gtk_widget_set_visible(detail_layer,FALSE);
	planet_detail_layer=g_object_new(map_planet_detail_get_type(),NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),planet_detail_layer);
	gtk_widget_set_visible(planet_detail_layer,FALSE);
	arcade_layer=map_arcade_new(draw_fleet_ship);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),arcade_layer);
	gtk_widget_set_visible(arcade_layer,FALSE);
	gtk_widget_set_visible(canvas,FALSE);
	gtk_widget_set_visible(annotations,FALSE);
	if (canvas) gtk_widget_queue_draw(canvas);
	install_fps(GTK_OVERLAY(overlay));
	bt_watch(devices_changed);
	wifi_watch(wifi_changed);
}

// Preserve live slot order when a newly-created name sorts before its peers.
// Compact deleted slots so a long-running session never accumulates empty rows.
static gint prior_slot_order(gconstpointer a,gconstpointer b,gpointer data) {
	const char *left=*(char *const *)a,*right=*(char *const *)b;
	GHashTable *old=data;
	guint l=GPOINTER_TO_UINT(g_hash_table_lookup(old,left));
	guint r=GPOINTER_TO_UINT(g_hash_table_lookup(old,right));
	if(l && r) return (l>r)-(l<r);
	if(l || r) return l?-1:1;
	return strcmp(left,right);
}

void map_hud_update(const char *node_names,const char *node,const char *rows,
		gboolean home, gboolean visible) {
	gboolean changed = g_strcmp0(listed_names, node_names) != 0 || on_home != home;
	if (g_strcmp0(listed_names, node_names) != 0) {
		if(map_labels) g_hash_table_remove_all(map_labels);
		g_free(listed_names);
		listed_names = g_strdup(node_names);
		char **next=g_strsplit(node_names,"\n",-1);
		if(!slots) slots=g_hash_table_new(g_str_hash,g_str_equal);
		g_sort_array(next,g_strv_length(next),sizeof *next,prior_slot_order,slots);
		if(drift_started) {
			for(char **o=names;o&&*o;++o) {
				if(!**o || g_strv_contains((const char *const *)next,*o)) continue;
				if(map_ship_mode==MAP_SHIPS_DOCKED) map_drift_remove(*o);
				else map_drift_return(*o);
			}
			if(map_ship_mode==MAP_SHIPS_FREELY)
				for(char **n=next;*n;++n)
					if(**n && (!names || !g_strv_contains((const char *const *)names,*n))) map_drift_release(*n);
		}
		g_hash_table_remove_all(slots);
		g_strfreev(names);
		names=next;
		for(guint i=0;names[i];i++)
			g_hash_table_insert(slots,names[i],GUINT_TO_POINTER(i+1));
		fit_fleet();
		if(selected_node && *selected_node && !g_strv_contains((const char *const *)names,selected_node))
			map_hud_deselect();
		if(hover_ship && !g_strv_contains((const char *const *)names,hover_ship)) set_hover_ship(NULL);
		if(ship_fx) {
			GHashTableIter it;gpointer key;
			g_hash_table_iter_init(&it,ship_fx);
			while(g_hash_table_iter_next(&it,&key,NULL))
				if(!g_strv_contains((const char *const *)names,key)) g_hash_table_iter_remove(&it);
		}
		reconcile_unread_all();
	}
	if (g_strcmp0(profile_rows,rows)!=0) {
		if(map_labels) g_hash_table_remove_all(map_labels);
		g_free(profile_rows);
		profile_rows=g_strdup(rows);
		g_clear_pointer(&profile_data,g_hash_table_unref);
		profile_data=profile_parse(rows);
		cryo_sync();
		changed=TRUE;
	}
	if (((node != NULL && *node) || !home) && g_strcmp0(active_name, node) != 0) {
		g_free(active_name);
		active_name = g_strdup(node);
		changed = TRUE;
	}
	on_home = home;
	showing_map = visible;
	if (!visible) {
		if(home_fly_tick) stop_home_flight();
		map_hud_window_cancel();
		map_hud_arcade_stop();
		map_hud_relay_cancel();
		map_hud_deselect();
		stop_intro();
		intro_suppressed=FALSE;
	}
	wallpaper_update_frost(showing_map && map_background==MAP_BACKGROUND_BLUR, outer_margin);
	if (hud == NULL) return;
	gboolean was_visible=gtk_widget_get_visible(annotations);
	sync_layers();
	if(changed) {
		clear_intro_labels();
		if (gtk_widget_get_visible(route_layer)) gtk_widget_queue_draw(route_layer);
		if (gtk_widget_get_visible(detail_layer)) gtk_widget_queue_draw(detail_layer);
	}
	if (gtk_widget_get_visible(annotations) && (changed || !was_visible)) gtk_widget_queue_draw(annotations);
}

// A Node newly needing attention sweeps its tag amber once (700 ms) and unfolds
// a `!` compartment (200 ms); the amber contour holds until it clears, which
// folds the compartment (180 ms).
static gboolean cryo_minute(gpointer unused) {
	(void)unused;
	// The tag and Detail count minutes asleep.
	if(showing_map) redraw_fleet();
	if(detail_layer && gtk_widget_get_visible(detail_layer)) gtk_widget_queue_draw(detail_layer);
	return G_SOURCE_CONTINUE;
}

// Follow the Node profiles' Cryosleep times. A Node first seen asleep (a
// Panel restart) shows the end state at once.
static void cryo_sync(void) {
	if(!cryo_marks) cryo_marks=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
	gint64 start=fx_start();
	gboolean changed=FALSE,any=FALSE;
	for(char **n=names;n && *n;++n) {
		const struct profile_data *d=profile_data?g_hash_table_lookup(profile_data,*n):NULL;
		gboolean asleep=d && d->cryo>0;
		struct cryo_mark *m=g_hash_table_lookup(cryo_marks,*n);
		any|=asleep;
		if(!m) {
			if(!asleep) continue;
			m=g_new0(struct cryo_mark,1);
			m->asleep=TRUE;
			g_hash_table_insert(cryo_marks,g_strdup(*n),m);
			changed=TRUE;
			continue;
		}
		if(m->asleep!=asleep) {
			m->asleep=asleep;
			m->change=start;
			changed=TRUE;
		}
	}
	GHashTableIter it;gpointer key;
	g_hash_table_iter_init(&it,cryo_marks);
	while(g_hash_table_iter_next(&it,&key,NULL))
		if(!names || !g_strv_contains((const char *const *)names,key)) g_hash_table_iter_remove(&it);
	if(any && !cryo_clock) cryo_clock=g_timeout_add_seconds(30,cryo_minute,NULL);
	else if(!any && cryo_clock) {g_source_remove(cryo_clock);cryo_clock=0;}
	if(changed) fx_kick();
}

// rows: name, CPU %, RAM GiB, RAM % of host, mark shown, hot, RAM kind, value.
// A Node missing from rows has no reading.
void map_hud_set_reactors(const char *rows) {
	GHashTable *next=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
	gint64 start=fx_start();
	gboolean marks=FALSE,live=FALSE;
	g_auto(GStrv) lines=g_strsplit(rows?rows:"","\n",-1);
	for(char **line=lines;*line;line++) {
		g_auto(GStrv) f=g_strsplit(*line,"\t",-1);
		if(g_strv_length(f)!=8 || !*f[0]) continue;
		struct reactor_state *r=g_new0(struct reactor_state,1);
		const struct reactor_state *was=reactor_for(f[0]);
		if(was) *r=*was;
		r->cpu=g_ascii_strtod(f[1],NULL);r->ram=g_ascii_strtod(f[2],NULL);r->ram_share=g_ascii_strtod(f[3],NULL);
		gboolean shown=f[4][0]=='1',hot=shown && f[5][0]=='1',ram_kind=f[6][0]=='1';
		int value=(int)g_ascii_strtoll(f[7],NULL,10);
		if(shown!=r->shown) r->unfold=start;
		if(hot && !r->hot) r->flash=start;
		marks|=shown!=r->shown || hot!=r->hot || ram_kind!=r->ram_kind || value!=r->value;
		r->shown=shown;r->hot=hot;r->ram_kind=ram_kind;r->value=value;
		live=TRUE;
		g_hash_table_replace(next,g_strdup(f[0]),r);
	}
	if(reactors) {
		GHashTableIter it;gpointer key,value;
		g_hash_table_iter_init(&it,reactors);
		while(g_hash_table_iter_next(&it,&key,&value))
			if(!g_hash_table_contains(next,key)) {marks|=((struct reactor_state *)value)->shown;live=TRUE;}
		g_hash_table_unref(reactors);
	}
	reactors=next;
	if(marks) fx_kick();
	if(live && detail_layer && gtk_widget_get_visible(detail_layer)) gtk_widget_queue_draw(detail_layer);
}

gboolean map_hud_reactor(const char *name,double *cpu,double *ram) {
	const struct reactor_state *r=reactor_for(name);
	if(!r) return FALSE;
	*cpu=r->cpu;*ram=r->ram;
	return TRUE;
}

void map_hud_node_attention(const char *const *list) {
	GHashTable *next=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
	for(;list && *list;list++) if(**list) g_hash_table_add(next,g_strdup(*list));
	gint64 start=fx_start();
	gboolean changed=FALSE;
	GHashTableIter it;gpointer key;
	g_hash_table_iter_init(&it,next);
	while(g_hash_table_iter_next(&it,&key,NULL)) {
		if(node_attention(key)) continue;
		struct ship_fx *fx=ship_fx_for(key);
		fx->attention=TRUE;
		fx->attn=start;
		changed=TRUE;
	}
	if(attention_nodes) {
		g_hash_table_iter_init(&it,attention_nodes);
		while(g_hash_table_iter_next(&it,&key,NULL)) {
			if(g_hash_table_contains(next,key)) continue;
			struct ship_fx *fx=ship_fx_for(key);
			fx->attention=FALSE;
			fx->attn=start;
			changed=TRUE;
		}
		g_hash_table_unref(attention_nodes);
	}
	attention_nodes=next;
	if(!changed) return;
	clear_intro_labels();
	fx_kick();
	if(zone_layer && gtk_widget_get_visible(zone_layer)) gtk_widget_queue_draw(zone_layer);
	sync_pin_layout();
}
