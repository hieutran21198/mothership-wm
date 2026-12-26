//go:build linux && cgo && panel

#include <gdk/wayland/gdkwayland.h>
#include <string.h>
#include "generated-map-pointer.h"
#include "map-pointer.h"
#include "window-icon.h"
#include "native.h"
#include "home-panel.h"
#include "map_hud.h"
#include "display-settings.h"
#include "screenshot.h"
#include "slash-ui.h"
#include "systems-power.h"
#include "theme-switcher.h"
#include "window-rules.h"
#include "window-media.h"
#include <fcntl.h>
#include <unistd.h>

extern void panel_refresh_theme_availability(void);
extern void panel_refresh_dock_gap_availability(void);

static GtkWindow *command;
static struct wl_registry *registry;
static struct mothership_map_pointer_v1 *pointer;
static gboolean fleet_enabled,comms_map,aim_enabled;
static gboolean panel_authenticated;
static int fleet_margin,frost_margin;
static gboolean video_frost;
static int video_frost_tray=-1;
static uint32_t pointer_name;
static int node_x,node_y,node_w,node_h;
static gboolean node_motion;
static int picker_scale=150,preview_height=SHELL_PREVIEW_HEIGHT_DEFAULT,cursor_size=24;
static struct glass_state {int x,y,w,h;unsigned alpha;} glass[SCENE_GLASS_COUNT];
static unsigned glass_slots;

gboolean map_pointer_theme_available(void) {
	return pointer && panel_authenticated && mothership_map_pointer_v1_get_version(pointer)>=
		MOTHERSHIP_MAP_POINTER_V1_SET_SHELL_THEME_SINCE_VERSION;
}
gboolean map_pointer_set_shell_theme(uint32_t serial,const char *selection) {
	if(!map_pointer_theme_available()) return FALSE;
	mothership_map_pointer_v1_set_shell_theme(pointer,serial,selection);
	return TRUE;
}
static void shell_theme_result(void *data,struct mothership_map_pointer_v1 *p,uint32_t serial,const char *error) {
	(void)data;(void)p;
	theme_switcher_result(serial,error);
}

static void zoom(void *data,struct mothership_map_pointer_v1 *p,wl_fixed_t x,wl_fixed_t y,wl_fixed_t delta) {
	(void)data;(void)p;
	(void)x;(void)y;(void)delta; // Older compositors can still send the retired event.
}

static void click(void *data,struct mothership_map_pointer_v1 *p,wl_fixed_t x,wl_fixed_t y) {
	(void)data;(void)p;
	if (fleet_enabled) panel_map_click(wl_fixed_to_double(x),wl_fixed_to_double(y));
}

static void contact(void *data,struct mothership_map_pointer_v1 *p,uint32_t phase,wl_fixed_t x,wl_fixed_t y) {
	(void)data;(void)p;
	if (fleet_enabled || phase==MOTHERSHIP_MAP_POINTER_V1_CONTACT_PHASE_CANCEL)
		panel_map_contact(phase,wl_fixed_to_double(x),wl_fixed_to_double(y));
}

static void aim(void *data,struct mothership_map_pointer_v1 *p,uint32_t valid,wl_fixed_t x,wl_fixed_t y) {
	(void)data;(void)p;
	if(aim_enabled) panel_map_aim(valid!=0,wl_fixed_to_double(x),wl_fixed_to_double(y));
}
static void weapon_button(void *data,struct mothership_map_pointer_v1 *p,uint32_t weapon,uint32_t pressed) {
	(void)data;(void)p;
	if(aim_enabled) panel_map_weapon(weapon==MOTHERSHIP_MAP_POINTER_V1_WEAPON_PLASMA,pressed!=0);
}
static void home_hover(void *data,struct mothership_map_pointer_v1 *p,uint32_t valid,wl_fixed_t x,wl_fixed_t y) {
	(void)data;(void)p;
	panel_home_hover(valid!=0,wl_fixed_to_double(x),wl_fixed_to_double(y));
}

void map_pointer_set_home_preview(uint64_t id,int x,int y,int w,int h) {
	if(pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_HOME_PREVIEW_SINCE_VERSION)
		mothership_map_pointer_v1_set_home_preview(pointer,id>>32,(uint32_t)id,x,y,w,h);
}

gboolean map_pointer_home_close_available(void) {
	return pointer && panel_authenticated &&
		mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_CLOSE_HOME_WINDOW_SINCE_VERSION;
}

gboolean map_pointer_close_home_window(uint64_t id) {
	if(!map_pointer_home_close_available()) return FALSE;
	mothership_map_pointer_v1_close_home_window(pointer,id>>32,(uint32_t)id);
	return TRUE;
}

// Card actions: the WM resolves the card and names one window; the shell
// answers with that window ID only.
static gboolean card_actions_available(void) {
	return pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_CARD_MENU_SINCE_VERSION;
}
gboolean map_pointer_card_menu(uint64_t id) {
	if(!card_actions_available()) return FALSE;
	mothership_map_pointer_v1_card_menu(pointer,id>>32,(uint32_t)id);
	return TRUE;
}
gboolean map_pointer_close_node_window(uint64_t id) {
	if(!card_actions_available() || !panel_authenticated || !id) return FALSE;
	mothership_map_pointer_v1_close_node_window(pointer,id>>32,(uint32_t)id);
	return TRUE;
}
gboolean map_pointer_set_window_pin(uint64_t id,gboolean pinned) {
	if(!card_actions_available() || !id) return FALSE;
	mothership_map_pointer_v1_set_window_pin(pointer,id>>32,(uint32_t)id,pinned!=FALSE);
	return TRUE;
}
// Attention marks: the WM holds the flags and names windows by ID; the shell
// only asks it to mark a notification's one window and to hold marks still.
static gboolean attention_quiet;
static gboolean attention_available(void) {
	return pointer && mothership_map_pointer_v1_get_version(pointer)>=
		MOTHERSHIP_MAP_POINTER_V1_MARK_WINDOW_ATTENTION_SINCE_VERSION;
}
gboolean map_pointer_mark_window_attention(uint64_t id) {
	if(!attention_available() || !panel_authenticated || !id) return FALSE;
	mothership_map_pointer_v1_mark_window_attention(pointer,id>>32,(uint32_t)id);
	return TRUE;
}
static void apply_attention_quiet(void) {
	if(attention_available()) mothership_map_pointer_v1_set_attention_quiet(pointer,attention_quiet);
}
void map_pointer_attention_quiet(gboolean quiet) {
	if(attention_quiet==!!quiet) return;
	attention_quiet=!!quiet;
	apply_attention_quiet();
}
static void window_attention(void *data,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo,uint32_t marked) {
	(void)data;(void)p;
	panel_window_attention(((uint64_t)hi<<32)|lo,marked!=0);
}
static void window_overflow_attention(void *data,struct mothership_map_pointer_v1 *p,uint32_t count,uint32_t pulse) {
	(void)data;(void)p;
	panel_window_overflow_attention(count,pulse!=0);
}
static void strip_card_menu(void *data,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo,
		int32_t x,int32_t y,int32_t w,int32_t h,uint32_t pinned,const char *title,const char *app) {
	(void)data;(void)p;
	panel_card_menu(((uint64_t)hi<<32)|lo,x,y,w,h,pinned!=0,title,app);
}

static void window_icon_wanted_event(void *data,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo,
		const char *app,uint32_t pixels) {
	(void)data;(void)p;
	window_icon_wanted(GTK_WIDGET(command),((uint64_t)hi<<32)|lo,app,pixels);
}
static gboolean window_icons_available(void) {
	return pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_WINDOW_ICON_SINCE_VERSION;
}
void map_pointer_set_window_icon(uint64_t id,int fd,uint32_t size) {
	if(window_icons_available()) mothership_map_pointer_v1_set_window_icon(pointer,id>>32,(uint32_t)id,fd,size);
}
gboolean map_pointer_window_status_available(void) {
	return pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_WINDOW_STATUS_SINCE_VERSION;
}
gboolean map_pointer_set_window_status(uint64_t id,uint32_t cpu,uint32_t ram,uint32_t flags,const char *note) {
	if(!map_pointer_window_status_available()) return FALSE;
	mothership_map_pointer_v1_set_window_status(pointer,id>>32,(uint32_t)id,cpu,ram,flags,note);
	return TRUE;
}
void map_pointer_set_window_name(uint64_t id,const char *name) {
	if(!pointer || mothership_map_pointer_v1_get_version(pointer)<MOTHERSHIP_MAP_POINTER_V1_SET_WINDOW_NAME_SINCE_VERSION) return;
	mothership_map_pointer_v1_set_window_name(pointer,id>>32,(uint32_t)id,name && strlen(name)<=256?name:"");
}
void map_pointer_refresh_window_icons(void) {
	if(window_icons_available()) mothership_map_pointer_v1_refresh_window_icons(pointer);
}

static void home_window_closed(void *data,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo) {
	(void)data;(void)p;
	map_hud_home_window_closed(((uint64_t)hi<<32)|lo);
}

static void home_tap(void *data,struct mothership_map_pointer_v1 *p) {
	(void)data;(void)p;panel_home_tap();
}
static void node_apps(void *data,struct mothership_map_pointer_v1 *p) {
	(void)data;(void)p;
}
static void node_slash(void *data,struct mothership_map_pointer_v1 *p) {
	(void)data;(void)p;panel_node_slash();
}
// Meta chords the WM recognizes over an app in a Node.
static void node_shortcut(void *data,struct mothership_map_pointer_v1 *p,uint32_t shortcut) {
	(void)data;(void)p;
	if(shortcut==MOTHERSHIP_MAP_POINTER_V1_NODE_SHORTCUT_COMMS) panel_node_comms();
	else if(shortcut==MOTHERSHIP_MAP_POINTER_V1_NODE_SHORTCUT_HELP) panel_node_help();
}
static void node_save_loadout(void *data,struct mothership_map_pointer_v1 *p) {
	(void)data;(void)p;panel_node_save_loadout();
}
static void node_notifications(void *data,struct mothership_map_pointer_v1 *p) {
	(void)data;(void)p;panel_node_notifications();
}
static void node_settings(void *data,struct mothership_map_pointer_v1 *p) {
	(void)data;(void)p;panel_open_node_settings();
}
static void node_number(void *data,struct mothership_map_pointer_v1 *p,uint32_t slot) {
	(void)data;(void)p;panel_node_number(slot);
}
static void node_move(void *d,struct mothership_map_pointer_v1 *p,uint32_t slot,uint32_t hi,uint32_t lo) {
	(void)d;(void)p;panel_node_move(slot,((uint64_t)hi<<32)|lo);
}
static void window_list_row(void *d,struct mothership_map_pointer_v1 *p,uint32_t serial,uint32_t hi,uint32_t lo,
		const char *title,const char *app) {
	(void)d;(void)p;slash_ui_window_row(serial,((uint64_t)hi<<32)|lo,title,app);
}
static void window_list_end(void *d,struct mothership_map_pointer_v1 *p,uint32_t serial) {
	(void)d;(void)p;slash_ui_window_end(serial);
}
static void legacy_pin_label(void *d,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo,
		int32_t x,int32_t y,int32_t w,int32_t h,const char *title,const char *app) {
	(void)d;(void)p;(void)hi;(void)lo;(void)x;(void)y;(void)w;(void)h;(void)title;(void)app;
}
static void beam(void *d,struct mothership_map_pointer_v1 *p,uint32_t phase,uint32_t hi,uint32_t lo,int32_t x,int32_t y) {
	(void)d;(void)p;panel_beam(phase,((uint64_t)hi<<32)|lo,x,y);
}
static void pin_activate(void *d,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo) {
	(void)d;(void)p;panel_pin_activate(((uint64_t)hi<<32)|lo);
}
static void legacy_pin_control(void *d,struct mothership_map_pointer_v1 *p,
		int32_t x,int32_t y,int32_t w,int32_t h,uint32_t count,uint32_t expanded) {
	(void)d;(void)p;(void)x;(void)y;(void)w;(void)h;(void)count;(void)expanded;
}
static void pin_map_window(void *d,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo,uint32_t pinned) {
	(void)d;(void)p;map_hud_pin_window(((uint64_t)hi<<32)|lo,pinned!=0);
}

static uint32_t sent_tiles[MAP_PIN_TILE_LIMIT][6];
static size_t sent_tile_count;
static int sent_tile_width,sent_tile_height;

void map_pointer_set_pin_layout(const struct map_pin_tile *tiles,size_t count,int width,int height) {
	if(!pointer || mothership_map_pointer_v1_get_version(pointer)<MOTHERSHIP_MAP_POINTER_V1_SET_PIN_MAP_LAYOUT_SINCE_VERSION ||
			count>MAP_PIN_TILE_LIMIT) return;
	uint32_t packed[MAP_PIN_TILE_LIMIT][6];
	for(size_t i=0;i<count;i++) {
		const struct map_pin_tile *tile=&tiles[i];
		packed[i][0]=tile->id>>32; packed[i][1]=(uint32_t)tile->id;
		packed[i][2]=(uint32_t)tile->x; packed[i][3]=(uint32_t)tile->y;
		packed[i][4]=(uint32_t)tile->w; packed[i][5]=(uint32_t)tile->h;
	}
	size_t bytes=count*sizeof packed[0];
	// WM discards geometry from a different viewport, even when a
	// small resize rounds all the new tile rectangles to the same pixels.
	if(sent_tile_count==count && (!count || (sent_tile_width==width && sent_tile_height==height)) &&
			memcmp(sent_tiles,packed,bytes)==0) return;
	sent_tile_width=width;
	sent_tile_height=height;
	memcpy(sent_tiles,packed,bytes);
	sent_tile_count=count;
	struct wl_array layout={.size=bytes,.alloc=bytes,.data=packed};
	mothership_map_pointer_v1_set_pin_map_layout(pointer,&layout);
}

static void pin_stack_added(void *d,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo,
		const char *title,const char *app) {
	(void)d;(void)p;
	panel_pin_stack_added(((uint64_t)hi<<32)|lo,title,app);
}
gboolean panel_request_window_list(uint32_t serial) {
	if(!pointer || mothership_map_pointer_v1_get_version(pointer)<MOTHERSHIP_MAP_POINTER_V1_WINDOW_LIST_SINCE_VERSION)
		return FALSE;
	mothership_map_pointer_v1_window_list(pointer,serial);
	return TRUE;
}

gboolean panel_window_actions_available(void) {
	return pointer && panel_authenticated && mothership_map_pointer_v1_get_version(pointer)>=
		MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_SINCE_VERSION;
}

gboolean panel_request_window_action(uint32_t serial,uint64_t id,const char *action) {
	if(!panel_window_actions_available() || !serial || !action) return FALSE;
	const struct {const char *name; uint32_t kind;} actions[]={
		{"close",MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_CLOSE},
		{"minimize",MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_MINIMIZE},
		{"maximize",MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_TOGGLE_MAXIMIZE},
		{"float",MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_TOGGLE_FLOAT},
		{"pin",MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_PIN},
		{"unpin",MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_UNPIN},
		{"left",MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_REORDER_LEFT},
		{"right",MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_REORDER_RIGHT},
		{"up",MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_REORDER_UP},
		{"down",MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_REORDER_DOWN},
		{"restore",MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_RESTORE},
		{"minimize-group",MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_MINIMIZE_GROUP},
	};
	for(size_t i=0;i<G_N_ELEMENTS(actions);i++) {
		if(strcmp(action,actions[i].name)!=0) continue;
		mothership_map_pointer_v1_window_action(pointer,serial,id>>32,(uint32_t)id,actions[i].kind);
		return TRUE;
	}
	return FALSE;
}

extern void panelWindowActionResult(uint32_t serial,uint32_t status);
static void window_action_result(void *d,struct mothership_map_pointer_v1 *p,uint32_t serial,uint32_t status) {
	(void)d;(void)p;panelWindowActionResult(serial,status);
}

// Window Rules: the table and the picker stay on this private Panel–WM path.
gboolean map_pointer_float_rules_available(void) {
	return pointer && panel_authenticated && mothership_map_pointer_v1_get_version(pointer)>=
		MOTHERSHIP_MAP_POINTER_V1_FLOAT_RULES_BEGIN_SINCE_VERSION;
}
void map_pointer_float_rules_begin(void) {
	if(map_pointer_float_rules_available()) mothership_map_pointer_v1_float_rules_begin(pointer);
}
void map_pointer_float_rule(const char *app,uint32_t condition,const char *text) {
	if(map_pointer_float_rules_available()) mothership_map_pointer_v1_float_rule(pointer,app,condition,text);
}
void map_pointer_float_rules_commit(void) {
	if(map_pointer_float_rules_available()) mothership_map_pointer_v1_float_rules_commit(pointer);
}
gboolean map_pointer_window_rule_pick(uint32_t serial) {
	if(!serial || !map_pointer_float_rules_available()) return FALSE;
	mothership_map_pointer_v1_window_rule_pick(pointer,serial);
	return TRUE;
}
void map_pointer_window_rule_pick_cancel(void) {
	if(map_pointer_float_rules_available()) mothership_map_pointer_v1_window_rule_pick_cancel(pointer);
}
gboolean map_pointer_float_window(uint32_t serial,uint64_t id) {
	if(!serial || !id || !map_pointer_float_rules_available() || !panel_window_actions_available()) return FALSE;
	mothership_map_pointer_v1_window_action(pointer,serial,id>>32,(uint32_t)id,
		MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_FLOAT);
	return TRUE;
}
static void window_rule_pick_result(void *d,struct mothership_map_pointer_v1 *p,uint32_t serial,uint32_t status,
		uint32_t hi,uint32_t lo,const char *app,const char *title) {
	(void)d;(void)p;
	window_rules_pick_result(serial,status,((uint64_t)hi<<32)|lo,app,title);
}

// Media decks: window players drawn by the WM in the frame footer.
gboolean map_pointer_media_available(void) {
	return pointer && panel_authenticated && mothership_map_pointer_v1_get_version(pointer)>=
		MOTHERSHIP_MAP_POINTER_V1_SET_WINDOW_MEDIA_SINCE_VERSION;
}
// Repairs a player string and trims it to 512 bytes on a character boundary.
// g_utf8_make_valid's length is the input size, so it must see the whole string.
static char *media_text(const char *value) {
	char *text=g_utf8_make_valid(value?value:"",-1);
	if(strlen(text)>512) *g_utf8_find_prev_char(text,text+513)='\0';
	return text;
}
void map_pointer_set_window_media(uint64_t id,uint32_t state,uint32_t caps,const char *title,const char *artist,
		uint32_t position_ms,uint32_t length_ms) {
	if(!map_pointer_media_available() || !id) return;
	g_autofree char *t=media_text(title),*a=media_text(artist);
	mothership_map_pointer_v1_set_window_media(pointer,id>>32,(uint32_t)id,state,caps,t,a,position_ms,length_ms);
}
void map_pointer_set_window_media_art(uint64_t id,int fd,uint32_t width,uint32_t height) {
	if(!map_pointer_media_available() || !id) return;
	// The request always carries an fd; a cleared image sends /dev/null.
	int sent=fd>=0?fd:open("/dev/null",O_RDONLY|O_CLOEXEC);
	if(sent<0) return;
	mothership_map_pointer_v1_set_window_media_art(pointer,id>>32,(uint32_t)id,sent,fd>=0?width:0,fd>=0?height:0);
	if(fd<0) close(sent);
}
void map_pointer_set_window_media_volume(uint64_t id,uint32_t percent,gboolean muted) {
	if(!map_pointer_media_available() || !id) return;
	mothership_map_pointer_v1_set_window_media_volume(pointer,id>>32,(uint32_t)id,percent,muted?1:0);
}
void map_pointer_set_window_media_levels(uint64_t id,const uint8_t *levels,size_t count) {
	if(!map_pointer_media_available() || !id) return;
	struct wl_array array;
	wl_array_init(&array);
	if(count && levels) {
		void *data=wl_array_add(&array,count);
		if(data) memcpy(data,levels,count);
	}
	mothership_map_pointer_v1_set_window_media_levels(pointer,id>>32,(uint32_t)id,&array);
	wl_array_release(&array);
}
static void focused_window(void *d,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo,uint32_t deck) {
	(void)d;(void)p;window_media_focus(((uint64_t)hi<<32)|lo,deck!=0);
}
static void window_media_action_event(void *d,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo,
		uint32_t action,uint32_t position_ms) {
	(void)d;(void)p;window_media_action(((uint64_t)hi<<32)|lo,action,position_ms);
}

static void window_media_volume_event(void *d,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo,int32_t steps) {
	(void)d;(void)p;window_media_volume(((uint64_t)hi<<32)|lo,steps);
}

// Go: which shared frame a window is in, and the choice made on a frame.
extern void panelWindowUnit(uint64_t window,uint64_t unit);
extern void panelSaveFrameLoadTotal(gboolean on);
static void window_unit_event(void *d,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo,uint32_t unit_hi,uint32_t unit_lo) {
	(void)d;(void)p;panelWindowUnit(((uint64_t)hi<<32)|lo,((uint64_t)unit_hi<<32)|unit_lo);
}
static gboolean frame_load_total;
static void frame_load_total_event(void *d,struct mothership_map_pointer_v1 *p,uint32_t enabled) {
	(void)d;(void)p;
	frame_load_total=enabled!=0;
	panelSaveFrameLoadTotal(frame_load_total);
}
gboolean map_pointer_window_total_available(void) {
	return map_pointer_window_status_available() &&
		mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_WINDOW_TOTAL_SINCE_VERSION;
}
void map_pointer_set_window_total(uint64_t id,uint32_t cpu,uint32_t ram,uint32_t flags) {
	if(map_pointer_window_total_available())
		mothership_map_pointer_v1_set_window_total(pointer,id>>32,(uint32_t)id,cpu,ram,flags);
}

static void node_switch_step(void *d,struct mothership_map_pointer_v1 *p,int32_t direction) {
	(void)d;(void)p;panel_node_switch_step(direction);
}
static void node_switch_finish(void *d,struct mothership_map_pointer_v1 *p,uint32_t commit) {
	(void)d;(void)p;panel_node_switch_finish(commit);
}
static void window_count(void *d,struct mothership_map_pointer_v1 *p,uint32_t count) {
	(void)d;(void)p;panel_window_count(count);
}
static void window_overflow(void *d,struct mothership_map_pointer_v1 *p,uint32_t count) {
	(void)d;(void)p;panel_window_overflow(count);
}
static void picker_begin(void *d,struct mothership_map_pointer_v1 *p,uint32_t serial,uint32_t keyboard) {
	(void)d;(void)p;panel_picker_begin(serial,keyboard!=0);
}
static void picker_row(void *d,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo,const char *title,const char *app) {
	(void)d;(void)p;panel_picker_row(((uint64_t)hi<<32)|lo,title,app);
}
static void picker_highlight(void *d,struct mothership_map_pointer_v1 *p,uint32_t serial,uint32_t hi,uint32_t lo) {
	(void)d;(void)p;panel_picker_highlight(serial,((uint64_t)hi<<32)|lo);
}
static void picker_end(void *d,struct mothership_map_pointer_v1 *p,uint32_t serial) {
	(void)d;(void)p;panel_picker_end(serial);
}
gboolean panel_request_window_picker(void) {
	if(!pointer || mothership_map_pointer_v1_get_version(pointer)<MOTHERSHIP_MAP_POINTER_V1_WINDOW_PREVIEW_SINCE_VERSION)
		return FALSE;
	mothership_map_pointer_v1_window_picker(pointer);
	return TRUE;
}
void panel_pick_window(uint32_t serial,uint64_t id) {
	if(pointer && mothership_map_pointer_v1_get_version(pointer)>=11)
		mothership_map_pointer_v1_window_pick(pointer,serial,id>>32,id);
}
void panel_place_window_preview(uint32_t serial,uint64_t id,int x,int y,int w,int h) {
	if(pointer && mothership_map_pointer_v1_get_version(pointer)>=13)
		mothership_map_pointer_v1_window_preview(pointer,serial,id>>32,id,x,y,w,h);
}
static void display_available(void *d,struct mothership_map_pointer_v1 *p,uint32_t available) {
	(void)d;(void)p;display_settings_available(available!=0);
	power_native(available!=0);
}
static void display_current(void *d,struct mothership_map_pointer_v1 *p,const char *name,const char *connector,
		int32_t w,int32_t h,int32_t hz,int32_t scale) {
	(void)d;(void)p;display_settings_current(name,connector,w,h,hz,scale);
}
static void display_mode(void *d,struct mothership_map_pointer_v1 *p,int32_t w,int32_t h,int32_t hz) {
	(void)d;(void)p;display_settings_mode(w,h,hz);
}
static void display_done(void *d,struct mothership_map_pointer_v1 *p) {
	(void)d;(void)p;display_settings_done();
}
static void display_result(void *d,struct mothership_map_pointer_v1 *p,uint32_t status,const char *message) {
	(void)d;(void)p;display_settings_result(status,message);
}
void panel_display_query(void) {
	if(pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_DISPLAY_QUERY_SINCE_VERSION)
		mothership_map_pointer_v1_display_query(pointer);
}
gboolean panel_display_apply(int w,int h,int hz,int scale) {
	if(!pointer || mothership_map_pointer_v1_get_version(pointer)<MOTHERSHIP_MAP_POINTER_V1_DISPLAY_APPLY_SINCE_VERSION)
		return FALSE;
	mothership_map_pointer_v1_display_apply(pointer,w,h,hz,scale);
	return TRUE;
}

static void apply_scene_glass(unsigned slot);
static void scene_glass_available(void *data,struct mothership_map_pointer_v1 *p,uint32_t slots) {
	(void)data;(void)p;
	glass_slots=slots;
	for(unsigned i=0;i<SCENE_GLASS_COUNT;i++)
		if(glass[i].alpha) apply_scene_glass(i);
}

// Ignore group settings events from an older compositor.
static void group_state(void *d,struct mothership_map_pointer_v1 *p,
		uint32_t hi,uint32_t lo,uint32_t count,uint32_t hidden,int32_t sx,int32_t sy,int32_t gap) {
	(void)d;(void)p;(void)hi;(void)lo;(void)count;(void)hidden;(void)sx;(void)sy;(void)gap;
}

static void group_settings_anchor(void *d,struct mothership_map_pointer_v1 *p,int32_t x,int32_t y) {
	(void)d;(void)p;(void)x;(void)y;
}

static gboolean screenshot_supported(void) {
	return pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SCREENSHOT_AUTH_SINCE_VERSION;
}

void map_pointer_screenshot_begin(void) {
	if(screenshot_supported()) mothership_map_pointer_v1_screenshot_begin(pointer);
}

void map_pointer_screenshot_cancel(void) {
	if(screenshot_supported()) mothership_map_pointer_v1_screenshot_cancel(pointer);
}

void map_pointer_screenshot_window(uint32_t hi,uint32_t lo) {
	if(screenshot_supported()) mothership_map_pointer_v1_screenshot_window(pointer,hi,lo);
}

gboolean map_pointer_dock_gap_available(void) {
	return pointer && panel_authenticated && mothership_map_pointer_v1_get_version(pointer)>=
		MOTHERSHIP_MAP_POINTER_V1_SET_DOCK_GAP_SINCE_VERSION;
}
void map_pointer_apply_dock_gap(int gap) {
	if(map_pointer_dock_gap_available()) mothership_map_pointer_v1_set_dock_gap(pointer,gap);
}
// Night watch belongs to the WM's gamma tables; the Panel only sends the
// temperature for the current schedule.
void map_pointer_night_watch(unsigned kelvin,unsigned ramp_ms) {
	if(pointer && panel_authenticated &&
			mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_NIGHT_WATCH_SINCE_VERSION)
		mothership_map_pointer_v1_set_night_watch(pointer,kelvin,ramp_ms);
}
static void night_watch_available(void *d,struct mothership_map_pointer_v1 *p,uint32_t available) {
	(void)d;(void)p;
	power_night_available(available!=0);
}
extern void panelTransmitWindow(char *,unsigned,unsigned);
extern void panelTransmitWindowGone(unsigned,unsigned);
extern void panelTransmitSession(unsigned,unsigned,unsigned,char *,int);
static void transmit_window(void *d,struct mothership_map_pointer_v1 *p,const char *identifier,uint32_t hi,uint32_t lo) {
	(void)d;(void)p;panelTransmitWindow((char *)identifier,hi,lo);
}
static void transmit_window_gone(void *d,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo) {
	(void)d;(void)p;panelTransmitWindowGone(hi,lo);
}
static void transmit_session(void *d,struct mothership_map_pointer_v1 *p,uint32_t session,uint32_t hi,uint32_t lo,const char *connector) {
	(void)d;(void)p;panelTransmitSession(session,hi,lo,(char *)connector,1);panel_transmit_changed();
}
static void transmit_end(void *d,struct mothership_map_pointer_v1 *p,uint32_t session) {
	(void)d;(void)p;panelTransmitSession(session,0,0,"",0);panel_transmit_changed();
}
void map_pointer_stop_transmit(unsigned session) {
	if(pointer && panel_authenticated &&
			mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_STOP_TRANSMIT_SINCE_VERSION)
		mothership_map_pointer_v1_stop_transmit(pointer,session);
}
// Muster: the WM's window order and Flow sizes. Returns FALSE when this WM
// cannot answer, and the roll then records no sizes.
extern void panelMusterLayoutRow(unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);
extern void panelMusterLayoutEnd(unsigned);
int map_pointer_layout_query(unsigned serial) {
	if(!pointer || !panel_authenticated ||
			mothership_map_pointer_v1_get_version(pointer)<MOTHERSHIP_MAP_POINTER_V1_LAYOUT_QUERY_SINCE_VERSION) return 0;
	mothership_map_pointer_v1_layout_query(pointer,serial);
	return 1;
}
void map_pointer_set_window_size(unsigned hi,unsigned lo,unsigned width,unsigned height) {
	if(pointer && panel_authenticated &&
			mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_WINDOW_SIZE_SINCE_VERSION)
		mothership_map_pointer_v1_set_window_size(pointer,hi,lo,width,height);
}
static void layout_row(void *d,struct mothership_map_pointer_v1 *p,uint32_t serial,uint32_t hi,uint32_t lo,
		uint32_t order,uint32_t width,uint32_t height) {
	(void)d;(void)p;panelMusterLayoutRow(serial,hi,lo,order,width,height);
}
static void layout_end(void *d,struct mothership_map_pointer_v1 *p,uint32_t serial) {
	(void)d;(void)p;panelMusterLayoutEnd(serial);
}
static void brightness_key(void *d,struct mothership_map_pointer_v1 *p,int32_t step) {
	(void)d;(void)p;
	power_brightness_step(step>0?1:-1);
}
static void dock_gap(void *d,struct mothership_map_pointer_v1 *p,uint32_t preferred,uint32_t effective) {
	(void)d;(void)p;
	panel_dock_gap_changed(preferred,effective);
}

static void screenshot_available(void *d,struct mothership_map_pointer_v1 *p,uint32_t available) {
	(void)d;(void)p;
	// The existing response confirms the launcher's Panel PID and uid.
	panel_authenticated=available!=0;
	panel_screenshot_available(panel_authenticated);
	panel_refresh_dock_gap_availability();
	panel_refresh_theme_availability();
	window_rules_push();
	if(panel_authenticated) window_media_connected();
}

static void screenshot_open(void *d,struct mothership_map_pointer_v1 *p) {
	(void)d;(void)p;panel_screenshot_open();
}

static void screenshot_frame(void *d,struct mothership_map_pointer_v1 *p,int32_t fd,int32_t w,int32_t h,
		int32_t stride,int32_t logical_w,int32_t logical_h) {
	(void)d;(void)p;panel_screenshot_frame(fd,w,h,stride,logical_w,logical_h);
}

static void screenshot_target(void *d,struct mothership_map_pointer_v1 *p,uint32_t hi,uint32_t lo,
		int32_t x,int32_t y,int32_t w,int32_t h,const char *title) {
	(void)d;(void)p;panel_screenshot_target(hi,lo,x,y,w,h,title);
}

static void screenshot_image(void *d,struct mothership_map_pointer_v1 *p,int32_t fd,int32_t w,int32_t h,int32_t stride) {
	(void)d;(void)p;panel_screenshot_image(fd,w,h,stride);
}

static void screenshot_problem(void *d,struct mothership_map_pointer_v1 *p,const char *message,uint32_t terminal) {
	(void)d;(void)p;panel_screenshot_problem(message,terminal!=0);
}

void map_pointer_pip_home_cover(bool covered) {
	if(pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_PIP_HOME_COVER_SINCE_VERSION)
		mothership_map_pointer_v1_set_pip_home_cover(pointer,covered);
}

static void pip_home_area(void *d,struct mothership_map_pointer_v1 *p,
		int32_t x,int32_t y,int32_t w,int32_t h) {
	(void)d;(void)p;
	map_hud_pip_home_area(x,y,w,h);
}

static const struct mothership_map_pointer_v1_listener events={
	.zoom=zoom,.click=click,.contact=contact,.aim=aim,.weapon_button=weapon_button,.home_tap=home_tap,.node_apps=node_apps,.node_settings=node_settings,
	.window_count=window_count,.window_overflow=window_overflow,.picker_begin=picker_begin,.picker_row=picker_row,
	.picker_highlight=picker_highlight,.picker_end=picker_end,.node_number=node_number,
	.display_available=display_available,.display_current=display_current,.display_mode=display_mode,
	.display_done=display_done,.display_result=display_result,
	.scene_glass_available=scene_glass_available,.node_slash=node_slash,.node_shortcut=node_shortcut,
	.group_state=group_state,.group_settings_anchor=group_settings_anchor,
	.node_notifications=node_notifications,.node_save_loadout=node_save_loadout,
	.screenshot_available=screenshot_available,.screenshot_open=screenshot_open,.screenshot_frame=screenshot_frame,
	.screenshot_target=screenshot_target,.screenshot_image=screenshot_image,.screenshot_problem=screenshot_problem,
	.node_switch_step=node_switch_step,.node_switch_finish=node_switch_finish,
	.window_list_row=window_list_row,.window_list_end=window_list_end,.node_move=node_move,
	.pin_state=legacy_pin_label,.pin_activate=pin_activate,.beam=beam,
	.pin_stack_label=legacy_pin_label,.pin_stack_control=legacy_pin_control,.pin_stack_added=pin_stack_added,
	.pin_map_window=pin_map_window,.home_hover=home_hover,
	.home_window_closed=home_window_closed,
	.pip_home_area=pip_home_area,.pip_focus_origin=pin_activate,
	.strip_card_menu=strip_card_menu,
	.window_attention=window_attention,.window_overflow_attention=window_overflow_attention,
	.window_action_result=window_action_result,
	.window_rule_pick_result=window_rule_pick_result,
	.shell_theme_result=shell_theme_result,
	.dock_gap=dock_gap,
	.night_watch_available=night_watch_available,.brightness_key=brightness_key,
	.transmit_window=transmit_window,.transmit_window_gone=transmit_window_gone,
	.transmit_session=transmit_session,.transmit_end=transmit_end,
	.layout_row=layout_row,.layout_end=layout_end,
	.focused_window=focused_window,.window_media_action=window_media_action_event,.window_media_volume=window_media_volume_event,
	.window_icon_wanted=window_icon_wanted_event,
	.window_unit=window_unit_event,.frame_load_total=frame_load_total_event,
};

static void apply_aim(void) {
	if(pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_AIM_SINCE_VERSION)
		mothership_map_pointer_v1_set_aim(pointer,aim_enabled);
}

static void apply_video_frost(void) {
	if(pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_VIDEO_FROST_SINCE_VERSION)
		mothership_map_pointer_v1_set_video_frost(pointer,video_frost,frost_margin);
	if(pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_VIDEO_FROST_TRAY_SINCE_VERSION)
		mothership_map_pointer_v1_set_video_frost_tray(pointer,video_frost_tray);
}

static void apply_scene_glass(unsigned slot) {
	if(pointer && (glass_slots&(1u<<slot))) {
		struct glass_state g=glass[slot];
		mothership_map_pointer_v1_set_scene_glass(pointer,slot,g.x,g.y,g.w,g.h,g.alpha);
	}
}
void map_pointer_scene_glass(unsigned slot,int x,int y,int w,int h,unsigned alpha) {
	if(slot>=SCENE_GLASS_COUNT) return;
	struct glass_state g=glass[slot];
	if(g.x==x && g.y==y && g.w==w && g.h==h && g.alpha==alpha) return;
	glass[slot]=(struct glass_state){x,y,w,h,alpha};
	apply_scene_glass(slot);
}

static void apply_picker_scale(void) {
	if(pointer && mothership_map_pointer_v1_get_version(pointer)>=14)
		mothership_map_pointer_v1_set_picker_scale(pointer,picker_scale);
}
void panel_set_picker_scale(int percent) {
	picker_scale=CLAMP(percent,100,300);
	apply_picker_scale();
}
gboolean map_pointer_preview_height_supported(void) {
	return pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_PREVIEW_HEIGHT_SINCE_VERSION;
}
static void apply_preview_height(void) {
	if(map_pointer_preview_height_supported()) mothership_map_pointer_v1_set_preview_height(pointer,preview_height);
}
static gboolean group_by_app;
gboolean map_pointer_group_by_app_supported(void) {
	return pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_GROUP_BY_APP_SINCE_VERSION;
}
static void apply_group_by_app(void) {
	if(map_pointer_group_by_app_supported()) mothership_map_pointer_v1_set_group_by_app(pointer,group_by_app);
}
void map_pointer_group_by_app(gboolean on) {
	group_by_app=!!on;
	apply_group_by_app();
}
static void apply_frame_load_total(void) {
	if(pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_FRAME_LOAD_TOTAL_SINCE_VERSION)
		mothership_map_pointer_v1_set_frame_load_total(pointer,frame_load_total);
}
void map_pointer_frame_load_total(gboolean on) {
	frame_load_total=!!on;
	apply_frame_load_total();
}
void panel_set_preview_height(int height) {
	preview_height=CLAMP(height,SHELL_PREVIEW_HEIGHT_MIN,SHELL_PREVIEW_HEIGHT_MAX);
	apply_preview_height();
}
static void apply_cursor_size(void) {
	if(pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_CURSOR_SIZE_SINCE_VERSION)
		mothership_map_pointer_v1_set_cursor_size(pointer,cursor_size);
}
void map_pointer_set_cursor_size(int size) {
	if(cursor_size==size)return;
	cursor_size=size;
	apply_cursor_size();
}
static void apply_node_strip(void) {
	if(pointer && mothership_map_pointer_v1_get_version(pointer)>=8)
		mothership_map_pointer_v1_set_node_strip(pointer,node_x,node_y,node_w,node_h,node_motion);
}
void panel_node_strip(int x,int y,int w,int h,gboolean motion) {
	if(node_x==x && node_y==y && node_w==w && node_h==h && node_motion==motion) return;
	node_x=x;node_y=y;node_w=w;node_h=h;node_motion=motion;apply_node_strip();
}
void panel_node_strip_pointer(double x,gboolean focus) {
	if(!pointer || mothership_map_pointer_v1_get_version(pointer)<8) return;
	if(focus) mothership_map_pointer_v1_node_strip_focus(pointer,wl_fixed_from_double(x));
	else mothership_map_pointer_v1_node_strip_hover(pointer,wl_fixed_from_double(x));
}

static struct { gboolean motion,placed,home; double x,y,radius; unsigned order; } view_switch;
static gboolean view_switch_available(void) {
	return pointer && mothership_map_pointer_v1_get_version(pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_VIEW_ANCHOR_SINCE_VERSION;
}
static void apply_view_anchor(void) {
	if(view_switch.placed && view_switch_available())
		mothership_map_pointer_v1_set_view_anchor(pointer,view_switch.home,wl_fixed_from_double(view_switch.x),
			wl_fixed_from_double(view_switch.y),wl_fixed_from_double(view_switch.radius),view_switch.order);
}
static void apply_view_motion(void) {
	if(view_switch_available()) mothership_map_pointer_v1_set_view_motion(pointer,view_switch.motion);
}
void panel_view_motion(gboolean enabled) {
	if(view_switch.motion==enabled) return;
	view_switch.motion=enabled;
	apply_view_motion();
}
void panel_view_anchor(gboolean home,double x,double y,double radius,unsigned order) {
	view_switch.placed=TRUE;
	view_switch.home=home;
	view_switch.x=x;view_switch.y=y;view_switch.radius=radius;
	view_switch.order=order;
	apply_view_anchor();
}

static void watch(void) {
	if(!pointer || !gtk_widget_get_mapped(GTK_WIDGET(command))) return;
	GdkSurface *surface=gtk_native_get_surface(GTK_NATIVE(command));
	if(!surface || !GDK_IS_WAYLAND_SURFACE(surface)) return;
	struct wl_surface *wl=gdk_wayland_surface_get_wl_surface(surface);
	if(!wl) return;
	mothership_map_pointer_v1_watch(pointer,wl);
	if(screenshot_supported()) mothership_map_pointer_v1_screenshot_auth(pointer);
	mothership_map_pointer_v1_set_zoom(pointer,fleet_enabled,fleet_margin);
	if(map_pointer_comms_supported()) mothership_map_pointer_v1_set_comms_map(pointer,comms_map);
	apply_aim();
	apply_video_frost();
	apply_node_strip();
	apply_view_motion();
	apply_view_anchor();
	apply_picker_scale();
	apply_preview_height();
	apply_group_by_app();
	apply_frame_load_total();
	apply_cursor_size();
	apply_attention_quiet();
}

static void command_mapped(GtkWidget *widget,gpointer data) {
	(void)widget;(void)data;
	watch();
}

static void global(void *data,struct wl_registry *r,uint32_t name,const char *interface,uint32_t version) {
	(void)data;(void)version;
	if(pointer || strcmp(interface,mothership_map_pointer_v1_interface.name)!=0) return;
	pointer=wl_registry_bind(r,name,&mothership_map_pointer_v1_interface,MIN(version,(uint32_t)mothership_map_pointer_v1_interface.version));
	if(pointer) {
		pointer_name=name;
		mothership_map_pointer_v1_add_listener(pointer,&events,NULL);
		watch();
	}
}

static void removed(void *data,struct wl_registry *r,uint32_t name) {
	(void)data;(void)r;
	if(pointer && name==pointer_name) {
		panel_map_contact(MOTHERSHIP_MAP_POINTER_V1_CONTACT_PHASE_CANCEL,0,0);
		panel_map_aim(FALSE,0,0);
		mothership_map_pointer_v1_destroy(pointer);
		pointer=NULL;
		panel_authenticated=FALSE;
		panel_refresh_dock_gap_availability();
		panel_dock_gap_changed(SHELL_DOCK_GAP_DEFAULT,SHELL_DOCK_GAP_DEFAULT);
		theme_switcher_disconnected();
		panel_refresh_theme_availability();
		glass_slots=0;
		panel_screenshot_available(FALSE);
		display_settings_available(FALSE);
		panel_picker_end(0);
		panel_card_menu(0,0,0,0,0,FALSE,"","");
		panel_node_switch_finish(0);
		panel_window_count(0);
		panel_window_attention_reset();
		window_rules_disconnected();
		window_media_disconnected();
		sent_tile_count=0;
		map_hud_pin_reset();
	}
}

static const struct wl_registry_listener globals={.global=global,.global_remove=removed};

void map_pointer_init(GtkWindow *window) {
	command=window;
	GdkDisplay *display=gtk_widget_get_display(GTK_WIDGET(window));
	if(!GDK_IS_WAYLAND_DISPLAY(display)) return;
	registry=wl_display_get_registry(gdk_wayland_display_get_wl_display(display));
	if(registry) wl_registry_add_listener(registry,&globals,NULL);
	g_signal_connect(window,"map",G_CALLBACK(command_mapped),NULL);
}

void map_pointer_fleet_enabled(gboolean enabled,int margin) {
	if (fleet_enabled==enabled && fleet_margin==margin) return;
	fleet_enabled=enabled; fleet_margin=margin;
	if (pointer) mothership_map_pointer_v1_set_zoom(pointer,fleet_enabled,fleet_margin);
}

gboolean map_pointer_comms_supported(void) {
	return pointer && wl_proxy_get_version((struct wl_proxy *)pointer)>=MOTHERSHIP_MAP_POINTER_V1_SET_COMMS_MAP_SINCE_VERSION;
}

void map_pointer_comms_map(gboolean enabled) {
	if(comms_map==enabled) return;
	comms_map=enabled;
	if(map_pointer_comms_supported()) mothership_map_pointer_v1_set_comms_map(pointer,enabled);
}

void map_pointer_aim_enabled(gboolean enabled) {
	if(aim_enabled==enabled) return;
	aim_enabled=enabled;
	apply_aim();
}

void map_pointer_video_frost(gboolean enabled,int margin) {
	if(video_frost==enabled && frost_margin==margin) return;
	video_frost=enabled;frost_margin=margin;
	apply_video_frost();
}

void map_pointer_video_frost_tray(int corner) {
	if(video_frost_tray==corner) return;
	video_frost_tray=corner;
	apply_video_frost();
}
