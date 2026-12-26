//go:build linux && cgo && panel

#include <gtk/gtk.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "native.h"
#include "map_hud.h"
#include "map-arcade.h"
#include "shell-type.h"
#include "map-pointer.h"
#include "display-settings.h"
#include "shortcut-settings.h"
#include "node-volume.h"
#include "node-switcher.h"
#include "generated-map-pointer.h"
#include "shell-paint.h"
#include "map-tag.h"
#include "home-panel.h"
#include "map-guide.h"
#include "slash-ui.h"
#include "coordinator-preview.h"
#include "goal-map.h"
#include "analog-glass.h"
#include "analog-button.h"
#include "mission-log.h"
#include "systems-board.h"
#include "systems-power.h"
#include "transmit-picker.h"
#include "muster-board.h"
#include "systems-bluetooth.h"
#include "systems-wifi.h"
#include "readout-board.h"
#include "load-bay.h"
#include "notification-ui.h"
#include "screenshot.h"
#include "system-tray.h"
#include "media-player.h"
#include "card-menu.h"
#include "theme-switcher.h"
#include "wallpaper-picker.h"
#include "window-rules.h"
#include "settings-controls.h"

/* Stable GTK Layer Shell 1.3 runtime ABI; only the calls used by this
 * shell overlay. https://github.com/wmww/gtk4-layer-shell/blob/v1.3.0/include/gtk4-layer-shell.h */
enum layer_edge { LEFT_EDGE=0, RIGHT_EDGE=1, TOP_EDGE=2, BOTTOM_EDGE=3 };
enum layer_keys { KEYS_NONE = 0, KEYS_ON_DEMAND = 2 };
extern guint gtk_layer_get_protocol_version(void);
extern void gtk_layer_init_for_window(GtkWindow *);
extern void gtk_layer_set_namespace(GtkWindow *, const char *);
extern void gtk_layer_set_anchor(GtkWindow *, enum layer_edge, gboolean);
extern void gtk_layer_set_margin(GtkWindow *, enum layer_edge, int);
extern void gtk_layer_set_keyboard_mode(GtkWindow *, enum layer_keys);
extern void panelAction(int, char *, char *);
extern void panelWallpaperBoardsClosed(void);
extern char *panelWallpaperSlideshow(char *);
extern char *panelWallpaperSummary(void);
extern void panelCommandFromUI(char *,char *);
extern void panelDeleteNode(char *, int, int);
extern char *panelSaveNodePreferences(int,int,int,int,int);
extern void panelSilentView(char *);
extern char *panelSaveSilentRunning(int);
extern char *panelToggleSilentRunning(void);
extern char *panelToggleSilentNode(char *);
extern void panelCryoNode(char *,int);
extern void panelCommsWatch(int);
extern void panelPinNotice(uint64_t,char *,char *);
extern void panelPinActivate(uint64_t);
extern int panelReloadConfig(void);
extern char *panelSaveHomeSettings(int,int,int,int,int,int,double,int);
extern void panelShellNotification(char *);
extern void panelNodeNotFound(unsigned int);
extern void panelNodeSwitchStep(int direction,int allowed,int include_default);
extern void panelNodeSwitchFinish(int commit,int include_default);
extern char *panelSaveMapSettings(struct panel_map_settings *);

static GtkWindow *window;
static GtkWidget *turn_back_overlay,*turn_back_card,*turn_back_title,*turn_back_status,*turn_back_cancel,*turn_back_delete;
static char *turn_back_target;
static gboolean turn_back_pending;
static void close_turn_back(void);
static GtkWidget *title, *status, *entry, *nodes, *windows;
static GtkWidget *create, *move, *fly, *home, *terminal, *files;
static GtkWidget *form, *normal, *entry_button;
static GtkWidget *home_settings_body,*display_settings_body,*shortcuts_body;
static GtkWidget *home_rules_body,*home_rules_link,*node_settings_main,*node_rules_body,*node_rules_link;
static GtkWidget *wallpaper_summary;
static GtkWidget *dock, *home_settings, *cursor_size_input, *dock_gap_input, *home_settings_note, *video_on, *home_guide_on, *load_bay_on, *quiet_cpu_input, *quiet_ram_input;
// Home Settings: an index rail of section keys beside one section bay.
static GtkWidget *home_settings_split,*home_settings_rail,*home_settings_rail_pocket,*home_settings_rail_hint,*home_settings_stack,*toast_mode_note;
static GPtrArray *home_rail_keys;
static gboolean home_settings_narrow=TRUE;
static void home_settings_layout(gboolean narrow);
static void home_settings_show(const char *id);
static void home_settings_page_step(int dir);
static GtkWidget *home_guide;
// The guide waits for the dock, so it never sits over a closing workspace.
static gboolean home_guide_wanted;
static guint theme_held_key;
// The Meta chord whose press is held, so its auto-repeat cannot toggle again.
// Cleared on release, and when focus leaves and the release goes elsewhere.
static guint meta_held;
static GtkWidget *node_dock,*node_hover,*node_keys,*node_settings,*node_guide_off,*node_guide_on,*node_guide_error;
static GtkWindow *node_telemetry_layer;
// Silent running: the left-wing toggle is node_actions[3]; the Settings row
// chooses Off / Notices / Notices + audio for the current Node.
static GtkWidget *silent_input[3];
static int saved_silent_mode;
static gboolean silent_syncing;
// Loadout: offer button in the preview lane and the Node Panel Settings rows.
extern void panelGtkCall(guint64);
extern void panelSaveLoadout(char *,int);
extern void panelClearLoadout(char *);
extern char *panelLaunchLoadout(char *);
extern void panelNodeEntered(char *);
extern int panelLaunchOnEntry(char *);
extern char *panelSaveLaunchOnEntry(char *,int);
static GtkWidget *loadout_offer,*loadout_row,*loadout_actions,*loadout_count,*loadout_clear,*loadout_result;
static GtkWidget *loadout_entry_row,*loadout_entry_off,*loadout_entry_on;
static int loadout_missing,loadout_total;
static gboolean loadout_running;
static GtkWidget *node_actions[4],*node_bell,*node_bell_ink,*node_speaker,*node_readout,*node_telemetry_off,*node_telemetry_on;
static GtkWidget *group_by_app_off,*group_by_app_on;
static GtkWidget *window_picker,*picker_grid,*picker_button,*picker_button_label;
enum { PICKER_TILE_CAP=8, PICKER_GAP=8, PICKER_INSET=12 };
static GtkWidget *picker_tiles[PICKER_TILE_CAP];
static int picker_tile_count,picker_cols;
static void picker_fit(void);
static void picker_send_bounds(void);
static uint32_t picker_serial,node_window_count;
static int node_window_overflow=-1;
// Windows the WM marks for attention, and how many have no visible card.
static GHashTable *attention_ids;
static int picker_attention_hidden,picker_hidden_shown;
static GtkWidget *picker_attention_area;
static gint64 picker_sweep_started=-1;
static guint picker_sweep_tick;
static void picker_button_describe(int hidden);
static gboolean picker_mouse;
static uint64_t picker_selected;
static void dismiss_window_picker(uint64_t id);
static gboolean picker_key(guint key);
static gboolean picker_card_menu(void);
static char *card_menu_node;
static gboolean saved_node_telemetry,notice_log_keys,node_volume_keys,media_keys;
static gboolean saved_group_by_app;
static int notice_top_clearance=24;
static GtkWidget *node_preview_height,*node_preview_zoom;
enum { NODE_PREVIEW_ZOOM_MIN=100, NODE_PREVIEW_ZOOM_MAX=300 };
static int saved_node_preview_height=SHELL_PREVIEW_HEIGHT_DEFAULT,saved_node_preview_zoom=150;
static GtkWidget *node_layout_row,*node_layout_flow,*node_layout_stage;
static void node_stage_settings_sync(void);
static gboolean systems_keys,readout_keys,transmit_keys,muster_keys;
static gboolean tray_keys,map_tray_ready;
static gboolean saved_node_guide=TRUE;
enum { NODE_GUIDE_WIDTH=413, PICKER_BUTTON_SIZE=36 };
static int node_strip_x,node_strip_width,node_left;
// Width of the resting cards from node_strip_x; 0 while previews are hidden.
static int node_cards_width;
// Logical dock modes. The shared dock widget can still be drawing the
// previous mode while it eases between them.
static gboolean home_dock_shown,node_dock_shown_flag;
static gboolean node_dock_shown(void) {return node_dock && node_dock_shown_flag;}
static double node_pressed=-1;
static void node_settings_close(void);
static void node_panel_update(void);
static const char *node_notice_source(void);
void panel_redraw_node_bell(void);
static void set_expanded(gboolean);
static gboolean saved_home_guide=TRUE;
static gboolean saved_video_enabled=TRUE;
static gboolean default_node, default_node_enabled=FALSE;
static gboolean arcade_entry_held,arcade_escape_held;
static unsigned arcade_keys_held;
static GtkWidget *slash_box;
static gboolean dock_settings_open, slash_open, slash_in_node, desktop_ready;
enum { CURSOR_SIZE_MIN=16,CURSOR_SIZE_MAX=64 };
static int saved_cursor_size=24;
static int saved_dock_gap=SHELL_DOCK_GAP_DEFAULT;
static int home_dock_gap=SHELL_DOCK_GAP_DEFAULT,node_dock_gap=SHELL_DOCK_GAP_DEFAULT;
static GtkWidget *node_annotations;
static int output_width, output_height;
static GtkWidget *toast_mode_input[3];
static guint settings_close_id;
static gboolean settings_motion_alternate;
enum { SETTINGS_MOTION_MS=250 };
int panel_settings_motion_ms(void) { return SETTINGS_MOTION_MS; }
static int saved_toast_mode;
static void update_dock(void);
static void media_reposition(void);
static void open_systems(enum systems_module);
static void open_readout_board(enum readout_board_kind);
static void open_slash(gboolean in_node);
static void open_slash_with(gboolean in_node,const char *terms);
static void open_node_notice(GtkButton *,gpointer);
static void open_system_tray(GtkButton *,gpointer);
static void close_slash(void);
static void close_coordinator(void);
static gboolean open_coordinator(const char *prefill);
static void open_coordinator_button(void);
static void close_dock_settings(void);
static void open_dock_settings(void);
static void dock_cancel(GtkButton *,gpointer);
static void home_action(enum home_action);
static gboolean editing_input(void);
static gboolean home_fleet_input(void);
static gboolean home_fleet_pointer(void);
static void open_map_settings(GtkButton *,gpointer);
static void cancel_map_settings(GtkButton *,gpointer);

static void invoke_command(const char *name) {
	panelCommandFromUI((char *)name,NULL);
}

static void command_clicked(GtkButton *button,gpointer data) {
	(void)button;
	invoke_command(data);
}
static GtkWidget *map_clear_buffer;
static GtkWidget *map_settings_form, *map_outer_input, *map_inner_input;
static GtkWidget *map_tray_input, *map_max_fps_input, *map_size_input;
static GtkWidget *map_background_inputs[3], *map_ship_inputs[2], *map_color_input, *map_color_swatch;
static GtkWidget *map_color_label, *map_color_row, *map_settings_note, *map_settings_save;
static GtkWidget *map_motion_input, *map_fps_input;
static const int map_fps_limits[]={0,15,30,60,120};
static struct panel_map_settings saved_map,default_map;
static enum map_tray_corner tray_corner=MAP_TRAY_TOP_RIGHT;
static gboolean settings_comma_held,settings_escape_held;
static guint planet_key_held;
static int map_animation=MAP_ANIMATION_ON;
static void apply_map_settings(const struct panel_map_settings *settings);
static gboolean map_settings_active,settings_populating;
static unsigned shortcut_held, number_held;
static struct {
	gboolean pressed;
	double x,y;
} fleet_press;
static GtkWidget *node_layouts, *layout_buttons[3], *next_stack;
static char *current_node, *current_mode, *last_connected;
static gboolean home_visible;
// What the reactor sampler reads (node-reactors.md#readings): every Node
// while Home shows the fleet, the current Node while its telemetry shows.
static gint reactor_home,reactor_node_telemetry;
static void sync_node_reactor(void);
static char *relay_target;
static uint64_t relay_serial, relay_token;
static guint relay_timeout;
static gboolean relay_acknowledged, relay_revealing;
static gboolean showing, expanded, region_pending;
static GMainLoop *loop;
static int enabled;
static char *last_nodes, *last_windows;

struct update {
	char *view, *message, *nodes, *windows, *node, *mode, *profiles, *mapped_windows;
	int enabled, home, default_node, ready;
	uint64_t connect_failed,prepared_relay;
};
static struct update *queued;
static GMutex update_lock;
static gboolean update_scheduled;

static const char *selected(GtkWidget *list) {
	GtkListBoxRow *row = gtk_list_box_get_selected_row(GTK_LIST_BOX(list));
	return row == NULL ? NULL : g_object_get_data(G_OBJECT(row), "key");
}

static void refresh_actions(void) {
	gboolean node = selected(nodes) != NULL;
	gtk_widget_set_sensitive(create, enabled && *gtk_editable_get_text(GTK_EDITABLE(entry)));
	gtk_widget_set_sensitive(move, enabled && node && selected(windows) != NULL);
	gtk_widget_set_sensitive(fly, enabled && node);
	gtk_widget_set_sensitive(home, enabled && !home_visible);
	gtk_widget_set_sensitive(terminal, enabled);
	gtk_widget_set_sensitive(files, enabled);
	gtk_widget_set_sensitive(entry, enabled);
	gboolean named = current_node != NULL && *current_node && current_mode != NULL && *current_mode;
	gtk_widget_set_visible(node_layouts, named);
	const char *modes[] = {"stack", "float", "flow"};
	gboolean flowing = named && (strcmp(current_mode,"flow")==0 || g_str_has_prefix(current_mode,"flow-"));
	for (int i = 0; i < 3; ++i) {
		gboolean active = named && (strcmp(current_mode, modes[i]) == 0 || (i==2 && flowing));
		gtk_widget_set_sensitive(layout_buttons[i], enabled && !active);
		if (active) gtk_widget_add_css_class(layout_buttons[i], "suggested-action");
		else gtk_widget_remove_css_class(layout_buttons[i], "suggested-action");
	}
	gtk_widget_set_visible(next_stack, named && (flowing || g_strcmp0(current_mode, "stack") == 0));
	gtk_widget_set_sensitive(next_stack, enabled);

}

static void list_changed(GtkListBox *list, GtkListBoxRow *row, gpointer data) {
	refresh_actions();
}

static void text_changed(GtkEditable *editable, gpointer data) {
	refresh_actions();
}

// A Panel that replaces another in a running session opens Home without
// its first-show intro; the session has already shown it.
static gboolean skip_home_intro;
void panel_skip_home_intro(void) { skip_home_intro=TRUE; }

int panel_default_node_enabled(void) { return default_node_enabled; }
void panel_set_default_node_enabled(int enabled) {
	default_node_enabled=enabled!=0;
	map_hud_pin_default_changed();
	if (!default_node_enabled && g_strcmp0(map_hud_selected(),"")==0) map_hud_deselect();
	update_dock();
}

void panel_home_tap(void) {
	// The WM recognizes bare Meta without capturing ordinary app chords.
	if(home_visible) return;
	close_slash();
	node_settings_close();
	panelAction(4,"","");
}


void panel_node_slash(void) {
	if(!node_dock_shown()) return;
	open_slash(TRUE);
}

// Meta + C and Meta + ? over an app in a Node.
void panel_node_comms(void) {
	if(!node_dock_shown()) return;
	// The WM has already handed the shell the keyboard for this chord, so a
	// surface must take it. Where Comms cannot open, Slash does.
	if(coordinator_preview_widget() && current_node && *current_node) {
		invoke_command("comms");
		if(coordinator_preview_visible()) return;
	}
	open_slash(TRUE);
}

void panel_node_help(void) {
	if(node_dock_shown()) open_slash_with(TRUE,"help");
}

void panel_node_notifications(void) {
	open_node_notice(NULL,NULL);
}

static void return_keys(void) {
	gtk_layer_set_keyboard_mode(window, KEYS_NONE);
	gtk_window_set_focus(window, NULL);
}

static void schedule_region(void);

static gboolean home_split_comms(void) {
	return home_visible && map_pointer_comms_supported() && output_width>=800;
}

static gboolean set_input_region(gpointer data) {
	region_pending = FALSE;
	GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(window));
	if (surface == NULL) {
		return G_SOURCE_REMOVE;
	}
	cairo_region_t *region=cairo_region_create();
	if(transmit_picker_visible() || theme_switcher_visible() || wallpaper_picker_visible() || turn_back_target || screenshot_visible() || slash_open || (coordinator_preview_visible() && !home_split_comms()) || notice_log_visible() || mission_log_visible() || systems_board_visible() || readout_board_shown() || node_volume_keys || media_keys || tray_keys || (window_picker && gtk_widget_get_visible(window_picker)) || card_menu_visible() ||
		(node_settings && gtk_widget_get_visible(node_settings))) {
		// Receive the surrounding press/release pair while a popup is
		// open so its dismiss click never reaches the underlying app.
		cairo_rectangle_int_t outside={0,0,gdk_surface_get_width(surface),gdk_surface_get_height(surface)};
		cairo_region_union_rectangle(region,&outside);
	}
	GtkWidget *part[]={dock,node_settings,entry_button,form,notice_log_visible()?notice_log_widget():NULL,
		coordinator_preview_visible()?coordinator_preview_widget():NULL,
		coordinator_preview_detail_widget(),coordinator_preview_opener_widget(),goal_map_widget(),
		mission_log_visible()?mission_log_widget():NULL,systems_board_visible()?systems_board_widget():NULL,
		readout_board_shown()?readout_board_widget():NULL,
		load_bay_visible()?load_bay_widget():NULL,
		notice_toast_target(),notice_close_target(),node_volume_widget(),
		media_player_visible()?media_player_widget():NULL,card_menu_visible()?card_menu_widget():NULL,
		transmit_picker_visible()?transmit_picker_widget():NULL,
		muster_board_visible()?muster_board_widget():NULL};
	for(size_t i=0;i<G_N_ELEMENTS(part);i++) {
		GtkWidget *w=part[i];
		if(!w || !gtk_widget_get_visible(w) || (w==form && !expanded)) continue;
		graphene_rect_t bounds;
		if (gtk_widget_compute_bounds(w,GTK_WIDGET(window),&bounds)) {
			cairo_rectangle_int_t r={(int)bounds.origin.x,(int)bounds.origin.y,
				(int)bounds.size.width,(int)bounds.size.height};
			const int rise=w==dock?home_dock_rise():0;
			if(rise>0) {
				// Only the cards standing above the rail take input there.
				cairo_rectangle_int_t cards={r.x+node_strip_x,r.y,node_cards_width,rise};
				if(home_dock_node_lane(NULL,NULL,NULL) && cards.width>0) cairo_region_union_rectangle(region,&cards);
				r.y+=rise;r.height-=rise;
			}
			cairo_region_union_rectangle(region,&r);
		}
	}
	system_tray_map_region(region,GTK_WIDGET(window));
	gdk_surface_set_input_region(surface,region);
	picker_send_bounds();
	cairo_region_destroy(region);
	gtk_widget_queue_draw(GTK_WIDGET(window));
	return G_SOURCE_REMOVE;
}

static gboolean after_layout(GtkWidget *widget, GdkFrameClock *clock, gpointer data) {
	// GTK sets a default input region during layout. Apply the shell's
	// narrow collapsed region once after that work, not every frame.
	g_idle_add(set_input_region, NULL);
	return G_SOURCE_REMOVE;
}

static void schedule_region(void) {
	if (!region_pending) {
		region_pending = TRUE;
		gtk_widget_add_tick_callback(GTK_WIDGET(window), after_layout, NULL, NULL);
	}
}

static gboolean popup_click_inside(GtkWidget *part,double x,double y) {
	graphene_rect_t bounds;
	return part && gtk_widget_get_mapped(part) &&
		gtk_widget_compute_bounds(part,GTK_WIDGET(window),&bounds) &&
		graphene_rect_contains_point(&bounds,&GRAPHENE_POINT_INIT(x,y));
}
// A readout opener toggles its own board or replaces another Home board.
static gboolean readout_opener_hit(double x,double y) {
	for(int r=0;r<HOME_READOUTS;r++)
		if(popup_click_inside(home_dock_readout_opener(r),x,y)) return TRUE;
	// The Status slot toggles Systems on Sound the same way.
	return popup_click_inside(home_dock_status_opener(),x,y);
}
static GtkWidget *active_dock_popup(void) {
	if(theme_switcher_visible()) return theme_switcher_widget();
	if(wallpaper_picker_visible()) return wallpaper_picker_widget();
	if(coordinator_preview_visible() && !home_split_comms()) return coordinator_preview_widget();
	return card_menu_visible()?card_menu_widget():media_player_visible()?media_player_widget():
		systems_board_visible()?systems_board_widget():readout_board_shown()?readout_board_widget():
		notice_log_visible()?notice_log_widget():
		mission_log_visible()?mission_log_widget():node_volume_keys?node_volume_widget():
		tray_keys?system_tray_widget():
		window_picker && gtk_widget_get_visible(window_picker)?window_picker:
		node_settings && gtk_widget_get_visible(node_settings)?node_settings:NULL;
}
static GtkWidget *toast_anchor_dialog(void) {
	if(turn_back_target) return turn_back_card;
	if(expanded) return form;
	GtkWidget *detail=coordinator_preview_detail_widget();
	if(home_split_comms() && detail && gtk_widget_get_visible(detail)) return detail;
	return active_dock_popup();
}
static void dismiss_popup_press(GtkGestureClick *click,int count,double x,double y,gpointer data) {
	(void)count;(void)data;
	if(theme_switcher_visible() || wallpaper_picker_visible()) {
		if(!popup_click_inside(theme_switcher_visible()?theme_switcher_widget():wallpaper_picker_widget(),x,y))
			gtk_gesture_set_state(GTK_GESTURE(click),GTK_EVENT_SEQUENCE_CLAIMED);
		return;
	}
	if(screenshot_visible() || popup_click_inside(notice_toast_target(),x,y) ||
		popup_click_inside(notice_close_target(),x,y)) return;
	if(slash_open) {
		// The entry and dropdown are separate panes; their gap is outside.
		for(GtkWidget *pane=gtk_widget_get_first_child(slash_box);pane;pane=gtk_widget_get_next_sibling(pane))
			if(popup_click_inside(pane,x,y)) return;
		gtk_gesture_set_state(GTK_GESTURE(click),GTK_EVENT_SEQUENCE_CLAIMED);
		return;
	}
	GtkWidget *popup=active_dock_popup();
	if(!popup || popup_click_inside(popup,x,y) || (popup!=coordinator_preview_widget() && readout_opener_hit(x,y)) ||
		(popup==node_settings && popup_click_inside(node_actions[2],x,y)) ||
		(popup==node_volume_widget() && popup_click_inside(node_speaker,x,y)) ||
		(popup==media_player_widget() && popup_click_inside(media_player_strip(),x,y)) ||
		(popup==systems_board_widget() && popup_click_inside(home_dock_systems_button(),x,y)) ||
		(popup==system_tray_widget() && (popup_click_inside(system_tray_strip(),x,y) ||
			popup_click_inside(home_dock_notice_button(),x,y))) ||
		(popup==window_picker && (popup_click_inside(picker_button,x,y) ||
			popup_click_inside(node_hover,x,y)))) return;
	gtk_gesture_set_state(GTK_GESTURE(click),GTK_EVENT_SEQUENCE_CLAIMED);
}
static void dismiss_popup_release(GtkGestureClick *click,int count,double x,double y,gpointer data) {
	(void)count;(void)x;(void)y;(void)data;
	GtkGesture *gesture=GTK_GESTURE(click);
	GdkEventSequence *sequence=gtk_gesture_single_get_current_sequence(GTK_GESTURE_SINGLE(click));
	if(gtk_gesture_get_sequence_state(gesture,sequence)!=GTK_EVENT_SEQUENCE_CLAIMED) return;
	if(theme_switcher_visible()) {theme_switcher_cancel();return;}
	if(wallpaper_picker_visible()) {wallpaper_picker_cancel();return;}
	if(card_menu_close()) return;
	if(coordinator_preview_visible() && !home_split_comms()) {close_coordinator();return;}
	if(slash_open) close_slash();
	else if(window_picker && gtk_widget_get_visible(window_picker)) dismiss_window_picker(0);
	else if(media_player_close() || systems_board_close() || readout_board_close()) return;
	else if(tray_keys)system_tray_close();
	else if(node_settings && gtk_widget_get_visible(node_settings))node_settings_close();
	else if(mission_log_dismiss()) return;
	else if(!node_volume_close())notice_log_close();
}

static void settings_motion_reset(GtkWidget *pane) {
	g_clear_handle_id(&settings_close_id,g_source_remove);
	gtk_widget_remove_css_class(pane,"settings-enter");
	gtk_widget_remove_css_class(pane,"settings-enter-again");
	gtk_widget_remove_css_class(pane,"settings-exit");
}
static gboolean settings_motion_allowed(GtkWidget *pane) {
	gboolean allowed=FALSE;
	g_object_get(gtk_widget_get_settings(pane),"gtk-enable-animations",&allowed,NULL);
	return allowed && (pane!=map_settings_form || map_animation!=MAP_ANIMATION_OFF);
}
static void settings_motion_open(GtkWidget *pane) {
	settings_motion_reset(pane);
	if(settings_motion_allowed(pane)) {
		settings_motion_alternate=!settings_motion_alternate;
		gtk_widget_add_css_class(pane,settings_motion_alternate?"settings-enter":"settings-enter-again");
	}
	gtk_widget_set_visible(pane,TRUE);
}
static void restore_toast_setting(void) {
	if(toast_mode_input[0])
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(toast_mode_input[saved_toast_mode]),TRUE);
}
static int selected_toast_setting(void) {
	for(int i=0;i<3;i++)
		if(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(toast_mode_input[i]))) return i;
	return saved_toast_mode;
}

static void close_map_settings(void) {
	if (!map_settings_active) return;
	map_settings_active = FALSE;
	apply_map_settings(&saved_map);
	gtk_widget_remove_css_class(form, "mothership-settings-surface");
	gtk_widget_remove_css_class(form, "shell-settings-positioned");
	settings_motion_reset(map_settings_form);
	gtk_widget_set_visible(map_settings_form, FALSE);
	gtk_widget_set_overflow(form, GTK_OVERFLOW_VISIBLE);
	gtk_widget_set_visible(status, TRUE);
	gtk_widget_set_visible(normal, TRUE);
}

static void cancel_connect_relay(void) {
	g_clear_handle_id(&relay_timeout,g_source_remove);
	map_hud_relay_cancel();
	g_clear_pointer(&relay_target,g_free);
	relay_token=0;
	relay_acknowledged=relay_revealing=FALSE;
}

static void cancel_fleet_press(void) {
	fleet_press.pressed=FALSE;
	map_hud_press(FALSE,0,0);
}

static void set_expanded(gboolean value) {
	expanded = value;
	if (!value) {
		close_dock_settings();
		close_slash();
		close_map_settings();
		return_keys();
	}
	if(value && !map_settings_active && !dock_settings_open) {
		gtk_widget_set_visible(normal,TRUE);
		gtk_widget_set_visible(status,TRUE);
	}
	gtk_widget_set_visible(form, value);
	update_dock();
}

static void toggle_center(GtkButton *button, gpointer data) {
	(void)button;
	gboolean open=GPOINTER_TO_INT(data);
	if (open) gtk_layer_set_keyboard_mode(window, KEYS_ON_DEMAND);
	set_expanded(open);
	if (open) gtk_widget_grab_focus(form);
}

static void open_input(GtkGestureClick *gesture, int presses, double x, double y, gpointer data) {
	gtk_layer_set_keyboard_mode(window, KEYS_ON_DEMAND);
}

static gboolean connect_relay_timeout(gpointer unused) {
	(void)unused;
	relay_timeout=0;
	cancel_connect_relay();
	return G_SOURCE_REMOVE;
}

static void connect_relay_finished(void) {
	if(!relay_acknowledged || !relay_target) return;
	relay_revealing=TRUE;
	g_clear_handle_id(&relay_timeout,g_source_remove);
	relay_timeout=g_timeout_add(4000,connect_relay_timeout,NULL);
	char token[32];
	g_snprintf(token,sizeof(token),"%" G_GUINT64_FORMAT,(guint64)relay_token);
	panelAction(15,"",token);
}

static void connect_node(const char *name,gboolean animate) {
	if (!enabled || !name || !*name || relay_target) return;
	// Keep the existing map visible if the command is rejected. Only the
	// acknowledged projection event switches away from Home.
	char *target=g_strdup(name);
	cancel_fleet_press();
	map_hud_pause_route();
	char token[32]="";
	if(animate && home_visible && map_animation!=MAP_ANIMATION_OFF) {
		if(map_hud_relay_begin(target,connect_relay_finished)) {
			relay_target=g_strdup(target);
			relay_token=++relay_serial;
			relay_timeout=g_timeout_add(4000,connect_relay_timeout,NULL);
			g_snprintf(token,sizeof(token),"%" G_GUINT64_FORMAT,(guint64)relay_token);
		}
	}
	panelAction(12,target,token);
	g_free(target);
}

static gboolean enter_numbered_node(uint32_t slot) {
	if(slot==1) return FALSE;
	const char *name=map_hud_shortcut((int)slot);
	if(!name) return FALSE;
	if(g_strcmp0(current_node,name)!=0) {
		cancel_connect_relay();
		cancel_fleet_press();
		map_hud_pause_route();
		// The number is already resolved; the name cannot be mistaken for another Node.
		g_autofree char *target=g_strdup(name);
		panelCommandFromUI("nodes connect",target);
	}
	return TRUE;
}

extern void panelMoveWindow(char *,uint64_t);
// Meta+Shift+number on a focused app window. The view does not change.
void panel_node_move(uint32_t slot,uint64_t id) {
	if(!enabled || slot<1 || slot>9 || !id) return;
	if(slot==1) {
		if(!default_node) panelMoveWindow("",id);
		return;
	}
	const char *name=map_hud_shortcut((int)slot);
	if(!name) {panelNodeNotFound(slot);return;}
	if(g_strcmp0(current_node,name)!=0) panelMoveWindow((char *)name,id);
}

void panel_node_number(uint32_t slot) {
	if(!enabled || slot<1 || slot>9) return;
	if(slot==1) {
		panel_home_tap();
		return;
	}
	if(!enter_numbered_node(slot)) panelNodeNotFound(slot);
}

static gboolean node_switch_allowed(void) {
	return !screenshot_visible() && !slash_open &&
		!dock_settings_open && !map_settings_active && !expanded &&
		!notice_log_visible() && !node_volume_keys && !tray_keys &&
		!picker_serial && !relay_target && !map_hud_arcade_active() && !card_menu_visible() &&
		!(node_settings && gtk_widget_get_visible(node_settings));
}

void panel_node_switch_step(int32_t direction) {
	panelNodeSwitchStep(direction,node_switch_allowed(),default_node_enabled);
}

void panel_node_switch_finish(uint32_t commit) {
	panelNodeSwitchFinish(commit && node_switch_allowed(),default_node_enabled);
}

struct node_switch_update {
	char **names, **descriptions;
	int *counts;
	size_t length, current, selected;
};

static gboolean paint_node_switch_update(gpointer data) {
	struct node_switch_update *u=data;
	if (u && node_switch_allowed()) {
		node_switcher_show((const char *const *)u->names,(const char *const *)u->descriptions,
			u->counts,u->length,u->current,u->selected);
	} else {
		node_switcher_hide();
	}
	return G_SOURCE_REMOVE;
}

static void free_node_switch_update(gpointer data) {
	struct node_switch_update *u=data;
	if (!u) return;
	g_strfreev(u->names);
	g_strfreev(u->descriptions);
	g_free(u->counts);
	g_free(u);
}

void panel_post_node_switcher(char *const *names,char *const *descriptions,const int *counts,
		size_t length,size_t current,size_t selected) {
	struct node_switch_update *u=NULL;
	if (length) {
		u=g_new(struct node_switch_update,1);
		*u=(struct node_switch_update){
			.names=g_new0(char *,length+1),.descriptions=g_new0(char *,length+1),
			.counts=g_memdup2(counts,length*sizeof(*counts)),
			.length=length,.current=current,.selected=selected,
		};
		for (size_t i=0;i<length;++i) {
			u->names[i]=g_strdup(names[i]);
			u->descriptions[i]=g_strdup(descriptions[i]);
		}
	}
	g_idle_add_full(G_PRIORITY_DEFAULT_IDLE,paint_node_switch_update,u,free_node_switch_update);
}

static void connect_to_node(const char *name) {connect_node(name,TRUE);}

static void connect_map_selection(const char *name) {
	if (name && !*name) enter_numbered_node(1);
	else connect_to_node(name);
}
// Node Detail's Silent running button saves that Node's mode; the Map then
// sends the command packet from Mothership.
static void stealth_node(const char *name) {
	char *err=panelToggleSilentNode((char *)name);
	if(err) {panel_home_notice(err);free(err);}
}

// Detail's Cryosleep key; desktopd reports the outcome through the profile.
static void cryo_node(const char *name,gboolean wake) {
	panelCryoNode((char *)name,wake);
}

void panel_pin_stack_added(uint64_t id,const char *title,const char *app) {
	if(id) panelPinNotice(id,(char *)title,(char *)app);
}

void panel_pin_activate(uint64_t id) {panelPinActivate(id);}

static gboolean named_node_shown(void);
extern void panelBeamBegin(uint64_t,int,int);
extern void panelBeamMove(int,int);
extern void panelBeamEnd(int,int,int);
// Tractor beam phases from the WM: 0 begin, 1 move, 2 drop, 3 cancel.
void panel_beam(uint32_t phase,uint64_t id,int x,int y) {
	if(phase==0) {
		if(!named_node_shown() && !default_node) return;
		panelBeamBegin(id,x,y);
	} else if(phase==1) panelBeamMove(x,y);
	else panelBeamEnd(phase==2,x,y);
}

static gboolean run_gtk_call(gpointer data) {
	panelGtkCall((guint64)GPOINTER_TO_SIZE(data));
	return G_SOURCE_REMOVE;
}
// Thread-safe: Go goroutines hand work to the GTK main loop.
void panel_gtk_call(guint64 id) {
	g_idle_add_full(G_PRIORITY_DEFAULT,run_gtk_call,GSIZE_TO_POINTER((gsize)id),NULL);
}

static gboolean named_node_shown(void) {
	return current_node && *current_node && !default_node;
}
static void loadout_sync(void) {
	if(loadout_row) {
		gboolean named=named_node_shown();
		gtk_widget_set_visible(loadout_row,named);
		gtk_widget_set_visible(loadout_actions,named);
		gtk_widget_set_visible(loadout_entry_row,named);
		g_autofree char *count=loadout_total?g_strdup_printf("%d app%s",loadout_total,loadout_total==1?"":"s"):g_strdup("None");
		gtk_label_set_text(GTK_LABEL(loadout_count),count);
		gtk_widget_set_sensitive(loadout_clear,loadout_total>0);
	}
	if(loadout_offer) {
		g_autofree char *label=loadout_running?g_strdup("Launching…"):
			node_window_count==0?g_strdup_printf("Launch sequence · %d app%s",loadout_missing,loadout_missing==1?"":"s"):
			g_strdup_printf("Launch missing · %d",loadout_missing);
		analog_button_label(loadout_offer,label);
		gtk_widget_set_sensitive(loadout_offer,!loadout_running);
	}
}
struct loadout_offer_update { int missing,total,running; };
static gboolean apply_loadout_offer(gpointer data) {
	struct loadout_offer_update *u=data;
	gboolean changed=u->missing!=loadout_missing || u->total!=loadout_total || u->running!=loadout_running;
	loadout_missing=u->missing;loadout_total=u->total;loadout_running=u->running;
	if(changed) {loadout_sync();node_panel_update();}
	return G_SOURCE_REMOVE;
}
// Called from the controller goroutine with the current Node's counts.
void panel_loadout_offer(int missing,int total,int running) {
	struct loadout_offer_update *u=g_new(struct loadout_offer_update,1);
	*u=(struct loadout_offer_update){missing,total,running!=0};
	g_idle_add_full(G_PRIORITY_DEFAULT,apply_loadout_offer,u,g_free);
}
// Called on the GTK thread with the result of Save or Clear.
void panel_loadout_status(const char *message) {
	if(!loadout_result) return;
	gtk_label_set_text(GTK_LABEL(loadout_result),message);
	gtk_widget_set_visible(loadout_result,TRUE);
}
static void launch_loadout(GtkButton *button,gpointer unused) {
	(void)button;(void)unused;
	if(!named_node_shown()) return;
	char *err=panelLaunchLoadout(current_node);
	if(err) {panel_home_notice(err);free(err);}
}
void panel_node_save_loadout(void) {
	if(!desktop_ready || !named_node_shown()) return;
	panelSaveLoadout(current_node,1);
}
static void loadout_action(GtkButton *button,gpointer data) {
	(void)button;
	if(!named_node_shown()) return;
	gtk_widget_set_visible(loadout_result,FALSE);
	if(GPOINTER_TO_INT(data)) panelClearLoadout(current_node);
	else panelSaveLoadout(current_node,0);
}

void panel_map_click(double x,double y) {
	if (!home_fleet_pointer() || map_hud_arcade_active()) return;
	// Wayland fleet contacts bypass GTK's normal click-to-focus handling.
	GtkWidget *focused=gtk_window_get_focus(window);
	if(focused && gtk_widget_is_ancestor(focused,system_tray_strip())) gtk_window_set_focus(window,NULL);
	map_hud_click(x,y,connect_map_selection);
	if(home_split_comms() && coordinator_preview_visible())
		panelCoordinatorMapSelected((char *)map_hud_selected());
	else if (!coordinator_preview_visible()) panelGoalMapContact((char *)map_hud_selected());
}

// The WM sends the contact sequence only on uncovered Home background.
void panel_map_contact(uint32_t phase,double x,double y) {
	if (phase==MOTHERSHIP_MAP_POINTER_V1_CONTACT_PHASE_CANCEL || !home_fleet_pointer() ||
			map_hud_arcade_active()) {
		cancel_fleet_press();
		map_hud_window_cancel();
		return;
	}
	if(map_hud_window_contact(phase,x,y)) {
		cancel_fleet_press();
		return;
	}
	if (phase==MOTHERSHIP_MAP_POINTER_V1_CONTACT_PHASE_BEGIN) {
		fleet_press.pressed=TRUE;
		fleet_press.x=x;
		fleet_press.y=y;
		map_hud_press(TRUE,x,y);
	} else if (fleet_press.pressed) {
		if (hypot(x-fleet_press.x,y-fleet_press.y)>=6) {
			cancel_fleet_press();
		} else if (phase==MOTHERSHIP_MAP_POINTER_V1_CONTACT_PHASE_END) {
			cancel_fleet_press();
			panel_map_click(x,y);
		}
	}
}

void panel_home_hover(int valid,double x,double y) {
	map_hud_window_hover(valid && home_fleet_pointer(),x,y);
}

void panel_coordinator_select(const char *name) {
	map_hud_select_contact(name);
}

static void lose_window_focus(GObject *window, GParamSpec *prop, gpointer data) {
	(void)prop; (void)data;
	if(screenshot_visible()) return;
	gboolean focused=gtk_window_is_active(GTK_WINDOW(window));
	map_hud_arcade_focus(focused);
	map_hud_allow_route(focused && home_visible && map_animation!=MAP_ANIMATION_OFF);
	if (!focused) {
		theme_switcher_cancel();
		// The folder chooser takes focus; the board waits for its answer.
		if(!wallpaper_picker_browsing()) wallpaper_picker_cancel();
		theme_held_key=0;
		meta_held=0;
		cancel_fleet_press();
		map_hud_window_cancel();
		if (slash_open) close_slash();
		close_coordinator();
		if(picker_mouse) dismiss_window_picker(0);
		card_menu_close();
		if(media_keys)media_player_close();
		arcade_entry_held=arcade_escape_held=FALSE;
		arcade_keys_held=shortcut_held=number_held=0;
		settings_comma_held=settings_escape_held=FALSE;
		planet_key_held=0;
	}
}

static unsigned modal_shortcut(guint key) {
	switch(gdk_keyval_to_lower(key)) {
	case GDK_KEY_r: return 4;
	case GDK_KEY_n: return 8;
	case GDK_KEY_l: return 16;
	case GDK_KEY_d: return 32;
	default: return 0;
	}
}

static gboolean editing_input(void) {
	for(GtkWidget *w=gtk_window_get_focus(window);w;w=gtk_widget_get_parent(w))
		if (GTK_IS_EDITABLE(w) || GTK_IS_TEXT_VIEW(w)) return TRUE;
	return FALSE;
}

// What the Home guide should list: the selection's keys, or the daily ones.
static int home_guide_context(void) {
	const char *selected=map_hud_selected();
	return (selected && *selected?HOME_GUIDE_SHIP:0)|(coordinator_preview_widget()?HOME_GUIDE_COMMS:0);
}

// A selection made inside the map re-lays the guide once, after the caller returns.
static guint guide_refresh;
static gboolean refresh_home_guide(gpointer unused) {
	(void)unused;
	guide_refresh=0;
	update_dock();
	return G_SOURCE_REMOVE;
}
static void map_selection_changed(void) {
	if(!guide_refresh) guide_refresh=g_idle_add(refresh_home_guide,NULL);
}

static gboolean home_fleet_pointer(void) {
	return home_visible && enabled && gtk_window_is_active(window) && !expanded && !turn_back_target &&
		!theme_switcher_visible() && !wallpaper_picker_visible() &&
		!slash_open && (coordinator_preview_visible()?home_split_comms():!editing_input()) && !relay_target &&
		!notice_log_visible() && !mission_log_visible() && !systems_board_visible() && !readout_board_shown() &&
		!screenshot_visible() && !picker_serial && !node_switcher_visible() && !node_volume_keys && !media_keys && !tray_keys;
}

static gboolean home_fleet_input(void) {
	return home_fleet_pointer() && !coordinator_preview_visible();
}

static gboolean start_arcade(void) {
	if(!map_hud_arcade_start()) return FALSE;
	close_slash();
	update_dock();
	cancel_fleet_press();
	map_hud_allow_route(FALSE);
	return TRUE;
}

static void theme_closed(void) {
	return_keys();
	update_dock();
	panelWallpaperBoardsClosed();
}

static void wallpaper_closed(void) {
	return_keys();
	update_dock();
	panelWallpaperBoardsClosed();
}

// Static slides dissolve only while both Motion and GTK animations are on.
int panel_wallpaper_fade_ms(void) {
	gboolean animate=TRUE;
	g_object_get(gtk_settings_get_default(),"gtk-enable-animations",&animate,NULL);
	return animate && map_animation!=MAP_ANIMATION_OFF?240:0;
}

void panel_refresh_theme_availability(void) {
	update_dock();
}

// IM-2 and IM-3: Meta + key reaches the shell in every view, also from a
// text field, and the key that opened a surface closes it. Over an app in a
// Node the WM delivers the opening chord; once a shell surface holds the
// keyboard, and always on Home, the chord arrives here.
static gboolean shell_meta_key(guint key) {
	guint lower=gdk_keyval_to_lower(key);
	if(lower!=GDK_KEY_slash && lower!=GDK_KEY_question && lower!=GDK_KEY_n && lower!=GDK_KEY_comma && lower!=GDK_KEY_c)
		return FALSE;
	gboolean in_node=node_dock_shown();
	if((!enabled && !in_node) || relay_target || turn_back_target || map_hud_arcade_active()) return FALSE;
	if(meta_held==lower) return TRUE; // Auto-repeat must not toggle again.
	meta_held=lower;
	switch(lower) {
	case GDK_KEY_slash:
		if(slash_open) close_slash();
		else if(in_node || home_visible) open_slash(in_node);
		break;
	case GDK_KEY_question:
		if(slash_open) close_slash();
		else if(in_node || home_visible) open_slash_with(in_node,"help");
		break;
	case GDK_KEY_n:
		if(!notice_log_close()) invoke_command("notices");
		break;
	case GDK_KEY_comma:
		if(map_settings_active) cancel_map_settings(NULL,NULL);
		else if(dock_settings_open) dock_cancel(NULL,NULL);
		else if(node_settings && gtk_widget_get_visible(node_settings)) node_settings_close();
		else invoke_command("settings");
		break;
	default:
		if(coordinator_preview_visible()) close_coordinator();
		else if(coordinator_preview_widget()) invoke_command("comms");
	}
	return TRUE;
}

static gboolean shell_key_repeat(GtkEventControllerKey *keys,guint key,guint code,GdkModifierType mods,gpointer data) {
	(void)keys;(void)code;(void)data;
	guint lower=gdk_keyval_to_lower(key);
	// Shift is part of ?, and no other modifier may join Meta.
	if((mods&(GDK_SUPER_MASK|GDK_META_MASK|GDK_HYPER_MASK)) && !(mods&(GDK_CONTROL_MASK|GDK_ALT_MASK)) &&
			(!(mods&GDK_SHIFT_MASK) || key==GDK_KEY_question) &&
			!theme_switcher_visible() && !wallpaper_picker_visible() && !screenshot_visible() && shell_meta_key(key)) return TRUE;
	if(theme_held_key && theme_held_key==lower) return TRUE;
	if(wallpaper_picker_visible()) {
		gboolean handled=wallpaper_picker_key(key,mods);
		if(handled && (lower==GDK_KEY_b || key==GDK_KEY_Escape || key==GDK_KEY_Return || key==GDK_KEY_KP_Enter))
			theme_held_key=lower;
		return handled;
	}
	if(theme_switcher_visible()) {
		gboolean handled=theme_switcher_key(key,mods);
		if(handled && (lower==GDK_KEY_t || key==GDK_KEY_Escape || key==GDK_KEY_Return || key==GDK_KEY_KP_Enter))
			theme_held_key=lower;
		return handled;
	}
	if(turn_back_target) {
		if(key==GDK_KEY_Escape) close_turn_back();
		else if(key==GDK_KEY_Tab || key==GDK_KEY_ISO_Left_Tab ||
				key==GDK_KEY_Left || key==GDK_KEY_Right) {
			// The modal handles navigation before GTK's default focus traversal.
			gtk_window_set_focus_visible(window,TRUE);
			if(!turn_back_pending) gtk_widget_grab_focus(
				gtk_widget_has_focus(turn_back_cancel)?turn_back_delete:turn_back_cancel);
		} else if(key==GDK_KEY_Return || key==GDK_KEY_KP_Enter || key==GDK_KEY_space) return FALSE;
		return TRUE;
	}
	if(screenshot_visible()) return screenshot_key(key,mods);
	if((settings_comma_held && key==GDK_KEY_comma) || (planet_key_held && key==planet_key_held)) return TRUE;
	if(goal_map_has_focus()) return FALSE;
	// Resolve the Home target before a dock widget handles Tab or Enter.
	if(!home_fleet_input()) return FALSE;
	// Tab walks the fleet, then the devices, then the dock. While a dock
	// control has focus Tab is the dock's; the map ring starts again once
	// focus has left it.
	gboolean tab=key==GDK_KEY_Tab || key==GDK_KEY_ISO_Left_Tab;
	GtkWidget *focused=gtk_window_get_focus(window);
	if(tab && focused && dock && gtk_widget_is_ancestor(focused,dock)) return FALSE;
	if(!map_hud_device_key(key,mods)) return FALSE;
	if(tab) panelGoalMapContact((char *)map_hud_selected());
	if(key==GDK_KEY_Escape || key==GDK_KEY_Return || key==GDK_KEY_KP_Enter || key==GDK_KEY_space)
		planet_key_held=key;
	return TRUE;
}

static gboolean key_pressed(GtkEventControllerKey *keys, guint key, guint code,
		GdkModifierType mods, gpointer data) {
	(void)keys; (void)code; (void)data;
	if(screenshot_visible() || theme_switcher_visible() || wallpaper_picker_visible()) return FALSE;
	const GdkModifierType commands=GDK_SHIFT_MASK|GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK|GDK_META_MASK|GDK_HYPER_MASK;
	guint lower=gdk_keyval_to_lower(key);
	if(goal_map_has_focus()) {
		if(key==GDK_KEY_Escape && goal_map_escape()) return TRUE;
		if(key==GDK_KEY_Return || key==GDK_KEY_KP_Enter || key==GDK_KEY_space ||
				key==GDK_KEY_Tab || key==GDK_KEY_ISO_Left_Tab) return FALSE;
	}
	if(lower==GDK_KEY_o && !(mods & commands) && home_fleet_input() && goal_map_focus()) return TRUE;
	if(coordinator_preview_visible()) {
		if(key==GDK_KEY_Escape) {
			if(coordinator_preview_composing()) return FALSE;
			if(coordinator_preview_close_choice()) return TRUE;
			close_coordinator();
			return TRUE;
		}
		if(key==GDK_KEY_c && !(mods & commands) && home_visible && !editing_input()) {
			close_coordinator();
			return TRUE;
		}
		if(key==GDK_KEY_slash && !(mods & commands) && home_visible && !editing_input()) {
			open_slash(FALSE);
			return TRUE;
		}
		return FALSE;
	}
	if(notice_log_visible() && (lower==GDK_KEY_w || lower==GDK_KEY_a)) return FALSE;
	// The Mission Log owns its day keys and Escape; L, its opener, closes it too.
	if(mission_log_visible() && (lower==GDK_KEY_a || lower==GDK_KEY_d || key==GDK_KEY_Left ||
			key==GDK_KEY_Right || key==GDK_KEY_Escape || lower==GDK_KEY_l)) return FALSE;
	// The calendar owns its month keys, so D does not open Systems.
	if(readout_board_shown()==READOUT_BOARD_CALENDAR && (lower==GDK_KEY_a || lower==GDK_KEY_d ||
			key==GDK_KEY_Left || key==GDK_KEY_Right)) return FALSE;
	unsigned game_bit=map_arcade_key_bit(key);
	if (map_hud_arcade_active()) {
		if (mods & commands) return FALSE;
		if (key==GDK_KEY_Escape) {
			arcade_escape_held=TRUE;
			map_hud_arcade_stop();
			update_dock();
			map_hud_allow_route(map_animation!=MAP_ANIMATION_OFF);
		} else if(game_bit) {
			arcade_keys_held|=game_bit;
			map_hud_arcade_key(key,TRUE);
		}
		return TRUE;
	}
	// Auto-repeat from an arcade press cannot pan/deselect the restored Map.
	if ((key==GDK_KEY_Escape && arcade_escape_held) ||
	    (game_bit && (arcade_keys_held&game_bit)) ||
	    (lower==GDK_KEY_g && arcade_entry_held)) return TRUE;
	if(lower==GDK_KEY_t && !(mods & commands) && home_fleet_input() && map_pointer_theme_available() &&
			theme_switcher_open()) {
		theme_held_key=lower;
		cancel_fleet_press();
		map_hud_window_cancel();
		gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
		update_dock();
		return TRUE;
	}
	if(lower==GDK_KEY_b && !(mods & commands) && home_fleet_input() && wallpaper_picker_open()) {
		theme_held_key=lower;
		cancel_fleet_press();
		map_hud_window_cancel();
		gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
		update_dock();
		return TRUE;
	}
	if(key==GDK_KEY_g && !(mods & commands) && home_fleet_input() && start_arcade()) {
		arcade_entry_held=TRUE;
		return TRUE;
	}
	if(key==GDK_KEY_c && !(mods & commands) && home_fleet_input() && coordinator_preview_widget())
		return open_coordinator("");
	if (relay_target && home_visible) {
		if(key==GDK_KEY_Escape && !(mods & commands) && !relay_revealing)
			cancel_connect_relay();
		return TRUE;
	}
	if(dock_settings_open && !settings_close_id && gtk_widget_get_visible(home_settings_body)) {
		// Alt+S, G and Q reach fields on any section, not only the shown one.
		if((mods & commands)==GDK_ALT_MASK && (lower==GDK_KEY_s || lower==GDK_KEY_g || lower==GDK_KEY_q)) {
			GtkWidget *field=lower==GDK_KEY_s?cursor_size_input:lower==GDK_KEY_g?dock_gap_input:quiet_cpu_input;
			home_settings_show(lower==GDK_KEY_q?"load":"layout");
			if(gtk_widget_is_sensitive(field)) gtk_widget_grab_focus(field);
			return TRUE;
		}
		if((key==GDK_KEY_bracketleft || key==GDK_KEY_bracketright) && !(mods & commands) && !editing_input()) {
			home_settings_page_step(key==GDK_KEY_bracketright?1:-1);
			return TRUE;
		}
	}
	if (key==GDK_KEY_comma && !(mods & commands)) {
		if (editing_input()) return FALSE;
		if (map_settings_active) {
			settings_comma_held=TRUE;
			cancel_map_settings(NULL,NULL);
			return TRUE;
		}
		if (enabled && home_visible && gtk_window_is_active(window) &&
				!slash_open && (!expanded || dock_settings_open)) {
			settings_comma_held=TRUE;
			if(dock_settings_open) dock_cancel(NULL,NULL);
			else invoke_command("settings");
			return TRUE;
		}
	}
	if (key==GDK_KEY_Escape && !(mods & commands)) {
		if (settings_escape_held) return TRUE;
		if (window_rules_escape()) {settings_escape_held=TRUE;return TRUE;}
		if (map_settings_active || dock_settings_open) {
			settings_escape_held=TRUE;
			if(map_settings_active) cancel_map_settings(NULL,NULL); else dock_cancel(NULL,NULL);
			return TRUE;
		}
	}
	if(card_menu_key(key,mods)) return TRUE;
	if(picker_mouse && (mods & commands)==GDK_SHIFT_MASK && key==GDK_KEY_F10 && picker_card_menu()) return TRUE;
	if(picker_mouse && !(mods & commands) && picker_key(key)) return TRUE;
	if (key == GDK_KEY_Escape) {
		if(node_settings && gtk_widget_get_visible(node_settings)) {node_settings_close();return TRUE;}
		if(system_tray_close())return TRUE;
		if(media_player_close())return TRUE;
		if(node_volume_close())return TRUE;
		if(readout_board_close())return TRUE;
		if(notice_log_close()) return TRUE;
		if(slash_open) {if(slash_ui_composing()) return FALSE;close_slash();return TRUE;}
		if(expanded) {set_expanded(FALSE);return TRUE;}
		if(home_fleet_input() && !(mods & commands)) return map_hud_deselect();
		return FALSE;
	}
	if(key==GDK_KEY_slash && !(mods & commands) && enabled && !expanded && !editing_input() &&
			home_visible) {
		open_slash(FALSE);
		return TRUE;
	}
	// ? lists the commands and keys of this view.
	if(key==GDK_KEY_question && !(mods & (commands&~GDK_SHIFT_MASK)) && enabled && !expanded && !editing_input() &&
			home_visible) {
		open_slash_with(FALSE,"help");
		return TRUE;
	}
	unsigned shortcut=modal_shortcut(key);
	if (shortcut==32) {
		// D opens the Systems board on focused Home.
		if (!enabled || !home_visible || !gtk_window_is_active(window) ||
				expanded ||
				slash_open || editing_input() || (mods & commands)) return FALSE;
		if (!(shortcut_held&shortcut)) {
			shortcut_held|=shortcut;
			invoke_command("systems");
		}
		return TRUE;
	}
	if (shortcut==16) {
		// L toggles the Mission Log on focused Home, like N for notices.
		if(mission_log_visible() && gtk_window_is_active(window) && !(mods & commands)) {
			if(!(shortcut_held&shortcut)){shortcut_held|=shortcut;mission_log_dismiss();}
			return TRUE;
		}
		if (!enabled || !home_visible || !gtk_window_is_active(window) ||
				expanded ||
				slash_open || editing_input() || (mods & commands)) return FALSE;
		if (!(shortcut_held&shortcut)) {
			shortcut_held|=shortcut;
			invoke_command("missions");
		}
		return TRUE;
	}
	if (shortcut==8) {
		if(notice_log_visible() && gtk_window_is_active(window) && !(mods & commands)) {
			if(!(shortcut_held&shortcut)){shortcut_held|=shortcut;notice_log_close();}
			return TRUE;
		}
		if (!enabled || !home_visible || !gtk_window_is_active(window) ||
				expanded ||
				slash_open || editing_input() || (mods & commands)) return FALSE;
		if (!(shortcut_held&shortcut)) {
			shortcut_held|=shortcut;
			invoke_command("notices");
		}
		return TRUE;
	}
	if (shortcut==4) {
		if (!enabled || !home_visible || !gtk_window_is_active(window) || expanded ||
				slash_open || editing_input() ||
				(mods & (GDK_SHIFT_MASK|GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK|GDK_META_MASK|GDK_HYPER_MASK))) return FALSE;
		if (!(shortcut_held&shortcut)) {
			shortcut_held|=shortcut;
			invoke_command("settings reload");
		}
		return TRUE;
	}
	if (!home_fleet_input()) return FALSE;
	if ((key==GDK_KEY_Return || key==GDK_KEY_KP_Enter) && !(mods & commands)) {
		connect_map_selection(map_hud_selected());
		return TRUE;
	}
	if (key>=GDK_KEY_1 && key<=GDK_KEY_9 &&
			!(mods & (GDK_SHIFT_MASK|GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK|GDK_META_MASK|GDK_HYPER_MASK)) &&
			!editing_input()) {
		unsigned bit=1u<<(key-GDK_KEY_1);
		if (!(number_held&bit)) {
			number_held|=bit;
			enter_numbered_node((uint32_t)(key-GDK_KEY_1)+1);
		}
		return TRUE;
	}
	return FALSE;
}

static void key_released(GtkEventControllerKey *keys,guint key,guint code,
		GdkModifierType mods,gpointer data) {
	(void)keys; (void)code; (void)mods; (void)data;
	if(gdk_keyval_to_lower(key)==theme_held_key) theme_held_key=0;
	if(gdk_keyval_to_lower(key)==meta_held || key==GDK_KEY_Super_L || key==GDK_KEY_Super_R) meta_held=0;
	if(key==GDK_KEY_Escape) arcade_escape_held=settings_escape_held=FALSE;
	if(key==planet_key_held) planet_key_held=0;
	if(key==GDK_KEY_comma) settings_comma_held=FALSE;
	if(gdk_keyval_to_lower(key)==GDK_KEY_g) arcade_entry_held=FALSE;
	arcade_keys_held&=~map_arcade_key_bit(key);
	map_hud_arcade_key(key,FALSE);
	shortcut_held&=~modal_shortcut(key);
	if(key>=GDK_KEY_1 && key<=GDK_KEY_9) number_held&=~(1u<<(key-GDK_KEY_1));

}

static void submit(GtkWidget *widget, gpointer data) {
	int op = GPOINTER_TO_INT(data);
	if (op == 0) {
		return_keys();
		return;
	}
	if (!enabled) {
		return;
	}
	const char *node = op == 1 ? gtk_editable_get_text(GTK_EDITABLE(entry)) : selected(nodes);
	const char *ref = selected(windows);
	if (op >= 8 && op <= 11) {
		node = current_node;
	}
	if (((op == 1 || op == 2 || op == 3) && (node == NULL || !*node)) ||
			(op == 2 && ref == NULL)) {
		return;
	}
	if(op==3) {connect_to_node(node);return;}
	// Release the toolkit's keyboard target; the compositor preserves or
	// reconciles the application's own focus through the existing WM path.
	char *a = g_strdup(node == NULL ? "" : node);
	char *b = g_strdup(ref == NULL ? "" : ref);
	return_keys();
	panelAction(op, a, b);
	g_free(a);
	g_free(b);
}

static void build_list(GtkWidget *list, const char *rows, gboolean composite) {
	char *previous = g_strdup(selected(list));
	GtkWidget *child;
	while ((child = gtk_widget_get_first_child(list)) != NULL) {
		gtk_list_box_remove(GTK_LIST_BOX(list), child);
	}
	char **lines = g_strsplit(rows, "\n", -1);
	for (int i = 0; lines[i] != NULL; ++i) {
		char *key = lines[i], *label = lines[i];
		if (!*key) {
			continue;
		}
		if (composite) {
			char *sep = strchr(key, '\t');
			if (sep == NULL) {
				continue;
			}
			*sep = 0;
			label = sep + 1;
		}
		GtkWidget *row = gtk_list_box_row_new();
		GtkWidget *body = gtk_label_new(label);
		gtk_label_set_xalign(GTK_LABEL(body), 0);
		gtk_label_set_ellipsize(GTK_LABEL(body), PANGO_ELLIPSIZE_END);
		gtk_widget_set_margin_start(body, 6);
		gtk_widget_set_margin_end(body, 6);
		gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), body);
		g_object_set_data_full(G_OBJECT(row), "key", g_strdup(key), g_free);
		gtk_list_box_append(GTK_LIST_BOX(list), row);
		if (previous != NULL && strcmp(previous, key) == 0) {
			gtk_list_box_select_row(GTK_LIST_BOX(list), GTK_LIST_BOX_ROW(row));
		}
	}
	g_strfreev(lines);
	g_free(previous);
}

static void free_update(struct update *u) {
	if (u != NULL) {
		g_free(u->view); g_free(u->message); g_free(u->nodes); g_free(u->windows);
		g_free(u->node); g_free(u->mode); g_free(u->profiles); g_free(u->mapped_windows);
		g_free(u);
	}
}

static void announce_view_motion(void) {
	gboolean animate=TRUE;
	g_object_get(gtk_widget_get_settings(GTK_WIDGET(window)),"gtk-enable-animations",&animate,NULL);
	panel_view_motion(animate && map_animation!=MAP_ANIMATION_OFF);
}

// Tell the compositor which ship this view opens from, or closed into.
static void announce_view(void) {
	const char *name=home_visible?last_connected:default_node?"":current_node;
	double x=0,y=0,radius=0;
	if(!map_hud_ship(name,&x,&y,&radius)) x=y=radius=0;
	announce_view_motion();
	panel_view_anchor(home_visible,x,y,radius,map_hud_order(name));
}

static gboolean apply_update(gpointer data) {
	g_mutex_lock(&update_lock);
	struct update *u = queued;
	queued = NULL;
	update_scheduled = FALSE;
	g_mutex_unlock(&update_lock);
	gtk_label_set_text(GTK_LABEL(title), u->view);
	gtk_label_set_text(GTK_LABEL(status),u->message);
	gboolean nodes_changed=g_strcmp0(last_nodes,u->nodes)!=0;
	if (nodes_changed) {
		g_free(last_nodes);
		last_nodes = g_strdup(u->nodes);
		build_list(nodes, u->nodes, FALSE);
	}
	if (g_strcmp0(last_windows, u->windows) != 0) {
		g_free(last_windows);
		last_windows = g_strdup(u->windows);
		build_list(windows, u->windows, TRUE);
	}
	enabled = u->enabled;
	desktop_ready = u->ready;
	gboolean was_home=home_visible;
	home_visible=u->home;
	g_atomic_int_set(&reactor_home,home_visible);
	gboolean node_changed=default_node!=(u->default_node!=0) ||
		g_strcmp0(current_node?current_node:"",u->node)!=0;
	gboolean entered_node=node_changed && (*u->node || u->default_node);
	if(node_changed || was_home!=home_visible) close_coordinator();
	if(slash_open && slash_in_node && node_changed) close_slash();
	default_node=u->default_node;
	g_free(current_node);
	g_free(current_mode);
	current_node = g_strdup(u->node);
	if(node_changed) sync_node_reactor();
	if(entered_node || (node_changed && notice_log_keys))notice_log_dismiss(TRUE);
	notice_context(*current_node?current_node:default_node?"@default":"@home",saved_toast_mode);
	panelSilentView(*current_node?current_node:default_node?"@default":"@home");
	panelNodeEntered(*current_node && !default_node?current_node:"");
	panel_redraw_node_bell();
	current_mode = g_strdup(u->mode);
	if(entered_node) {
		g_free(last_connected);
		last_connected=g_strdup(u->node);
	}
	if (relay_target) {
		if (!home_visible || !u->ready || u->connect_failed==relay_token) {
			if(u->connect_failed==relay_token && home_visible)
				g_warning("Map connection: %s",u->message);
			cancel_connect_relay();
		} else if(!relay_acknowledged && u->prepared_relay==relay_token) {
			relay_acknowledged=TRUE;
			map_hud_relay_ack();
		}
	}
	if (entered_node || (was_home && !home_visible)) {
		cancel_fleet_press();
		close_slash();
		if(expanded) set_expanded(FALSE);
	}
	if(was_home!=home_visible) {
		panelCommsWatch(home_visible);
		number_held=0;
	}
	map_hud_update(u->nodes,u->node,u->profiles,home_visible,home_visible);
	if(nodes_changed) slash_ui_nodes(last_nodes);
	if(!was_home && home_visible) {
		map_hud_open_effect(map_animation);
		if(skip_home_intro) {
			skip_home_intro=FALSE;
			map_hud_finish_effect();
		}
		if(last_connected && (*last_connected || default_node_enabled)) map_hud_restore_selection(last_connected);
		map_hud_returned_from(last_connected);
	}
	if(!showing || node_changed || was_home!=home_visible) announce_view();
	map_hud_allow_route(home_visible && gtk_window_is_active(window) && map_animation!=MAP_ANIMATION_OFF);
	map_hud_pin_membership(u->mapped_windows);
	media_player_context(home_visible,default_node?"@default":*current_node?current_node:NULL);
	refresh_actions();
	update_dock();
	if (!showing && enabled) {
		showing = TRUE;
		gtk_window_present(window);
		schedule_region();
	}
	free_update(u);
	return G_SOURCE_REMOVE;
}

void panel_post(const char *view, const char *message, const char *d, const char *w, const char *node, const char *mode, const char *profiles, const char *mapped_windows, int can_submit, int home_on,int default_node_on,int ready,uint64_t connect_failed,uint64_t prepared_relay) {
	struct update *u = g_new(struct update, 1);
	*u = (struct update){ g_strdup(view), g_strdup(message), g_strdup(d), g_strdup(w),
		g_strdup(node), g_strdup(mode), g_strdup(profiles), g_strdup(mapped_windows), can_submit, home_on,default_node_on,ready,connect_failed,prepared_relay };
	g_mutex_lock(&update_lock);
	free_update(queued);
	queued = u;
	if (!update_scheduled) {
		update_scheduled = TRUE;
		g_idle_add(apply_update, NULL);
	}
	g_mutex_unlock(&update_lock);
}

static GtkWidget *button(const char *label, int op, GtkWidget *box) {
	GtkWidget *w = gtk_button_new_with_label(label);
	g_signal_connect(w, "clicked", G_CALLBACK(submit), GINT_TO_POINTER(op));
	gtk_box_append(GTK_BOX(box), w);
	return w;
}

static GtkWidget *list_column(GtkWidget *box, const char *heading) {
	GtkWidget *column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
	gtk_widget_set_hexpand(column, TRUE);
	gtk_box_append(GTK_BOX(box), column);
	GtkWidget *label = gtk_label_new(heading);
	gtk_widget_add_css_class(label,"shell-readout");
	gtk_label_set_xalign(GTK_LABEL(label), 0);
	gtk_box_append(GTK_BOX(column), label);
	GtkWidget *scroll = gtk_scrolled_window_new();
	gtk_widget_set_size_request(scroll, 140, 72);
	gtk_widget_set_vexpand(scroll, TRUE);
	gtk_scrolled_window_set_has_frame(GTK_SCROLLED_WINDOW(scroll), TRUE);
	gtk_box_append(GTK_BOX(column), scroll);
	GtkWidget *list = gtk_list_box_new();
	g_signal_connect(list, "row-selected", G_CALLBACK(list_changed), NULL);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
	return list;
}

static gboolean close_window(GtkWindow *w, gpointer data) {
	cancel_connect_relay();
	return_keys();
	g_main_loop_quit(loop);
	return FALSE;
}

static gboolean valid_map_color(const char *color) {
	size_t length = strlen(color);
	if (length != 7 || color[0] != '#') return FALSE;
	for (size_t i = 1; i < length; ++i)
		if (!g_ascii_isxdigit(color[i])) return FALSE;
	return TRUE;
}

static int selected_map_animation(void) {
	if (!gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(map_motion_input))) return MAP_ANIMATION_OFF;
	// Preserve either enabled value from older camera preferences.
	return MAX(saved_map.animation,MAP_ANIMATION_ON);
}

static void apply_map_settings(const struct panel_map_settings *settings) {
	gboolean animate=TRUE;
	g_object_get(gtk_widget_get_settings(GTK_WIDGET(window)),"gtk-enable-animations",&animate,NULL);
	map_animation=animate?settings->animation:MAP_ANIMATION_OFF;
	tray_corner=settings->tray_corner;
	map_hud_motion(map_animation);
	announce_view_motion();
	map_hud_set_preferences(settings->outer,settings->inner,settings->background,
		settings->background_color,settings->fleet_size,settings->ship_mode,settings->max_fps);
	map_hud_allow_route(home_visible && gtk_window_is_active(window) && map_animation!=MAP_ANIMATION_OFF);
	map_hud_show_fps(settings->show_fps!=0);
}

static int selected_map_choice(GtkWidget *const *buttons,size_t count,int fallback) {
	for(size_t i=0;i<count;i++)
		if(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(buttons[i]))) return i;
	return fallback;
}

static struct panel_map_settings map_settings_from_controls(void) {
	struct panel_map_settings settings=saved_map;
	settings.outer=gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(map_outer_input));
	settings.inner=gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(map_inner_input));
	settings.background=selected_map_choice(map_background_inputs,G_N_ELEMENTS(map_background_inputs),saved_map.background);
	settings.ship_mode=selected_map_choice(map_ship_inputs,G_N_ELEMENTS(map_ship_inputs),saved_map.ship_mode);
	settings.animation=selected_map_animation();
	settings.show_fps=gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(map_fps_input));
	settings.tray_corner=gtk_drop_down_get_selected(GTK_DROP_DOWN(map_tray_input));
	settings.fleet_size=(int)lround(gtk_range_get_value(GTK_RANGE(map_size_input)));
	guint fps=gtk_drop_down_get_selected(GTK_DROP_DOWN(map_max_fps_input));
	if(fps<G_N_ELEMENTS(map_fps_limits)) settings.max_fps=map_fps_limits[fps];
	const char *color=gtk_editable_get_text(GTK_EDITABLE(map_color_input));
	if(valid_map_color(color)) g_strlcpy(settings.background_color,color,sizeof settings.background_color);
	return settings;
}

static void preview_map_settings(GtkWidget *widget,gpointer data) {
	(void)widget;(void)data;
	if(!map_settings_active || settings_populating) return;
	struct panel_map_settings settings=map_settings_from_controls();
	gboolean show_color=settings.background==MAP_BACKGROUND_COLOR;
	const char *color=gtk_editable_get_text(GTK_EDITABLE(map_color_input));
	gboolean valid=!show_color || valid_map_color(color);
	gtk_widget_set_visible(map_color_label,show_color);
	gtk_widget_set_visible(map_color_row,show_color);
	gtk_widget_queue_draw(map_color_swatch);
	gtk_widget_set_sensitive(map_settings_save,valid);
	gtk_label_set_text(GTK_LABEL(map_settings_note),valid?"":"Enter a background color as #RRGGBB.");
	gtk_widget_set_visible(map_settings_note,!valid);
	analog_button_label(map_motion_input,settings.animation?"On":"Off");
	analog_button_label(map_fps_input,settings.show_fps?"On":"Off");
	apply_map_settings(&settings);
	update_dock();
}

static void preview_map_dropdown(GObject *object,GParamSpec *property,gpointer data) {
	(void)object;(void)property;(void)data;
	preview_map_settings(NULL,NULL);
}

static void preview_map_choice(GtkToggleButton *button,gpointer unused) {
	(void)unused;
	if(gtk_toggle_button_get_active(button)) preview_map_settings(NULL,NULL);
}

void panel_set_map_settings(const struct panel_map_settings *settings,const struct panel_map_settings *defaults,
		int max_outer,int max_inner,int min_fleet_size,int max_fleet_size) {
	saved_map=*settings;
	default_map=*defaults;
	gtk_spin_button_set_range(GTK_SPIN_BUTTON(map_outer_input),0,max_outer);
	gtk_spin_button_set_range(GTK_SPIN_BUTTON(map_inner_input),0,max_inner);
	gtk_range_set_range(GTK_RANGE(map_size_input),min_fleet_size,max_fleet_size);
	apply_map_settings(&saved_map);
	update_dock();
}

static void populate_map_settings(const struct panel_map_settings *settings) {
	settings_populating=TRUE;
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(map_outer_input),settings->outer);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(map_inner_input),settings->inner);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(map_background_inputs[settings->background]),TRUE);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(map_ship_inputs[settings->ship_mode]),TRUE);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(map_motion_input),settings->animation!=MAP_ANIMATION_OFF);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(map_fps_input),settings->show_fps!=0);
	gtk_drop_down_set_selected(GTK_DROP_DOWN(map_tray_input),settings->tray_corner);
	gtk_editable_set_text(GTK_EDITABLE(map_color_input),settings->background_color);
	gtk_range_set_value(GTK_RANGE(map_size_input),settings->fleet_size);
	for(guint i=0;i<G_N_ELEMENTS(map_fps_limits);i++)
		if(map_fps_limits[i]==settings->max_fps) gtk_drop_down_set_selected(GTK_DROP_DOWN(map_max_fps_input),i);
	settings_populating=FALSE;
}

static void open_map_settings(GtkButton *button,gpointer data) {
	(void)button;(void)data;
	if(!saved_map.background_color[0]) return;
	map_settings_active=TRUE;
	populate_map_settings(&saved_map);
	gtk_widget_set_visible(normal,FALSE);
	gtk_widget_set_visible(status,FALSE);
	gtk_widget_add_css_class(form,"mothership-settings-surface");
	gtk_widget_add_css_class(form,"shell-settings-positioned");
	gtk_widget_set_overflow(form,GTK_OVERFLOW_HIDDEN);
	settings_motion_open(map_settings_form);
	preview_map_settings(NULL,NULL);
	gtk_widget_grab_focus(form);
	schedule_region();
}

static gboolean finish_settings_close(gpointer data) {
	(void)data;settings_close_id=0;
	set_expanded(FALSE);
	return G_SOURCE_REMOVE;
}
static void animations_changed(GObject *settings,GParamSpec *property,gpointer data) {
	(void)property;(void)data;
	gboolean animate;
	g_object_get(settings,"gtk-enable-animations",&animate,NULL);
	if(!animate && settings_close_id) {
		g_clear_handle_id(&settings_close_id,g_source_remove);
		finish_settings_close(NULL);
	}
	if(!saved_map.background_color[0]) return;
	struct panel_map_settings current=map_settings_active?map_settings_from_controls():saved_map;
	apply_map_settings(&current);
	update_dock();
}
static void request_settings_close(GtkWidget *pane) {
	if(settings_close_id) return;
	if(!gtk_widget_get_mapped(pane) || !settings_motion_allowed(pane)) {
		finish_settings_close(NULL);return;
	}
	gtk_widget_remove_css_class(pane,"settings-enter");
	gtk_widget_remove_css_class(pane,"settings-enter-again");
	gtk_widget_add_css_class(pane,"settings-exit");
	settings_close_id=g_timeout_add(SETTINGS_MOTION_MS+17,finish_settings_close,NULL);
}
static void cancel_map_settings(GtkButton *button, gpointer data) {
	(void)button; (void)data;
	request_settings_close(map_settings_form);
}

static void save_map_settings(GtkButton *button, gpointer data) {
	(void)button; (void)data;
	if(settings_close_id) return;
	gtk_spin_button_update(GTK_SPIN_BUTTON(map_outer_input));
	gtk_spin_button_update(GTK_SPIN_BUTTON(map_inner_input));
	struct panel_map_settings settings=map_settings_from_controls();
	char *error=panelSaveMapSettings(&settings);
	if(error) {
		gtk_label_set_text(GTK_LABEL(map_settings_note),error);
		gtk_widget_set_visible(map_settings_note,TRUE);
		free(error);
		return;
	}
	saved_map=settings;

	request_settings_close(map_settings_form);
}

static GtkWidget *settings_insert(GtkGrid *grid, int row, const char *label, GtkWidget *entry) {
	GtkWidget *name=gtk_label_new_with_mnemonic(label);
	gtk_label_set_mnemonic_widget(GTK_LABEL(name),entry);
	gtk_widget_set_halign(name,GTK_ALIGN_START);
	gtk_widget_set_hexpand(name,TRUE);
	gtk_grid_attach(grid,name,0,row,1,1);
	gtk_widget_set_halign(entry,GTK_ALIGN_END);
	gtk_grid_attach(grid,entry,1,row,1,1);
	return name;
}

static void settings_section(GtkGrid *grid,int row,const char *label) {
	GtkWidget *heading=gtk_label_new(label);
	gtk_widget_set_halign(heading,GTK_ALIGN_START);
	gtk_widget_add_css_class(heading,"shell-settings-section");
	gtk_grid_attach(grid,heading,0,row,2,1);
}

static void reset_map_settings(GtkButton *button,gpointer data) {
	(void)button;(void)data;
	populate_map_settings(&default_map);
	preview_map_settings(NULL,NULL);
}

static void draw_settings_face(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer unused) {
	(void)a;(void)unused;
	if(shell.machined) {
		// Settings are chassis hardware: one machined plate under the form.
		struct shell_point plate[8];
		shell_octagon(plate,1,1,w-2,h-2,MAP_FRAME_CUT);
		shell_metal(cr,plate,8,NULL,0,shell.metal,0,0);
		return;
	}
	map_frame_outline(cr,1,1,w-2,h-2,0);
	shell_ink(cr,shell_mix(shell.well,shell.glass,.7),1);
	cairo_fill(cr);
	GdkRGBA steel=shell_rgba(shell.edge,1);
	map_frame_strokes(cr,1,1,w-2,h-2,&steel);
}

static void add_settings_button(GtkBox *bar) {
	GtkWidget *control = gtk_button_new_with_label("Fleet settings");
	analog_button_style(control,9,5);
	g_signal_connect(control, "clicked", G_CALLBACK(command_clicked), "settings fleet");
	gtk_box_append(bar, control);
}

static void draw_map_color_swatch(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer unused) {
	(void)area;(void)unused;
	GdkRGBA color;
	const char *text=gtk_editable_get_text(GTK_EDITABLE(map_color_input));
	if(!valid_map_color(text)) text=saved_map.background_color;
	if (!text || !gdk_rgba_parse(&color,text)) return;
	double y=(h-20)*.5;
	cairo_move_to(cr,4,y+.5);
	cairo_line_to(cr,w-4,y+.5);cairo_line_to(cr,w-.5,y+4);
	cairo_line_to(cr,w-.5,y+16);cairo_line_to(cr,w-4,y+19.5);
	cairo_line_to(cr,4,y+19.5);cairo_line_to(cr,.5,y+16);
	cairo_line_to(cr,.5,y+4);cairo_close_path(cr);
	cairo_set_source_rgba(cr,color.red,color.green,color.blue,color.alpha);cairo_fill_preserve(cr);
	shell_ink(cr,shell_mix(shell.edge,shell.focus,.1),1);cairo_set_line_width(cr,1);cairo_stroke(cr);
}

static void style_map_stepper(GtkWidget *spin) {
	for(GtkWidget *w=gtk_widget_get_first_child(spin);w;w=gtk_widget_get_next_sibling(w))
		if(GTK_IS_BUTTON(w)) analog_button_style(w,7,4);
}

static GtkWidget *map_setting_choices(GtkWidget **buttons,const char *const *labels,size_t count) {
	GtkWidget *choices=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
	for(size_t i=0;i<count;i++) {
		buttons[i]=gtk_toggle_button_new_with_label(labels[i]);
		analog_button_style(buttons[i],9,5);
		if(i) gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(buttons[i]),GTK_TOGGLE_BUTTON(buttons[0]));
		gtk_box_append(GTK_BOX(choices),buttons[i]);
		g_signal_connect(buttons[i],"toggled",G_CALLBACK(preview_map_choice),NULL);
	}
	return choices;
}

static char *format_fleet_size(GtkScale *scale,double value,gpointer unused) {
	(void)scale;(void)unused;
	return g_strdup_printf("%.0f%%",value);
}

static void init_map_settings(void) {
	map_settings_form=gtk_overlay_new();
	gtk_widget_add_css_class(map_settings_form,"map-settings-motion");
	gtk_widget_set_visible(map_settings_form,FALSE);
	gtk_box_append(GTK_BOX(form),map_settings_form);
	gtk_overlay_set_child(GTK_OVERLAY(map_settings_form),analog_glass_new());
	GtkWidget *content=gtk_box_new(GTK_ORIENTATION_VERTICAL,9);
	gtk_widget_add_css_class(content,"shell-settings-content");
	gtk_overlay_add_overlay(GTK_OVERLAY(map_settings_form),content);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(map_settings_form),content,TRUE);
	gtk_widget_set_vexpand(map_settings_form,TRUE);

	GtkWidget *head=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	GtkWidget *heading=gtk_label_new("FLEET SETTINGS");
	gtk_widget_set_halign(heading,GTK_ALIGN_START);
	gtk_widget_set_hexpand(heading,TRUE);
	gtk_widget_add_css_class(heading,"shell-settings-title");
	gtk_box_append(GTK_BOX(head),heading);
	GtkWidget *comma=gtk_label_new(",");
	gtk_widget_add_css_class(comma,"shell-settings-key");
	gtk_accessible_update_property(GTK_ACCESSIBLE(comma),GTK_ACCESSIBLE_PROPERTY_LABEL,"Comma",-1);
	gtk_box_append(GTK_BOX(head),comma);
	GtkWidget *esc=gtk_button_new_with_label("Esc");
	analog_button_style(esc,9,5);
	gtk_accessible_update_property(GTK_ACCESSIBLE(esc),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Close without saving",-1);
	g_signal_connect(esc,"clicked",G_CALLBACK(cancel_map_settings),NULL);
	gtk_box_append(GTK_BOX(head),esc);
	gtk_box_append(GTK_BOX(content),head);
	gtk_box_append(GTK_BOX(content),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

	GtkWidget *body=gtk_scrolled_window_new();
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(body),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(body),FALSE);
	gtk_widget_add_css_class(body,"home-settings-scroll");
	gtk_widget_set_vexpand(body,TRUE);
	gtk_box_append(GTK_BOX(content),body);
	GtkGrid *grid=GTK_GRID(gtk_grid_new());
	gtk_grid_set_column_spacing(grid,9);
	gtk_grid_set_row_spacing(grid,13);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(body),GTK_WIDGET(grid));
	settings_section(grid,0,"FLEET");
	const char *ship_modes[]={"Docked","Freely"};
	settings_insert(grid,1,"Ship mode",map_setting_choices(map_ship_inputs,ship_modes,G_N_ELEMENTS(ship_modes)));

	map_size_input=gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL,50,150,5);
	gtk_scale_set_digits(GTK_SCALE(map_size_input),0);
	gtk_scale_set_draw_value(GTK_SCALE(map_size_input),TRUE);
	gtk_scale_set_value_pos(GTK_SCALE(map_size_input),GTK_POS_RIGHT);
	gtk_scale_set_format_value_func(GTK_SCALE(map_size_input),format_fleet_size,NULL,NULL);
	gtk_widget_add_css_class(map_size_input,"map-fleet-size");
	gtk_widget_set_size_request(map_size_input,175,-1);
	settings_insert(grid,2,"Fleet size",map_size_input);
	g_signal_connect(map_size_input,"value-changed",G_CALLBACK(preview_map_settings),NULL);

	map_motion_input=gtk_toggle_button_new_with_label("On");
	analog_button_style(map_motion_input,9,5);
	g_signal_connect(map_motion_input,"toggled",G_CALLBACK(preview_map_settings),NULL);
	settings_insert(grid,3,"Motion",map_motion_input);

	gtk_grid_attach(grid,gtk_separator_new(GTK_ORIENTATION_HORIZONTAL),0,4,2,1);
	settings_section(grid,5,"DISPLAY");
	const char *rates[]={"Display refresh","15 FPS","30 FPS","60 FPS","120 FPS",NULL};
	map_max_fps_input=gtk_drop_down_new_from_strings(rates);
	gtk_widget_add_css_class(map_max_fps_input,"map-tray-position");
	settings_insert(grid,6,"Max FPS",map_max_fps_input);
	g_signal_connect(map_max_fps_input,"notify::selected",G_CALLBACK(preview_map_dropdown),NULL);

	const char *backgrounds[]={"Transparent","Blur","Color"};
	GtkWidget *background_row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	GtkWidget *background_label=gtk_label_new("Background");
	gtk_widget_set_halign(background_label,GTK_ALIGN_START);
	gtk_widget_set_hexpand(background_label,TRUE);
	gtk_box_append(GTK_BOX(background_row),background_label);
	gtk_box_append(GTK_BOX(background_row),map_setting_choices(map_background_inputs,backgrounds,G_N_ELEMENTS(backgrounds)));
	gtk_grid_attach(grid,background_row,0,7,2,1);

	map_color_row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	map_color_swatch=gtk_drawing_area_new();
	gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(map_color_swatch),23);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(map_color_swatch),draw_map_color_swatch,NULL,NULL);
	gtk_box_append(GTK_BOX(map_color_row),map_color_swatch);
	map_color_input=gtk_entry_new();
	gtk_entry_set_max_length(GTK_ENTRY(map_color_input),7);
	gtk_editable_set_width_chars(GTK_EDITABLE(map_color_input),8);
	gtk_accessible_update_property(GTK_ACCESSIBLE(map_color_input),GTK_ACCESSIBLE_PROPERTY_LABEL,"Background color",
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Use #RRGGBB",-1);
	gtk_box_append(GTK_BOX(map_color_row),map_color_input);
	map_color_label=settings_insert(grid,8,"Background color",map_color_row);
	gtk_label_set_mnemonic_widget(GTK_LABEL(map_color_label),map_color_input);
	gtk_widget_set_visible(map_color_label,FALSE);
	gtk_widget_set_visible(map_color_row,FALSE);
	g_signal_connect(map_color_input,"changed",G_CALLBACK(preview_map_settings),NULL);

	map_fps_input=gtk_toggle_button_new_with_label("Off");
	analog_button_style(map_fps_input,9,5);
	gtk_accessible_update_property(GTK_ACCESSIBLE(map_fps_input),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Show motion-layer render FPS",-1);
	settings_insert(grid,9,"Show Render FPS",map_fps_input);
	g_signal_connect(map_fps_input,"toggled",G_CALLBACK(preview_map_settings),NULL);

	GtkWidget *frame=gtk_expander_new(NULL);
	GtkWidget *frame_title=gtk_label_new("FRAME");
	gtk_widget_add_css_class(frame_title,"shell-settings-section");
	gtk_expander_set_label_widget(GTK_EXPANDER(frame),frame_title);
	gtk_grid_attach(grid,frame,0,10,2,1);
	GtkGrid *frame_grid=GTK_GRID(gtk_grid_new());
	gtk_grid_set_column_spacing(frame_grid,9);
	gtk_grid_set_row_spacing(frame_grid,10);
	gtk_widget_set_margin_top(GTK_WIDGET(frame_grid),8);
	gtk_expander_set_child(GTK_EXPANDER(frame),GTK_WIDGET(frame_grid));
	map_outer_input=gtk_spin_button_new_with_range(0,1,1);
	map_inner_input=gtk_spin_button_new_with_range(0,1,1);
	style_map_stepper(map_outer_input);style_map_stepper(map_inner_input);
	gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(map_outer_input),TRUE);
	gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(map_inner_input),TRUE);
	gtk_editable_set_width_chars(GTK_EDITABLE(map_outer_input),4);
	gtk_editable_set_width_chars(GTK_EDITABLE(map_inner_input),4);
	settings_insert(frame_grid,0,"Outer margin",map_outer_input);
	settings_insert(frame_grid,1,"Inner padding",map_inner_input);
	g_signal_connect(map_outer_input,"value-changed",G_CALLBACK(preview_map_settings),NULL);
	g_signal_connect(map_inner_input,"value-changed",G_CALLBACK(preview_map_settings),NULL);
	const char *corners[]={"Top right","Top left","Bottom right","Bottom left",NULL};
	map_tray_input=gtk_drop_down_new_from_strings(corners);
	gtk_widget_add_css_class(map_tray_input,"map-tray-position");
	settings_insert(frame_grid,2,"System Tray position",map_tray_input);
	g_signal_connect(map_tray_input,"notify::selected",G_CALLBACK(preview_map_dropdown),NULL);

	map_settings_note=gtk_label_new("");
	gtk_widget_add_css_class(map_settings_note,"shell-settings-hint");
	gtk_label_set_xalign(GTK_LABEL(map_settings_note),0);
	gtk_label_set_wrap(GTK_LABEL(map_settings_note),TRUE);
	gtk_label_set_ellipsize(GTK_LABEL(map_settings_note),PANGO_ELLIPSIZE_END);
	gtk_label_set_lines(GTK_LABEL(map_settings_note),2);
	gtk_widget_set_visible(map_settings_note,FALSE);
	gtk_box_append(GTK_BOX(content),map_settings_note);
	gtk_box_append(GTK_BOX(content),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
	GtkWidget *actions=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,7);
	gtk_box_append(GTK_BOX(content),actions);
	GtkWidget *reset=gtk_button_new_with_label("Reset");
	analog_button_style(reset,9,5);
	gtk_accessible_update_property(GTK_ACCESSIBLE(reset),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Preview defaults. Save to keep them.",-1);
	g_signal_connect(reset,"clicked",G_CALLBACK(reset_map_settings),NULL);
	gtk_box_append(GTK_BOX(actions),reset);
	GtkWidget *spacer=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
	gtk_widget_set_hexpand(spacer,TRUE);gtk_box_append(GTK_BOX(actions),spacer);
	GtkWidget *cancel=gtk_button_new_with_label("Cancel");
	analog_button_style(cancel,9,5);
	g_signal_connect(cancel,"clicked",G_CALLBACK(cancel_map_settings),NULL);
	gtk_box_append(GTK_BOX(actions),cancel);
	map_settings_save=gtk_button_new_with_label("Save");
	analog_button_style(map_settings_save,9,5);
	gtk_widget_add_css_class(map_settings_save,"shell-settings-save");
	g_signal_connect(map_settings_save,"clicked",G_CALLBACK(save_map_settings),NULL);
	gtk_box_append(GTK_BOX(actions),map_settings_save);
}

static void home_tray_visibility(gboolean ready) {
	map_tray_ready=ready;
	update_dock();
}

int panel_home_gap(void) { return home_dock_gap; }
int panel_gap(void) {
	return default_node || (current_node && *current_node)?node_dock_gap:home_dock_gap;
}
// The card height the WM is drawing: the saved one, limited to this output.
static int node_card_height(void) {
	return map_pointer_preview_height_supported()?
		shell_preview_height(saved_node_preview_height,output_height):SHELL_PREVIEW_HEIGHT_DEFAULT;
}
int panel_dock_clear(void) {
	const gboolean node=default_node || (current_node && *current_node);
	return HOME_HEIGHT+panel_gap()+(node?shell_preview_rise(node_card_height()):0);
}

static void update_dock(void) {
	if(!dock) return;
	if(theme_switcher_visible() && (!home_visible || !enabled || expanded || slash_open))
		theme_switcher_cancel();
	if(wallpaper_picker_visible() && (!home_visible || !enabled || expanded || slash_open))
		wallpaper_picker_cancel();
	if(turn_back_target && (!home_visible || !enabled)) close_turn_back();
	map_pointer_fleet_enabled(home_visible,map_hud_outer_margin());
	// Delete completes inline; pending submission must not dismiss Slash.
	gboolean visible=(enabled || slash_open) && !default_node && (!current_node || !*current_node);
	struct map_frame_box frame=map_frame_layout(output_width,output_height,map_hud_outer_margin(),home_dock_gap);
	struct map_frame_box mounted=map_tray_box(frame,tray_corner);
	gboolean has_home_tray=visible && home_visible && map_tray_ready && !relay_target && system_tray_has_items();
	enum map_tray_corner active_corner=has_home_tray && mounted.width>0 &&
		!map_hud_tray_overlaps_pip(mounted)?tray_corner:MAP_TRAY_HIDDEN;
	map_hud_tray_corner(active_corner);

	home_dock_shown=visible;
	if(dock) gtk_widget_set_margin_bottom(dock,panel_gap());
	home_dock_layout(output_width,enabled && !expanded && !slash_open && home_visible);
	home_dock_show_home(visible);
	node_panel_update();
	media_reposition();
	gtk_widget_set_visible(entry_button,!visible && !expanded && enabled && !node_dock_shown());
	gboolean in_node=node_dock_shown();
	if((!visible && !in_node) || expanded || slash_open || relay_target || screenshot_visible())media_player_close();
	if(slash_open && (slash_in_node?!in_node:!visible)) {
		close_slash();
		return;
	}
	notice_top_clearance=active_corner==MAP_TRAY_TOP_LEFT || active_corner==MAP_TRAY_TOP_RIGHT?
		MAX(24,mounted.y+mounted.height+8):24;
	notice_layout(output_width,output_height,home_dock_notice_center(),panel_dock_clear()+16,notice_top_clearance);
	mission_log_layout(output_width,output_height,output_width/2,panel_dock_clear()+16);
	// Leave room for the machined frame even while previewing a glass pack.
	const struct map_frame_box theme_room=map_frame_opening(frame,map_frame_bands(TRUE,tray_corner));
	theme_switcher_layout(MIN(output_width,theme_room.width+8),output_height,
		MAX(panel_dock_clear()+16,output_height-theme_room.y-theme_room.height+8));
	wallpaper_picker_layout(MIN(output_width,theme_room.width+8),output_height,
		MAX(panel_dock_clear()+16,output_height-theme_room.y-theme_room.height+8));
	gboolean split=home_split_comms();
	// Comms lays out in the map: the frame box, or the machined frame's opening.
	const struct map_frame_box map=map_frame_opening(frame,map_frame_bands(shell.machined,active_corner));
	int comms_top=map.y+18;
	if(active_corner==MAP_TRAY_TOP_LEFT && !shell.machined) comms_top+=MAP_TRAY_DEPTH;
	// The Load bay mirrors Comms in the right bay; it is Home scope and needs the split layout.
	int bay_top=map.y+18+(active_corner==MAP_TRAY_TOP_RIGHT && !shell.machined?MAP_TRAY_DEPTH:0);
	// The cap; the case sizes to its rows and names inside it.
	int bay_w=split?MIN(MAX(0,map.width-36-160),CLAMP((int)(output_width*.32),330,560)):0;
	load_bay_layout(map.x+map.width-18,bay_top,bay_w,map.y+map.height-15-bay_top);
	const gboolean bay_room=split && visible && !in_node && !expanded && !relay_target && home_visible;
	if(load_bay_visible() && !bay_room) load_bay_close();
	// A pinned bay opens whenever Home has room, without taking the keys.
	else if(load_bay_pinned() && !load_bay_visible() && bay_room && bay_w>0) load_bay_open(FALSE);
	const int bay_left=load_bay_reserved_left();
	const int map_right=bay_left?bay_left:map.x+map.width-18;
	// A pinned bay is part of Home, so its readout stays unlit; an opened bay lights it.
	home_dock_readout_open(HOME_READOUT_LOAD,readout_board_shown()==READOUT_BOARD_LOAD || (load_bay_visible() && !load_bay_pinned()));
	coordinator_preview_layout(output_width,output_height,map.x+18,comms_top,
		map_right,map.y+map.height-15,split);
	muster_board_layout(map.x+18,comms_top,map.width-36,map.y+map.height-15-comms_top);
	// The roll is Home scope: leaving Home answers Later.
	if(muster_board_visible() && (!visible || in_node)) muster_board_close();
	coordinator_preview_opener(home_visible && visible && !expanded && !slash_open && !relay_target &&
		!coordinator_preview_visible() && !notice_log_visible() && !map_hud_arcade_active());
	map_pointer_comms_map(split && (coordinator_preview_visible() || load_bay_visible()));
	systems_board_layout(output_width,output_height,home_dock_systems_center(),
		panel_dock_clear()+16);
	// Systems is Mothership scope: it never stays open inside a Node.
	if(systems_board_visible() && (expanded || slash_open || !visible || in_node))
		systems_board_close();
	if(!visible || in_node || expanded || slash_open) mission_log_dismiss();
	readout_board_layout(output_width,panel_dock_clear()+16,home_dock_readout_center(HOME_READOUT_LOAD),
		home_dock_readout_center(HOME_READOUT_CLOCK));
	// Readout boards are Home scope: entering a Node closes them.
	if(!visible || in_node || expanded || slash_open || relay_target) readout_board_close();
	if((!visible && !in_node) || expanded || slash_open) notice_log_dismiss(TRUE);
	system_tray_place(output_height,frame,active_corner,settings_motion_allowed(map_settings_form));
	gtk_widget_set_sensitive(system_tray_strip(),enabled && !expanded && !slash_open && !relay_target);
	if(tray_keys && (expanded || slash_open || active_corner==MAP_TRAY_HIDDEN)) system_tray_close();
	if(map_settings_active) {
		int inset,width,height;
		map_hud_settings_room(output_width,output_height,&inset,&width,&height);
		gtk_widget_set_margin_start(form,12);
		gtk_widget_set_halign(form,GTK_ALIGN_END);
		gtk_widget_set_valign(form,GTK_ALIGN_START);
		int offset=active_corner==MAP_TRAY_TOP_RIGHT?MAP_TRAY_DEPTH:0;
		gtk_widget_set_margin_top(form,inset+offset);
		gtk_widget_set_margin_end(form,inset);
		gtk_widget_set_margin_bottom(form,0);
		gtk_widget_set_size_request(form,MIN(482,width),MIN(565,MAX(1,height-offset)));
	} else if(dock_settings_open) {
		// Follow the centered readout and keep the form readable on narrow outputs.
		// From tablet width the rail sits beside the bay, so the plate widens.
		const gboolean narrow=output_width<600;
		home_settings_layout(narrow);
		const int base=output_width>=1024?720:narrow?312:680;
		int width=MIN(MAX(1,output_width-24),MAX(base,home_dock_telemetry_width()));
		gtk_widget_set_halign(form,GTK_ALIGN_CENTER);
		gtk_widget_set_valign(form,GTK_ALIGN_END);
		gtk_widget_set_margin_start(form,12);
		gtk_widget_set_margin_end(form,12);
		gtk_widget_set_margin_top(form,8);
		gtk_widget_set_margin_bottom(form,panel_dock_clear()+16);
		int height=gtk_widget_get_visible(display_settings_body)?300:gtk_widget_get_visible(shortcuts_body)?325:
			gtk_widget_get_visible(home_rules_body)?480:narrow?560:460;
		gtk_widget_set_size_request(form,width,MIN(height,MAX(1,output_height-panel_dock_clear()-24)));
	} else {
		gtk_widget_set_margin_start(form,12);
		gtk_widget_set_halign(form,visible?GTK_ALIGN_CENTER:GTK_ALIGN_END);
		gtk_widget_set_valign(form,GTK_ALIGN_END);
		gtk_widget_set_margin_top(form,8);
		gtk_widget_set_margin_end(form,12);
		gtk_widget_set_margin_bottom(form,visible?panel_dock_clear()+10:12);
		gtk_widget_set_size_request(form,map_settings_active?MIN(482,MAX(1,output_width-24)):450,
			map_settings_active?CLAMP(output_height-125,120,565):-1);
	}
	if(home_guide) {
		int width=home_guide_width(home_dock_width(),home_guide_context());
		int height=width>0?home_guide_height(width,home_guide_context()):0;
		int lift=active_corner==MAP_TRAY_BOTTOM_LEFT?MAP_TRAY_DEPTH:0;
		gboolean show=saved_home_guide && visible && width>0 &&
			output_height>=panel_dock_clear()+16+height+24+lift &&
			!expanded && !slash_open && !theme_switcher_visible() && !wallpaper_picker_visible() &&
			!mission_log_visible() && !notice_log_visible() && !coordinator_preview_visible() && home_visible;
		// Reserve the guide's footprint even while a popup temporarily hides it.
		int guide_space=saved_home_guide && width>0 ? height+2*MAP_PANEL_GAP : 0;
		int start=MAX(home_dock_left(),map_hud_outer_margin()+MAP_PANEL_GAP);
		int left=gtk_widget_get_direction(home_guide)==GTK_TEXT_DIR_RTL ? output_width-start-width : start;
		int comms=coordinator_preview_reserved();
		int board_x=comms?comms+4:map.x+18;
		int board_y=comms_top;
		if(!comms && coordinator_preview_opener_widget() && gtk_widget_get_visible(coordinator_preview_opener_widget())) {
			int h=0;
			gtk_widget_measure(coordinator_preview_opener_widget(),GTK_ORIENTATION_VERTICAL,-1,&h,NULL,NULL,NULL);
			board_y+=MAX(24,h-comms_top)+6;
		}
		int board_bottom=goal_map_layout(home_visible && visible && !expanded && !slash_open &&
			!relay_target && !map_hud_arcade_active() && !turn_back_target && !picker_serial &&
			!mission_log_visible() && !notice_log_visible() && !systems_board_visible() && !readout_board_shown() &&
			!screenshot_visible() && !media_keys && !tray_keys && (!coordinator_preview_visible() || split) &&
			!muster_board_visible(),
			board_x,board_y,map_right,map.y+map.height-15);
		// Ships keep clear of the Muster roll as they do of Comms.
		map_hud_viewport(output_width,output_height,comms?0:guide_space,left,
			comms?0:guide_space?width:0,MAX(comms,muster_board_right()),bay_left,board_bottom);
		if(comms) coordinator_preview_position_detail(map_hud_selected());
		home_guide_wanted=show && !map_hud_arcade_active();
		gtk_widget_set_visible(home_guide,home_guide_wanted && home_dock_home_settled());
		gtk_widget_set_margin_bottom(home_guide,panel_dock_clear()+16+MAP_PANEL_GAP+lift);
		if(show) {
			gtk_widget_set_margin_start(home_guide,start);
			gtk_widget_set_size_request(home_guide,width,height);
			gtk_widget_queue_draw(home_guide);
		}
	}
	slash_ui_fit(output_width,output_height);
	schedule_region();
}

static void viewport_changed(GtkDrawingArea *a,int w,int h,gpointer user) {
	(void)a;(void)user;
	if(output_width==w && output_height==h) return;
	output_width=w;output_height=h;
	update_dock();
}

void panel_refresh_dock_gap_availability(void) {
	gboolean available=map_pointer_dock_gap_available();
	if(dock_gap_input) gtk_widget_set_sensitive(dock_gap_input,available);
	if(available) map_pointer_apply_dock_gap(saved_dock_gap);
	static gboolean preview_height_supported;
	if(preview_height_supported!=map_pointer_preview_height_supported()) {
		preview_height_supported=!preview_height_supported;
		update_dock();
	}
}

void panel_set_saved_dock_gap(int gap) {
	saved_dock_gap=CLAMP(gap,0,SHELL_DOCK_GAP_MAX);
	map_pointer_apply_dock_gap(saved_dock_gap);
}

void panel_dock_gap_changed(int preferred,int effective) {
	if(home_dock_gap==preferred && node_dock_gap==effective) return;
	home_dock_gap=preferred;
	node_dock_gap=effective;
	update_dock();
}

void panel_set_saved_cursor_size(int size) {
	saved_cursor_size=CLAMP(size,CURSOR_SIZE_MIN,CURSOR_SIZE_MAX);
	map_pointer_set_cursor_size(saved_cursor_size);
}
void panel_set_node_preferences(int enabled,int telemetry,int group_by_app,int zoom,int height) {
	saved_node_guide=enabled!=0;
	saved_node_telemetry=telemetry!=0;
	saved_group_by_app=group_by_app!=0;
	map_pointer_group_by_app(saved_group_by_app);
	saved_node_preview_zoom=CLAMP(zoom,NODE_PREVIEW_ZOOM_MIN,NODE_PREVIEW_ZOOM_MAX);
	panel_set_picker_scale(saved_node_preview_zoom);
	saved_node_preview_height=CLAMP(height,SHELL_PREVIEW_HEIGHT_MIN,SHELL_PREVIEW_HEIGHT_MAX);
	panel_set_preview_height(saved_node_preview_height);
	update_dock();
}

static double saved_quiet_cpu=.5;
static int saved_quiet_ram=100;
void panel_set_load_bay(int enabled,double min_cpu,int min_ram) {
	const gboolean unpinned=load_bay_pinned() && !enabled;
	load_bay_set_pinned(enabled!=0);
	saved_quiet_cpu=min_cpu;saved_quiet_ram=min_ram;
	load_bay_set_thresholds(min_cpu,min_ram);
	if(unpinned) load_bay_close();
	if(load_bay_on && !dock_settings_open)
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(load_bay_on),enabled);
	update_dock();
}

void panel_set_home_guide(int enabled) {
	saved_home_guide=enabled!=0;
	if(home_guide_on && !dock_settings_open)
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(home_guide_on),saved_home_guide);
	update_dock();
}

void panel_set_video_enabled(int enabled) {
	saved_video_enabled=enabled!=0;
	if(video_on && !dock_settings_open)
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(video_on),saved_video_enabled);
}

void panel_set_toast_mode(int mode) {
	saved_toast_mode=CLAMP(mode,0,2);
	if(!dock_settings_open) restore_toast_setting();
	notice_context(current_node && *current_node?current_node:default_node?"@default":"@home",saved_toast_mode);
}

static gboolean display_notice(gpointer data) {
	panelShellNotification(data);
	return G_SOURCE_REMOVE;
}
void panel_home_notice(const char *message) {
	g_idle_add_full(G_PRIORITY_DEFAULT,display_notice,g_strdup(message),g_free);
}

struct dock_readout {
	int busy,n,cores[256]; double used,total,rx,tx;
	gboolean network; int health,health_cpu; char time[8],date[8];
};
int panel_reactor_view(void) {
	return g_atomic_int_get(&reactor_home)?1:g_atomic_int_get(&reactor_node_telemetry)?2:0;
}
static void sync_node_reactor(void) {
	double cpu=-1,ram=0;
	gboolean known=current_node && *current_node && !default_node && map_hud_reactor(current_node,&cpu,&ram);
	home_dock_node_reactor(known,cpu,ram);
}
static gboolean render_reactor_sample(gpointer data) {
	map_hud_set_reactors(data);
	sync_node_reactor();
	return G_SOURCE_REMOVE;
}
void panel_reactor_sample(const char *rows) {
	g_idle_add_full(G_PRIORITY_DEFAULT,render_reactor_sample,g_strdup(rows),g_free);
}
static gboolean render_home_sample(gpointer data) {
	struct dock_readout *s=data;
	home_dock_sample(s->busy,s->cores,s->n,s->used,s->total,s->rx,s->tx,s->network,s->health,s->health_cpu,s->time,s->date);
	return G_SOURCE_REMOVE;
}
void panel_home_sample(int busy,const int *cores,int n,double used,double total,
		double rx,double tx,int network,int health,int health_cpu,const char *time,const char *date) {
	struct dock_readout *s=g_new0(struct dock_readout,1);
	s->busy=busy;s->n=CLAMP(n,0,(int)G_N_ELEMENTS(s->cores));
	if(s->n) memcpy(s->cores,cores,s->n*sizeof(int));
	s->used=used;s->total=total;s->rx=rx;s->tx=tx;s->network=network;s->health=health;s->health_cpu=health_cpu;
	g_strlcpy(s->time,time,sizeof s->time);g_strlcpy(s->date,date,sizeof s->date);
	g_idle_add_full(G_PRIORITY_DEFAULT,render_home_sample,s,g_free);
}

static gboolean home_actions_available(void) {
	return enabled && !relay_target && !expanded && !slash_open && home_visible;
}

static void open_slash(gboolean in_node) {
	open_slash_with(in_node,NULL);
}
static void open_slash_with(gboolean in_node,const char *terms) {
	if(expanded || slash_open) return;
	if(in_node && gtk_widget_get_visible(node_settings)) return;
	close_coordinator();
	media_player_close();
	dismiss_window_picker(0);
	notice_log_close();
	node_volume_close();
	slash_open=TRUE;
	slash_in_node=in_node;
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	slash_ui_show_terms(terms);
	update_dock();
}
static void close_turn_back(void) {
	if(!turn_back_target) return;
	g_clear_pointer(&turn_back_target,g_free);
	gtk_widget_set_visible(turn_back_overlay,FALSE);
	return_keys();
	schedule_region();
}
static void turn_back_from_map(const char *name) {
	if(!home_fleet_input() || turn_back_pending) return;
	turn_back_target=g_strdup(name);
	g_autofree char *question=g_strdup_printf("Turn back “%s”?",name);
	gtk_label_set_text(GTK_LABEL(turn_back_title),question);
	gtk_label_set_text(GTK_LABEL(turn_back_status),"This deletes the Node and any saved loadout.");
	gtk_widget_set_sensitive(turn_back_delete,TRUE);
	gtk_widget_set_visible(turn_back_overlay,TRUE);
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	gtk_widget_grab_focus(turn_back_cancel);
	schedule_region();
}
static void turn_back_cancel_clicked(GtkButton *button,gpointer data) {
	(void)button;(void)data;
	close_turn_back();
}
static void turn_back_delete_clicked(GtkButton *button,gpointer data) {
	(void)button;(void)data;
	if(!turn_back_target || turn_back_pending) return;
	turn_back_pending=TRUE;
	gtk_widget_grab_focus(turn_back_cancel);
	gtk_widget_set_sensitive(turn_back_delete,FALSE);
	gtk_label_set_text(GTK_LABEL(turn_back_status),"Deleting Node…");
	panelDeleteNode(turn_back_target,0,1);
}
static gboolean finish_turn_back(gpointer error) {
	turn_back_pending=FALSE;
	if(!turn_back_target) return G_SOURCE_REMOVE;
	if(!error) close_turn_back();
	else gtk_label_set_text(GTK_LABEL(turn_back_status),error);
	return G_SOURCE_REMOVE;
}
void panel_turn_back_result(const char *error) {
	g_idle_add_full(G_PRIORITY_DEFAULT,finish_turn_back,g_strdup(error),g_free);
}
static void init_turn_back(GtkOverlay *shell) {
	turn_back_overlay=gtk_overlay_new();
	GtkWidget *scrim=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
	gtk_widget_add_css_class(scrim,"turn-back-scrim");
	gtk_overlay_set_child(GTK_OVERLAY(turn_back_overlay),scrim);
	GtkWidget *card=turn_back_card=gtk_overlay_new();
	gtk_widget_set_halign(card,GTK_ALIGN_CENTER);
	gtk_widget_set_valign(card,GTK_ALIGN_CENTER);
	gtk_overlay_set_child(GTK_OVERLAY(card),analog_glass_new());
	GtkWidget *body=gtk_box_new(GTK_ORIENTATION_VERTICAL,12);
	gtk_widget_add_css_class(body,"turn-back-body");
	gtk_widget_set_margin_start(body,20);gtk_widget_set_margin_end(body,20);
	gtk_widget_set_margin_top(body,16);gtk_widget_set_margin_bottom(body,16);
	gtk_overlay_add_overlay(GTK_OVERLAY(card),body);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(card),body,TRUE);
	turn_back_title=gtk_label_new(NULL);
	gtk_widget_add_css_class(turn_back_title,"shell-system-title");
	turn_back_status=gtk_label_new(NULL);
	GtkWidget *labels[]={turn_back_title,turn_back_status};
	for(size_t i=0;i<G_N_ELEMENTS(labels);i++) {
		gtk_label_set_xalign(GTK_LABEL(labels[i]),0);
		gtk_label_set_wrap(GTK_LABEL(labels[i]),TRUE);
		gtk_label_set_max_width_chars(GTK_LABEL(labels[i]),38);
		gtk_box_append(GTK_BOX(body),labels[i]);
	}
	GtkWidget *actions=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	gtk_widget_set_halign(actions,GTK_ALIGN_END);
	gtk_box_append(GTK_BOX(body),actions);
	turn_back_cancel=gtk_button_new_with_label("Cancel");
	turn_back_delete=gtk_button_new_with_label("Delete Node");
	analog_button_style(turn_back_cancel,12,8);
	analog_button_style(turn_back_delete,12,8);
	gtk_widget_add_css_class(turn_back_delete,"turn-back-delete");
	gtk_box_append(GTK_BOX(actions),turn_back_cancel);
	gtk_box_append(GTK_BOX(actions),turn_back_delete);
	g_signal_connect(turn_back_cancel,"clicked",G_CALLBACK(turn_back_cancel_clicked),NULL);
	g_signal_connect(turn_back_delete,"clicked",G_CALLBACK(turn_back_delete_clicked),NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(turn_back_overlay),card);
	gtk_widget_set_visible(turn_back_overlay,FALSE);
	gtk_overlay_add_overlay(shell,turn_back_overlay);
}
static void close_slash(void) {
	if(!slash_open) return;
	slash_open=FALSE;
	slash_ui_hide();
	return_keys();
	update_dock();
}
static void close_coordinator(void) {
	if(!coordinator_preview_hide()) return;
	if(load_bay_visible() && !load_bay_pinned()) load_bay_focus(); else return_keys();
	update_dock();
}
static gboolean open_coordinator(const char *prefill) {
	if(!coordinator_preview_widget() || expanded || !enabled || turn_back_target || relay_target ||
			screenshot_visible() || map_hud_arcade_active() || (!home_visible && !node_dock_shown()))
		return FALSE;
	close_slash();
	slash_ui_finish_close();
	media_player_close();
	notice_log_close();
	mission_log_dismiss();
	systems_board_close();
	readout_board_close();
	system_tray_close();
	node_volume_close();
	dismiss_window_picker(0);
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	// Settle the split geometry before the conversation starts and an
	// existing selection positions its detail.
	coordinator_preview_show(prefill);
	update_dock();
	return TRUE;
}
static void open_coordinator_button(void) {
	open_coordinator("");
}
static void display_close(void) {
	if(dock_settings_open && gtk_widget_get_visible(display_settings_body))dock_cancel(NULL,NULL);
}
static void open_display_settings(GtkButton *button,gpointer data) {
	(void)button;(void)data;
	if(!dock_settings_open || settings_close_id)return;
	gtk_widget_set_visible(home_settings_body,FALSE);
	gtk_widget_set_visible(display_settings_body,TRUE);
	display_settings_open();
	gtk_widget_grab_focus(form);
	update_dock();
}
static void shortcuts_close(void) {
	if(dock_settings_open && gtk_widget_get_visible(shortcuts_body))dock_cancel(NULL,NULL);
}
static void open_shortcuts(GtkButton *button,gpointer data) {
	(void)button;(void)data;
	if(!dock_settings_open || settings_close_id)return;
	gtk_widget_set_visible(home_settings_body,FALSE);
	gtk_widget_set_visible(shortcuts_body,TRUE);
	shortcut_settings_open();
	gtk_widget_grab_focus(form);
	update_dock();
}
// Window Rules replaces the Settings body. Cancel returns to Settings;
// Save closes Settings.
static void home_rules_close(gboolean saved) {
	if(!dock_settings_open || !gtk_widget_get_visible(home_rules_body)) return;
	if(saved) {dock_cancel(NULL,NULL);return;}
	gtk_widget_set_visible(home_rules_body,FALSE);
	gtk_widget_set_visible(home_settings_body,TRUE);
	gtk_widget_grab_focus(home_rules_link);
	update_dock();
}
static void home_rules_conceal(gboolean hidden) {(void)hidden;}
static void open_home_rules(void) {
	if(!dock_settings_open || settings_close_id)return;
	gtk_widget_set_visible(home_settings_body,FALSE);
	gtk_widget_set_visible(display_settings_body,FALSE);
	gtk_widget_set_visible(shortcuts_body,FALSE);
	gtk_widget_set_visible(home_rules_body,TRUE);
	update_dock();
	window_rules_open(home_rules_body);
}
static void close_dock_settings(void) {
	if(!dock_settings_open) return;
	dock_settings_open=FALSE;
	gtk_widget_set_visible(display_settings_body,FALSE);
	gtk_widget_set_visible(shortcuts_body,FALSE);
	gtk_widget_set_visible(home_rules_body,FALSE);
	gtk_widget_set_visible(home_settings_body,TRUE);
	settings_motion_reset(home_settings);
	gtk_widget_set_visible(home_settings, FALSE);
	gtk_widget_set_overflow(form, GTK_OVERFLOW_VISIBLE);
	gtk_widget_remove_css_class(form,"shell-settings-positioned");
	gtk_widget_set_visible(normal,!map_settings_active);
	gtk_widget_set_visible(status,!map_settings_active);
	update_dock();
}
static void dock_cancel(GtkButton *b,gpointer data) {
	(void)b;(void)data;
	request_settings_close(home_settings);
}
static void dock_save(GtkButton *b,gpointer data) {
	(void)b;(void)data;
	if(settings_close_id) return;
	gtk_spin_button_update(GTK_SPIN_BUTTON(cursor_size_input));
	gtk_spin_button_update(GTK_SPIN_BUTTON(dock_gap_input));
	gtk_spin_button_update(GTK_SPIN_BUTTON(quiet_cpu_input));
	gtk_spin_button_update(GTK_SPIN_BUTTON(quiet_ram_input));
	int gap=map_pointer_dock_gap_available()?
		gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(dock_gap_input)):-1;
	char *error=panelSaveHomeSettings(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(video_on)),
		gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(home_guide_on)),
		selected_toast_setting(),gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(cursor_size_input)),gap,
		gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(load_bay_on)),
		gtk_spin_button_get_value(GTK_SPIN_BUTTON(quiet_cpu_input)),
		gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(quiet_ram_input)));
	if(error) {
		gtk_label_set_text(GTK_LABEL(home_settings_note),error);
		gtk_widget_set_visible(home_settings_note,TRUE);
		free(error);
		return;
	}
	dock_cancel(NULL,NULL);
}
static void open_dock_settings(void) {
	close_map_settings();
	if(!expanded) toggle_center(NULL,GINT_TO_POINTER(TRUE));
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(cursor_size_input),saved_cursor_size);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(dock_gap_input),saved_dock_gap);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(video_on),saved_video_enabled);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(home_guide_on),saved_home_guide);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(load_bay_on),load_bay_pinned());
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(quiet_cpu_input),saved_quiet_cpu);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(quiet_ram_input),saved_quiet_ram);
	gtk_widget_set_visible(home_settings_note,FALSE);
	char *summary=panelWallpaperSummary();
	gtk_label_set_text(GTK_LABEL(wallpaper_summary),summary);
	gtk_widget_set_tooltip_text(wallpaper_summary,summary);
	free(summary);
	restore_toast_setting();
	home_settings_show("layout");
	dock_settings_open=TRUE;
	gtk_widget_set_visible(normal,FALSE);
	gtk_widget_set_visible(status,FALSE);
	gtk_widget_add_css_class(form,"shell-settings-positioned");
	gtk_widget_set_overflow(form, GTK_OVERFLOW_HIDDEN);
	settings_motion_open(home_settings);
	update_dock();
}

static void prepare_screenshot(gboolean invoking_menu) {
	if(!invoking_menu) return;
	// A menu capture samples the first frame after dismissal.
	media_player_close();
	close_slash();
	slash_ui_finish_close();
	if(expanded) set_expanded(FALSE);
}

static void home_action(enum home_action action) {
	if(!enabled || relay_target || map_hud_arcade_active()) return;
	switch(action) {
	case HOME_RELOAD:
		if(!expanded && !slash_open && home_visible) invoke_command("settings reload");
		break;
	case HOME_AUDIO: if(!systems_board_close()) invoke_command("systems");break;
	case HOME_LOCK: invoke_command("lock");break;
	case HOME_NOTIFICATIONS:
		if(!expanded && !slash_open && !notice_log_close()) invoke_command("notices");
		break;
	default: break;
	}
}
static void draw_home_guide(GtkDrawingArea *area,cairo_t *cr,int width,int height,gpointer unused) {
	(void)area;(void)height;(void)unused;
	home_guide_draw(cr,width,home_guide_context());
}

static GtkWidget *mechanical_on_off(GtkWidget **off,GtkWidget **on,const char *subject) {
	GtkWidget *pair=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	*off=gtk_toggle_button_new_with_label("Off");
	*on=gtk_toggle_button_new_with_label("On");
	gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(*on),GTK_TOGGLE_BUTTON(*off));
	GtkWidget *choices[]={*off,*on};
	for(int i=0;i<2;i++) {
		g_autofree char *name=g_strdup_printf("%s: %s",subject,i?"On":"Off");
		home_mechanical_button(choices[i],FALSE);
		gtk_accessible_update_property(GTK_ACCESSIBLE(choices[i]),GTK_ACCESSIBLE_PROPERTY_LABEL,name,-1);
		gtk_box_append(GTK_BOX(pair),choices[i]);
	}
	return pair;
}
static void open_node_settings(void) {
	if(!node_dock_shown() || gtk_widget_get_visible(node_settings)) return;
	media_player_close();
	dismiss_window_picker(0);
	notice_log_close();
	node_volume_close();
	GtkWidget *guide=saved_node_guide?node_guide_on:node_guide_off;
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(guide),TRUE);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(saved_node_telemetry?node_telemetry_on:node_telemetry_off),TRUE);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(saved_group_by_app?group_by_app_on:group_by_app_off),TRUE);
	gtk_widget_set_sensitive(gtk_widget_get_parent(group_by_app_on),map_pointer_group_by_app_supported());
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(node_preview_height),saved_node_preview_height);
	gtk_widget_set_sensitive(node_preview_height,map_pointer_preview_height_supported());
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(node_preview_zoom),saved_node_preview_zoom);
	gtk_widget_set_visible(node_guide_error,FALSE);
	if(silent_input[0]) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(silent_input[saved_silent_mode]),TRUE);
	if(loadout_result) gtk_widget_set_visible(loadout_result,FALSE);
	if(loadout_entry_on && named_node_shown())
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(panelLaunchOnEntry(current_node)?loadout_entry_on:loadout_entry_off),TRUE);
	loadout_sync();
	node_stage_settings_sync();
	gtk_widget_set_visible(node_rules_body,FALSE);
	gtk_widget_set_visible(node_settings_main,TRUE);
	gtk_widget_set_visible(node_settings,TRUE);
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	gtk_widget_grab_focus(guide);
	update_dock();
}
static void node_rules_close(gboolean saved) {
	if(!node_rules_body || !gtk_widget_get_visible(node_rules_body)) return;
	gtk_widget_set_visible(node_rules_body,FALSE);
	gtk_widget_set_visible(node_settings_main,TRUE);
	if(saved) node_settings_close();
	else gtk_widget_grab_focus(node_rules_link);
	update_dock();
}
// The WM picks with its own pointer and key grab; the plate steps aside.
static void node_rules_conceal(gboolean hidden) {
	if(hidden) gtk_widget_set_visible(node_settings,FALSE);
	else if(node_dock_shown() && gtk_widget_get_visible(node_rules_body)) {
		gtk_widget_set_visible(node_settings,TRUE);
		gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	} else return_keys();
	update_dock();
}
static void open_node_rules(void) {
	if(!gtk_widget_get_visible(node_settings)) open_node_settings();
	if(!gtk_widget_get_visible(node_settings)) return;
	gtk_widget_set_visible(node_settings_main,FALSE);
	gtk_widget_set_visible(node_rules_body,TRUE);
	update_dock();
	window_rules_open(node_rules_body);
}

void panel_open_node_settings(void) {
	if(node_dock_shown()) invoke_command("settings");
}

static void silent_sync_toggle(void) {
	if(!node_actions[3]) return;
	silent_syncing=TRUE;
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(node_actions[3]),saved_silent_mode!=0);
	silent_syncing=FALSE;
	gtk_widget_queue_draw(node_actions[3]);
}
// Go owns the saved modes; it pushes the Map list and the current view's mode.
void panel_silent_modes(const char *names,int current,int audio) {
	map_hud_set_silent(names);
	saved_silent_mode=CLAMP(current,0,2);
	silent_sync_toggle();
	if(silent_input[2]) {
		gtk_widget_set_sensitive(silent_input[2],audio!=0);
		gtk_accessible_update_property(GTK_ACCESSIBLE(silent_input[2]),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,
			audio?"Also mute apps in other Nodes":"Audio control needs pactl",-1);
	}
}
static void node_button(gpointer unused,gpointer data) {
	(void)unused;
	int action=GPOINTER_TO_INT(data);
	if(action==3) {
		if(silent_syncing) return;
		char *err=panelToggleSilentRunning();
		// Always show the saved mode; a failed save leaves it unchanged.
		silent_sync_toggle();
		if(err) {panel_home_notice(err);free(err);}
		return;
	}
	if(action==1) {
		node_settings_close();
		panel_home_tap();
	} else {
		if(gtk_widget_get_visible(node_settings)) {node_settings_close();return;}
		panel_open_node_settings();
	}
}
static void node_settings_close(void) {
	if(!node_settings || !gtk_widget_get_visible(node_settings)) return;
	gtk_widget_set_visible(node_settings,FALSE);
	return_keys();
	update_dock();
}
static void node_save(GtkButton *unused,gpointer data) {
	(void)unused;(void)data;
	gboolean show=gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(node_guide_on));
	gboolean telemetry=gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(node_telemetry_on));
	gboolean group_by_app=gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(group_by_app_on));
	GtkSpinButton *spin=GTK_SPIN_BUTTON(node_preview_zoom);
	gtk_spin_button_update(spin);
	int zoom=gtk_spin_button_get_value_as_int(spin);
	gtk_spin_button_update(GTK_SPIN_BUTTON(node_preview_height));
	int height=gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(node_preview_height));
	char *err=panelSaveNodePreferences(show,telemetry,group_by_app,zoom,height);
	if(err){
		gtk_label_set_text(GTK_LABEL(node_guide_error),err);
		gtk_widget_set_visible(node_guide_error,TRUE);
		free(err);
		return;
	}
	saved_node_guide=show;
	saved_node_telemetry=telemetry;
	saved_group_by_app=group_by_app;
	map_pointer_group_by_app(group_by_app);
	saved_node_preview_zoom=zoom;
	panel_set_picker_scale(zoom);
	saved_node_preview_height=height;
	panel_set_preview_height(height);
	int silent_mode=saved_silent_mode;
	for(int i=0;i<3;i++)
		if(silent_input[i] && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(silent_input[i]))) silent_mode=i;
	if(named_node_shown() && loadout_entry_on) {
		int entry=gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(loadout_entry_on));
		if(entry!=panelLaunchOnEntry(current_node)) {
			err=panelSaveLaunchOnEntry(current_node,entry);
			if(err) {
				gtk_label_set_text(GTK_LABEL(node_guide_error),err);
				gtk_widget_set_visible(node_guide_error,TRUE);
				free(err);
				return;
			}
		}
	}
	if(silent_mode!=saved_silent_mode) {
		err=panelSaveSilentRunning(silent_mode);
		if(err) {
			gtk_label_set_text(GTK_LABEL(node_guide_error),err);
			gtk_widget_set_visible(node_guide_error,TRUE);
			free(err);
			return;
		}
	}
	node_settings_close();
}
static void node_cancel(GtkButton *unused,gpointer data) {(void)unused;(void)data;node_settings_close();}
static void node_glyph(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer data) {
	cairo_translate(cr,(w-24)*.5,(h-24)*.5);
	GdkRGBA color;
	gtk_widget_get_color(GTK_WIDGET(a),&color);
	gdk_cairo_set_source_rgba(cr,&color);
	cairo_set_line_width(cr,1.5);cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);
	int id=GPOINTER_TO_INT(data);
	if(id==3){
		// Crescent for Silent running; the latched face carries the state.
		cairo_arc(cr,12,12,7,G_PI*.30,G_PI*1.70);
		cairo_arc_negative(cr,15.2,12,5.4,G_PI*1.62,G_PI*.38);
		cairo_close_path(cr);
		cairo_stroke(cr);
		return;
	}
	if(id==1){
		cairo_move_to(cr,5,17);cairo_line_to(cr,12,5);cairo_line_to(cr,19,17);
		cairo_line_to(cr,12,14);cairo_close_path(cr);
		cairo_move_to(cr,12,9);cairo_line_to(cr,12,13);
	} else {
		for(int i=0;i<3;i++){
			int y=7+5*i,x=i==1?15:9;
			cairo_move_to(cr,5,y);cairo_line_to(cr,19,y);
			cairo_move_to(cr,x,y-1.8);cairo_line_to(cr,x,y+1.8);
		}
	}
	cairo_stroke(cr);
}
static void node_keycaps(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer data) {
	(void)a;(void)w;(void)h;(void)data;
	char settings,settings_label[16];
	shortcut_guide(&settings);
	g_snprintf(settings_label,sizeof settings_label,"Meta + %c",settings);
	const char *keys[]={"Meta","Alt + Tab","Meta + Tab","Meta + /","Meta + N",settings_label};
	int widths[]={43,68,75,65,65,65},x=1;
	for(size_t i=0;i<G_N_ELEMENTS(keys);i++){
		cairo_save(cr);
		cairo_translate(cr,x,2);
		guide_key_face(cr,widths[i],19,4,FALSE);
		cairo_restore(cr);
		PangoLayout *l=pango_cairo_create_layout(cr);
		PangoFontDescription *font=shell_font_description(NULL,10,PANGO_WEIGHT_MEDIUM);
		pango_layout_set_font_description(l,font);pango_font_description_free(font);
		pango_layout_set_text(l,keys[i],-1);
		int tw,th;pango_layout_get_pixel_size(l,&tw,&th);
		shell_ink(cr,shell.metal_ink,1);
		cairo_move_to(cr,x+(widths[i]-tw)*.5,2+(19-th)*.5);
		pango_cairo_show_layout(cr,l);g_object_unref(l);
		x+=widths[i]+6;
	}
}
static void node_motion_at(GtkEventControllerMotion *motion,double x,double y,gpointer data) {
	(void)motion;(void)y;(void)data;
	// The WM lights the menu's card and shows no hover preview meanwhile.
	if(card_menu_visible()) return;
	panel_node_strip_pointer(node_left+node_strip_x+x,FALSE);
}
static void node_motion_leave(GtkEventControllerMotion *motion,gpointer data) {
	(void)motion;(void)data;
	node_pressed=-1;
	panel_node_strip_pointer(-1,FALSE);
}
static void node_click(GtkGestureClick *c,int count,double x,double y,gpointer data) {
	(void)count;(void)y;(void)data;
	node_pressed=x;
	gtk_gesture_set_state(GTK_GESTURE(c),GTK_EVENT_SEQUENCE_CLAIMED);
}
static void node_release(GtkGestureClick *c,int count,double x,double y,gpointer data) {
	(void)c;(void)count;(void)data;
	if(node_pressed>=0 && fabs(node_pressed-x)<5 && y>=0 &&
		y<gtk_widget_get_height(node_hover) && x>=0 && x<gtk_widget_get_width(node_hover)) {
		if(picker_serial) dismiss_window_picker(0);
		panel_node_strip_pointer(node_left+node_strip_x+x,TRUE);
	}
	node_pressed=-1;
}
static const char *node_notice_source(void) {
	return current_node && *current_node?current_node:"@default";
}
static void node_bell_draw(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer unused) {
	(void)unused;
	cairo_translate(cr,w*.5,h*.5);
	GdkRGBA color;
	gtk_widget_get_color(GTK_WIDGET(a),&color);
	gdk_cairo_set_source_rgba(cr,&color);
	cairo_set_line_width(cr,1.4);
	cairo_move_to(cr,-7,4);cairo_curve_to(cr,-4,2,-5,-1,-4,-4);
	cairo_curve_to(cr,-3,-8,3,-8,4,-4);cairo_curve_to(cr,5,-1,4,2,7,4);
	cairo_close_path(cr);cairo_new_sub_path(cr);cairo_arc(cr,0,4,2,0,G_PI);
	cairo_stroke(cr);
	if(notice_pending_approval_count()>0 || notice_source_unread(node_notice_source())>0) {
		shell_ink(cr,notice_pending_approval_count()>0?shell.accent:shell.metal_ink,1);
		cairo_arc(cr,9,-9,2.2,0,2*G_PI);cairo_fill(cr);
	}
}
void panel_redraw_node_bell(void) {
	if(node_bell_ink)gtk_widget_queue_draw(node_bell_ink);
}
static void notice_region_changed(void) {
	static gboolean was_open;
	gboolean open=notice_log_visible();
	if(notice_log_keys && !open) {
		notice_log_keys=FALSE;
		return_keys();
	}
	if(was_open!=open) {
		was_open=open;
		update_dock();
		return;
	}
	node_panel_update();
	schedule_region();
}
static void volume_region_changed(void) {
	if(node_volume_keys && !gtk_widget_get_visible(node_volume_widget())) {
		node_volume_keys=FALSE;
		return_keys();
	}
	schedule_region();
}
static void tray_region_changed(void) {
	if(tray_keys && !gtk_widget_get_visible(system_tray_widget())) {
		tray_keys=FALSE;
		// Command Center and Slash have already taken over keyboard mode.
		if(!expanded && !slash_open) {
			// The WM routes fleet contacts only with layer keyboard mode off.
			return_keys();
			if(home_actions_available() && system_tray_has_items() &&
					gtk_window_is_active(window))
				system_tray_restore_focus();
		}
	}
	update_dock();
	schedule_region();
}
// Transmit: the picker answers the ScreenCast backend over any view. It
// takes the keyboard while open and gives it back when it closes.
extern void panelTransmitAnswer(unsigned,int,int);
static void transmit_changed(void) {
	if(transmit_keys && !transmit_picker_visible()) {
		transmit_keys=FALSE;
		if(!expanded && !slash_open) return_keys();
	}
	schedule_region();
}
void panel_transmit_open(unsigned serial,const char *rows) {
	media_player_close();notice_log_close();mission_log_dismiss();system_tray_close();
	node_volume_close();systems_board_close();readout_board_close();
	if(slash_open) close_slash();
	transmit_picker_layout(output_width,output_height);
	if(!transmit_picker_open(serial,rows)) {panelTransmitAnswer(serial,-1,0);return;}
	transmit_keys=TRUE;
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	schedule_region();
}
void panel_transmit_changed(void) {systems_board_power_changed();}
// Muster: the roll board on Home takes the keyboard while it offers and
// gives it back when it closes or starts mustering.
static void muster_changed(void) {
	update_dock();
	if(muster_keys && !muster_board_wants_keys()) {
		muster_keys=FALSE;
		if(!expanded && !slash_open && !transmit_keys) return_keys();
	}
	schedule_region();
}
const char *panel_muster_open(const char *text) {
	if(!home_visible || !home_dock_shown || node_dock_shown()) return "Muster is on Home.";
	media_player_close();notice_log_close();mission_log_dismiss();system_tray_close();
	node_volume_close();systems_board_close();readout_board_close();
	if(slash_open) close_slash();
	update_dock();
	if(!muster_board_open(text)) return "Nothing to muster.";
	muster_keys=TRUE;
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	schedule_region();
	return NULL;
}
void panel_muster_status(const char *node,const char *status,int amber) {muster_board_status(node,status,amber!=0);}
void panel_muster_done(const char *summary) {
	if(home_visible && home_dock_shown && !node_dock_shown()) muster_board_done(summary);
}
// UPower, the profile daemon, the backlight or Night watch changed.
static void power_changed(void) {
	const struct power_info *pi=power_info();
	home_dock_set_power(pi->battery==POWER_BATTERY,(int)floor(pi->percent),
		pi->charge==POWER_CHARGING?1:pi->charge==POWER_FULL?2:0);
	systems_board_power_changed();
}
static void systems_region_changed(void) {
	map_hud_device_board_changed();
	home_dock_systems_open(systems_board_visible());
	home_dock_readout_open(HOME_READOUT_NET,systems_board_visible() && systems_board_module()==SYSTEMS_NETWORK);
	home_dock_readout_open(HOME_READOUT_POWER,systems_board_visible() && systems_board_module()==SYSTEMS_POWER);
	home_dock_status_open(systems_board_visible() && systems_board_module()==SYSTEMS_SOUND);
	if(systems_keys && !systems_board_visible()) {
		systems_keys=FALSE;
		return_keys();
	}
	schedule_region();
}
static void media_reposition(void) {
	gboolean node=node_dock_shown();
	if(!dock || (!home_visible && !node))return;
	struct home_dock_geometry g=home_dock_measure(output_width,node,saved_node_telemetry);
	const int width=media_player_tray_width();
	media_player_layout(output_width,output_height,g.x+g.left_wing+g.tray-HOME_DISPLAY_INSET-width/2,
		panel_dock_clear()+16);
}
static void media_region_changed(void) {
	if(media_keys && !media_player_visible()) {
		media_keys=FALSE;
		if(!expanded && !slash_open) {
			return_keys();
			GtkWidget *opener=media_player_opener();
			if(media_player_tray_width() && gtk_window_is_active(window) && gtk_widget_get_mapped(opener))
				gtk_widget_grab_focus(opener);
		}
	}
	home_dock_media_changed();
	node_panel_update();
	media_reposition();
	schedule_region();
}
static gboolean open_media_player(void) {
	if(!enabled || expanded || slash_open || relay_target || screenshot_visible() ||
		(!home_visible && !node_dock_shown()) ||
		(node_settings && gtk_widget_get_visible(node_settings)))return FALSE;
	notice_log_close();mission_log_dismiss();system_tray_close();
	node_volume_close();systems_board_close();readout_board_close();dismiss_window_picker(0);
	if(!media_player_open())return FALSE;
	media_keys=TRUE;
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	gtk_widget_grab_focus(media_player_opener());
	schedule_region();
	return TRUE;
}
static void toggle_media_player(void) {
	if(!media_player_close()) invoke_command("media");
}
// Device control is machine-wide, so it is Mothership (Home) scope only:
// a Node's panel never opens it.
static void open_systems(enum systems_module module) {
	if(node_dock_shown()) return;
	if(expanded || slash_open || relay_target) return;
	if(!dock || !home_dock_shown) return;
	media_player_close();
	notice_log_close();
	mission_log_dismiss();
	system_tray_close();
	node_volume_close();
	readout_board_close();
	dismiss_window_picker(0);
	systems_keys=TRUE;
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	update_dock();
	systems_board_open(module);
}
static void readout_region_changed(void) {
	enum readout_board_kind shown=readout_board_shown();
	home_dock_readout_open(HOME_READOUT_LOAD,shown==READOUT_BOARD_LOAD || (load_bay_visible() && !load_bay_pinned()));
	home_dock_readout_open(HOME_READOUT_CLOCK,shown==READOUT_BOARD_CALENDAR);
	if(readout_keys && !shown) {
		readout_keys=FALSE;
		return_keys();
	}
	schedule_region();
}
// Home readout boards replace the other Home boards. NET is the
// `systems network` opener; a second activation closes its board.
static void toggle_load_bay(void) {
	// A pinned bay stays open; its readout moves the keys into it.
	if(load_bay_pinned() && load_bay_visible()) {
		gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
		load_bay_focus();
		return;
	}
	if(load_bay_close()) return;
	media_player_close();
	notice_log_close();
	mission_log_dismiss();
	system_tray_close();
	node_volume_close();
	systems_board_close();
	readout_board_close();
	dismiss_window_picker(0);
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	if(load_bay_open(TRUE)) update_dock();
}
static gboolean load_bay_relayout(gpointer unused) {
	(void)unused;
	update_dock();
	return G_SOURCE_REMOVE;
}
// Leaving the bay gives the keys to Comms if it is open, else to the fleet.
static void load_bay_release_keys(void) {
	if(coordinator_preview_visible() && home_split_comms()) {
		GtkWidget *comms=coordinator_preview_widget();
		if(comms) gtk_widget_child_focus(comms,GTK_DIR_TAB_FORWARD);
	} else if(!readout_keys && !systems_keys) return_keys();
}
// Closing the bay restores the fleet's frame.
static void load_bay_closed(void) {
	load_bay_release_keys();
	g_idle_add(load_bay_relayout,NULL);
}
// The case changed size: the fleet and Comms follow its left edge.
static void load_bay_resized(void) {g_idle_add(load_bay_relayout,NULL);}
static void load_bay_keys(gboolean want) {
	if(want) gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	else load_bay_release_keys();
}
static void open_readout_board(enum readout_board_kind kind) {
	if(node_dock_shown() || expanded || slash_open || relay_target) return;
	if(kind==READOUT_BOARD_LOAD && dock && home_dock_shown && home_split_comms()) {
		toggle_load_bay();
		return;
	}
	if(!dock || !home_dock_shown || readout_board_shown()==kind) return;
	media_player_close();
	notice_log_close();
	mission_log_dismiss();
	system_tray_close();
	node_volume_close();
	systems_board_close();
	dismiss_window_picker(0);
	readout_keys=TRUE;
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	update_dock();
	readout_board_open(kind);
}
static void readout_activated(enum home_readout readout) {
	if(!enabled || map_hud_arcade_active()) return;
	if(readout==HOME_READOUT_NET) {
		if(systems_board_visible() && systems_board_module()==SYSTEMS_NETWORK) systems_board_close();
		else invoke_command("systems network");
		return;
	}
	if(readout==HOME_READOUT_POWER) {
		if(systems_board_visible() && systems_board_module()==SYSTEMS_POWER) systems_board_close();
		else invoke_command("systems power");
		return;
	}
	enum readout_board_kind kind=readout==HOME_READOUT_CLOCK?READOUT_BOARD_CALENDAR:READOUT_BOARD_LOAD;
	if(readout_board_shown()==kind) readout_board_close();
	else invoke_command(kind==READOUT_BOARD_CALENDAR?"calendar":"telemetry");
}
// The privacy lamp's Status slot opens Systems on Sound from Home only;
// open_systems() keeps a Node's slot read-only.
static void status_activated(void) {
	if(!enabled || map_hud_arcade_active()) return;
	if(systems_board_visible() && systems_board_module()==SYSTEMS_SOUND) systems_board_close();
	else if(home_visible) invoke_command("systems sound");
}
static void status_changed(void) {
	node_panel_update();
	schedule_region();
}
static gboolean show_system_tray(void) {
	if(!home_actions_available() || !map_tray_ready || !system_tray_has_items())return FALSE;
	media_player_close();
	notice_log_close();
	mission_log_dismiss();
	node_volume_close();
	systems_board_close();
	readout_board_close();
	dismiss_window_picker(0);
	tray_keys=TRUE;
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	if(!system_tray_open()) {
		tray_keys=FALSE;
		return_keys();
		return FALSE;
	}
	return TRUE;
}
static void open_system_tray(GtkButton *button,gpointer unused) {
	(void)button;(void)unused;
	if(!system_tray_close()) invoke_command("tray");
}
static void show_node_volume(void) {
	media_player_close();
	notice_log_close();
	systems_board_close();
	dismiss_window_picker(0);
	node_volume_keys=TRUE;
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	const char *source=node_notice_source();
	node_volume_open(source,default_node?"Default Node":source);
	node_panel_update();
}
static void open_node_volume(GtkButton *button,gpointer unused) {
	(void)button;(void)unused;
	if(!node_dock_shown() || gtk_widget_get_visible(node_settings))return;
	if(!node_volume_close()) invoke_command("volume");
}
static void show_node_notice(void) {
	media_player_close();
	system_tray_close();
	node_volume_close();
	systems_board_close();
	dismiss_window_picker(0);
	notice_log_keys=TRUE;
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	const char *source=node_notice_source();
	notice_log_toggle_for(source,default_node?"Default Node":source);
}
static void open_node_notice(GtkButton *button,gpointer unused) {
	(void)button;(void)unused;
	if(!node_dock_shown() || gtk_widget_get_visible(node_settings))return;
	if(!notice_log_close()) invoke_command("notices");
}

static void close_notice_navigation_popups(void) {
	media_player_close();
	if(screenshot_visible()) screenshot_key(GDK_KEY_Escape,0);
	close_turn_back();
	if(expanded) set_expanded(FALSE);
	close_slash();
	close_coordinator();
	node_settings_close();
	system_tray_close();
	node_volume_close();
	systems_board_close();
	readout_board_close();
	mission_log_dismiss();
	dismiss_window_picker(0);
}

void panel_prepare_notice_focus(void) {
	close_notice_navigation_popups();
	notice_log_dismiss(TRUE);
	return_keys();
}

void panel_open_notice_entry(const char *source,const char *name,unsigned int id) {
	close_notice_navigation_popups();
	notice_log_keys=TRUE;
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	notice_log_open_entry(source,name,id);
}

static gboolean node_panel_updating;
static void node_panel_layout(void);
static void node_panel_update(void) {
	if(!node_dock || node_panel_updating)return;
	node_panel_updating=TRUE;
	node_panel_layout();
	node_panel_updating=FALSE;
}
static void node_panel_layout(void) {
	gboolean shown=desktop_ready && (default_node || (current_node && *current_node)) &&
		!expanded;
	node_dock_shown_flag=shown;
	gtk_widget_set_margin_bottom(node_annotations,panel_dock_clear()+SHELL_NODE_GUIDE_GAP);
	gtk_widget_set_margin_bottom(node_settings,panel_dock_clear()+16);
	if(window_picker) gtk_widget_set_margin_bottom(window_picker,panel_dock_clear()+16);
	node_volume_context(shown?node_notice_source():NULL);
	node_stage_settings_sync();
	if(picker_serial && (!shown || notice_log_visible() || gtk_widget_get_visible(node_settings))) dismiss_window_picker(0);
	if(card_menu_visible() && (!shown || g_strcmp0(card_menu_node,node_notice_source())!=0)) card_menu_close();
	else if(card_menu_visible()) card_menu_layout(output_width,panel_dock_clear()+16);
	if(!shown && gtk_widget_get_visible(node_settings)) {
		gtk_widget_set_visible(node_settings,FALSE);
		return_keys();
	}
	const int inset=HOME_DISPLAY_INSET,gap=NODE_TELEMETRY_GAP;
	struct home_dock_geometry g=home_dock_measure(output_width,TRUE,saved_node_telemetry);
	const int was_left=node_left;
	node_left=g.x;
	int bell_w=g.fit.face;
	int speaker_x=g.width-g.fit.inset-2*bell_w-g.fit.gap;
	node_volume_layout(output_width,output_height,node_left+speaker_x+bell_w/2,panel_dock_clear()+16);
	gboolean tray_available=shown && g.tray>=44;
	gboolean previews=tray_available && !gtk_widget_get_visible(node_settings);
	gboolean log_open=notice_log_visible();
	// The Status slot (privacy lamp) comes first; telemetry gives way before
	// the preview lane's minimum.
	const int status=home_dock_status_span(g.tray-2*inset-g.media,NODE_PREVIEW_MIN_WIDTH);
	const int inner=g.tray-2*inset-g.media-status;
	const int telemetry_room=inner-gap-NODE_PREVIEW_MIN_WIDTH;
	gboolean telemetry_visible=saved_node_telemetry && telemetry_room>=NODE_TELEMETRY_MIN_WIDTH;
	int readout=telemetry_visible?MIN(NODE_TELEMETRY_PREFERRED_WIDTH,telemetry_room):0;
	int start=g.left_wing+inset+status+(telemetry_visible?readout+gap:0);
	int tray_space=MAX(1,inner-(telemetry_visible?readout+gap:0));
	// Home and Node share one dock. The preview lane and readout layer wait
	// until the housing has left Home's shape. When only the rail's width
	// changes, as Now Playing comes or goes, the lane rides along: hiding it
	// would drop and reload every thumbnail.
	const int card=node_card_height(),rise=shell_preview_rise(card),pitch=shell_preview_pitch(card);
	const int rail_center=rise+HOME_HEIGHT/2,dock_top=shell_dock_top(output_height,panel_gap()+rise);
	home_dock_node_shape(g,readout,start,tray_space,telemetry_visible,status,rise);
	home_dock_show_node(shown);
	gboolean settled=home_dock_node_settled();
	const int rest_left=node_left;
	int lane_left,lane_x,lane_w;
	if(home_dock_node_lane(&lane_left,&lane_x,&lane_w)) {
		node_left=lane_left;start=lane_x;tray_space=MAX(1,lane_w);
	} else previews=FALSE;
	const gboolean moved=node_left!=was_left;
	if(shown)media_player_place(g.left_wing+g.tray-inset-g.media,previews && settled?g.media:0);
	gboolean reserve_button=previews && !log_open && node_window_count>1 &&
		(int)node_window_count*pitch-6>tray_space;
	int strip=MAX(1,tray_space-(reserve_button?PICKER_BUTTON_SIZE+4:0));
	int hidden=node_window_overflow>=0?node_window_overflow:MAX(0,(int)node_window_count-strip/pitch);
	gboolean list_available=reserve_button && hidden>0;
	if(list_available) {
		g_autofree char *label=g_strdup_printf("+%d",hidden);
		gtk_label_set_text(GTK_LABEL(picker_button_label),label);
		if(hidden!=picker_hidden_shown) picker_button_describe(hidden);
		gtk_fixed_move(GTK_FIXED(node_dock),picker_button,start+strip+4,rail_center-PICKER_BUTTON_SIZE/2);
	}
	gtk_widget_set_visible(picker_button,list_available);
	picker_fit();
	// Offer the loadout in free lane space: at the lane start in an empty
	// Node, after the previews otherwise. Slash still works without room.
	gboolean offer=loadout_offer && previews && !log_open && named_node_shown() && loadout_missing>0;
	if(offer) {
		loadout_sync();
		int offer_w=0;
		gtk_widget_measure(loadout_offer,GTK_ORIENTATION_HORIZONTAL,-1,NULL,&offer_w,NULL,NULL);
		int used=MIN(strip,(int)node_window_count*pitch);
		int x=start+(node_window_count?used+8:0);
		int limit=start+strip-(list_available?PICKER_BUTTON_SIZE+8:0);
		offer=x+offer_w<=limit;
		if(offer) gtk_fixed_move(GTK_FIXED(node_dock),loadout_offer,x,rail_center-PICKER_BUTTON_SIZE/2);
	}
	if(loadout_offer) gtk_widget_set_visible(loadout_offer,offer);
	if(moved || node_strip_x!=start || node_strip_width!=strip) {
		node_pressed=-1;
		panel_node_strip_pointer(-1,FALSE);
		node_strip_x=start;
		node_strip_width=strip;
	}
	const int cards=previews?MIN(strip,(int)node_window_count*pitch):0;
	if(cards!=node_cards_width || (cards>0 && start!=node_strip_x)) {
		node_cards_width=cards;
		schedule_region();
	}
	if(telemetry_visible) {
		gtk_layer_set_margin(node_telemetry_layer,LEFT_EDGE,rest_left+g.left_wing+inset+status);
		gtk_layer_set_margin(node_telemetry_layer,TOP_EDGE,dock_top+rise+4);
		gtk_widget_set_size_request(node_readout,readout,NODE_TELEMETRY_SCREEN_HEIGHT);
	}
	gtk_widget_set_visible(GTK_WIDGET(node_telemetry_layer),shown && settled && telemetry_visible);
	g_atomic_int_set(&reactor_node_telemetry,shown && telemetry_visible);
	gtk_fixed_move(GTK_FIXED(node_dock),node_hover,start,0);
	gtk_widget_set_size_request(node_hover,strip,shell_preview_lane(card));
	gtk_widget_set_visible(node_hover,previews);
	gboolean animate=TRUE;
	g_object_get(gtk_widget_get_settings(node_dock),"gtk-enable-animations",&animate,NULL);
	panel_node_strip(node_left+start,dock_top,
		previews?strip:0,shell_preview_lane(card),animate);
	gboolean guide=previews && saved_node_guide && g.width>=NODE_GUIDE_WIDTH+24 && output_height>=200;
	gtk_widget_set_visible(node_keys,guide && !log_open && !slash_open);
	gtk_widget_set_margin_start(node_keys,node_left);
	gtk_widget_set_size_request(node_settings,MIN(MAX(1,output_width-24),
		node_rules_body && gtk_widget_get_visible(node_rules_body)?600:330),-1);
}
static void node_stage_settings_sync(void) {
	if(!node_layout_row)return;
	gboolean node=(default_node || (current_node && *current_node)) && current_mode && *current_mode;
	gtk_widget_set_visible(node_layout_row,node);
	if(!node)return;
	gboolean stage=g_strcmp0(current_mode,"stage")==0;
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(stage?node_layout_stage:node_layout_flow),TRUE);
}

static void node_stage_choice(GtkButton *button,gpointer data) {
	(void)button;
	if(!current_mode || !*current_mode || (!default_node && (!current_node || !*current_node)))return;
	gboolean stage=GPOINTER_TO_INT(data)!=0;
	if(stage==(g_strcmp0(current_mode,"stage")==0)) {
		node_stage_settings_sync();
		return;
	}
	// Update the acknowledged toggle from the next desktopd snapshot.
	panelAction(17,default_node?"":current_node,stage?"stage":"flow");
	node_settings_close();
}

static uint64_t picker_row_id(GtkWidget *row) {
	const uint64_t *id=g_object_get_data(G_OBJECT(row),"window-id");
	return id?*id:0;
}
static void hide_window_picker(void) {
	if(!window_picker) return;
	gtk_widget_set_visible(window_picker,FALSE);
	analog_button_on(picker_button,FALSE);
	gboolean had_keys=picker_mouse;
	picker_mouse=FALSE;
	picker_serial=0;
	picker_selected=0;
	if(had_keys) return_keys();
	schedule_region();
}
static void dismiss_window_picker(uint64_t id) {
	if(!picker_serial) return;
	panel_pick_window(picker_serial,id);
	hide_window_picker();
}
void panel_window_count(uint32_t count) {
	if(node_window_count!=count && node_dock) {
		node_window_count=count;
		node_panel_update();
		schedule_region();
	}
}
void panel_window_overflow(uint32_t count) {
	if(node_dock && node_window_overflow!=(int)count) {
		node_window_overflow=(int)count;
		node_panel_update();
		schedule_region();
	}
}
static gboolean window_marked(uint64_t id) {
	return attention_ids && g_hash_table_contains(attention_ids,&id);
}
static void picker_tile_attention(GtkWidget *plate) {
	GtkWidget *button=g_object_get_data(G_OBJECT(plate),"picker-button");
	if(!button) return;
	if(window_marked(picker_row_id(plate)))
		gtk_accessible_update_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Needs attention",-1);
	else gtk_accessible_reset_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION);
}
// For example "3 more windows, 1 needs attention".
static void picker_button_describe(int hidden) {
	picker_hidden_shown=hidden;
	if(!picker_button) return;
	int marked=MIN(picker_attention_hidden,hidden);
	g_autofree char *more=hidden==1?g_strdup("1 more window"):g_strdup_printf("%d more windows",hidden);
	g_autofree char *text=marked==1?g_strdup_printf("%s, 1 needs attention",more):
		marked>1?g_strdup_printf("%s, %d need attention",more,marked):g_strdup(more);
	gtk_accessible_update_property(GTK_ACCESSIBLE(picker_button),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,text,-1);
}
// +N carries the amber corner while a hidden window is marked. One band
// crosses it when a hidden window starts attention.
static void picker_attention_paint(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer unused) {
	(void)area;(void)unused;
	double sweep=picker_sweep_started<0?-1:(g_get_monotonic_time()-picker_sweep_started)/700000.;
	analog_button_attention(cr,w,h,picker_attention_hidden>0,sweep);
}
static gboolean picker_sweep_frame(GtkWidget *area,GdkFrameClock *clock,gpointer unused) {
	(void)clock;(void)unused;
	gboolean running=picker_sweep_started>=0 && g_get_monotonic_time()-picker_sweep_started<700000;
	if(!running) {picker_sweep_started=-1;picker_sweep_tick=0;}
	gtk_widget_queue_draw(area);
	return running?G_SOURCE_CONTINUE:G_SOURCE_REMOVE;
}
void panel_window_attention(uint64_t id,gboolean marked) {
	if(!attention_ids) attention_ids=g_hash_table_new_full(g_int64_hash,g_int64_equal,g_free,NULL);
	if(marked) {
		uint64_t *key=g_new(uint64_t,1);*key=id;
		g_hash_table_add(attention_ids,key);
	} else g_hash_table_remove(attention_ids,&id);
	for(int i=0;i<picker_tile_count;i++)
		if(picker_row_id(picker_tiles[i])==id) picker_tile_attention(picker_tiles[i]);
}
void panel_window_overflow_attention(uint32_t count,gboolean pulse) {
	picker_attention_hidden=(int)count;
	if(picker_attention_area) {
		gboolean animate=TRUE;
		g_object_get(gtk_widget_get_settings(picker_attention_area),"gtk-enable-animations",&animate,NULL);
		if(pulse && count>0 && animate && gtk_widget_get_mapped(picker_attention_area)) {
			picker_sweep_started=g_get_monotonic_time();
			if(!picker_sweep_tick)
				picker_sweep_tick=gtk_widget_add_tick_callback(picker_attention_area,picker_sweep_frame,NULL,NULL);
		}
		gtk_widget_queue_draw(picker_attention_area);
	}
	picker_button_describe(picker_hidden_shown);
}
void panel_window_attention_reset(void) {
	if(attention_ids) g_hash_table_remove_all(attention_ids);
	for(int i=0;i<picker_tile_count;i++) picker_tile_attention(picker_tiles[i]);
	panel_window_overflow_attention(0,FALSE);
}
void panel_picker_begin(uint32_t serial,gboolean keyboard) {
	if(!window_picker || !node_dock_shown() ||
			slash_open || notice_log_visible() || gtk_widget_get_visible(node_settings)) {
		panel_pick_window(serial,0);
		return;
	}
	while(gtk_widget_get_first_child(picker_grid))
		gtk_grid_remove(GTK_GRID(picker_grid),gtk_widget_get_first_child(picker_grid));
	picker_tile_count=0;
	picker_serial=serial;
	picker_selected=0;
	picker_mouse=!keyboard;
}
static void picker_row_clicked(GtkButton *b,gpointer unused) {
	(void)unused;
	dismiss_window_picker(picker_row_id(gtk_widget_get_parent(GTK_WIDGET(b))));
}
// Middle click closes the tile's window; secondary click asks the WM for
// its card menu, which then replaces the grid.
static void picker_row_other(GtkGestureClick *click,int count,double x,double y,gpointer unused) {
	(void)count;(void)x;(void)y;(void)unused;
	GtkWidget *button=gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(click));
	uint64_t id=picker_row_id(gtk_widget_get_parent(button));
	guint pressed=gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(click));
	if(!id || !picker_serial) return;
	if(pressed==GDK_BUTTON_MIDDLE) {
		dismiss_window_picker(0);
		map_pointer_close_node_window(id);
	} else if(pressed==GDK_BUTTON_SECONDARY) {
		map_pointer_card_menu(id);
	}
}
static void picker_fit(void) {
	if(!picker_grid) return;
	int room=MAX(1,output_width-24);
	int cols=CLAMP((room-2*PICKER_INSET+PICKER_GAP)/126,1,3);
	picker_cols=MIN(cols,MAX(1,picker_tile_count));
	int rows=MAX(1,(picker_tile_count+picker_cols-1)/picker_cols);
	int width=MIN(room,2*PICKER_INSET+picker_cols*170+(picker_cols-1)*PICKER_GAP);
	int height=CLAMP((MAX(1,output_height-panel_dock_clear()-16-2*PICKER_INSET)-
		(rows-1)*PICKER_GAP)/rows,12,102);
	gtk_widget_set_size_request(window_picker,width,-1);
	GtkLayoutManager *manager=gtk_widget_get_layout_manager(picker_grid);
	for(int i=0;i<picker_tile_count;i++) {
		GtkWidget *tile=picker_tiles[i];
		GtkGridLayoutChild *slot=GTK_GRID_LAYOUT_CHILD(gtk_layout_manager_get_layout_child(manager,tile));
		gtk_grid_layout_child_set_column(slot,i%picker_cols);
		gtk_grid_layout_child_set_row(slot,i/picker_cols);
		gtk_widget_set_size_request(tile,1,height);
	}
}
static void picker_send_bounds(void) {
	if(!picker_serial || !gtk_widget_get_mapped(window_picker)) return;
	for(int i=0;i<picker_tile_count;i++) {
		GtkWidget *tile=picker_tiles[i];
		graphene_rect_t r;
		if(gtk_widget_compute_bounds(tile,GTK_WIDGET(window),&r)) {
			int left=(int)ceil(r.origin.x)+4,top=(int)ceil(r.origin.y)+4;
			int right=(int)floor(r.origin.x+r.size.width)-4;
			int bottom=(int)floor(r.origin.y+r.size.height)-4;
			if(right>left && bottom>top)
				panel_place_window_preview(picker_serial,picker_row_id(tile),left,top,right-left,bottom-top);
		}
	}
}
void panel_picker_row(uint64_t id,const char *title_text,const char *app_id) {
	if(!picker_serial || picker_tile_count>=PICKER_TILE_CAP) return;
	g_autofree char *valid_title=g_utf8_make_valid(title_text,-1);
	g_autofree char *valid_app=g_utf8_make_valid(app_id,-1);
	const char *name=*valid_title?valid_title:*valid_app?valid_app:"Untitled window";
	GtkWidget *button=gtk_button_new();
	gtk_widget_add_css_class(button,"window-picker-tile");
	gtk_accessible_update_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_LABEL,name,-1);
	g_signal_connect(button,"clicked",G_CALLBACK(picker_row_clicked),NULL);
	GtkGesture *other=gtk_gesture_click_new();
	gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(other),0);
	g_signal_connect(other,"released",G_CALLBACK(picker_row_other),NULL);
	gtk_widget_add_controller(button,GTK_EVENT_CONTROLLER(other));
	GtkWidget *plate=analog_item_new(button);
	gtk_widget_set_hexpand(plate,TRUE);
	uint64_t *identity=g_new(uint64_t,1);*identity=id;
	g_object_set_data_full(G_OBJECT(plate),"window-id",identity,g_free);
	g_object_set_data(G_OBJECT(plate),"picker-button",button);
	picker_tile_attention(plate);
	gtk_grid_attach(GTK_GRID(picker_grid),plate,picker_tile_count,0,1,1);
	picker_tiles[picker_tile_count++]=plate;
}
void panel_picker_highlight(uint32_t serial,uint64_t id) {
	if(serial!=picker_serial) return;
	picker_selected=id;
	GtkWidget *selected=NULL;
	for(int i=0;i<picker_tile_count;i++) {
		GtkWidget *tile=picker_tiles[i];
		gboolean active=picker_row_id(tile)==id;
		analog_item_select(tile,active);
		if(active) selected=tile;
	}
	if(!picker_tile_count) {
		// When every candidate is on the rail, the WM draws the prospective
		// choice there. Do not cancel that Alt sequence or map an empty table.
		if(picker_mouse) dismiss_window_picker(0);
		return;
	}
	picker_fit();
	gtk_widget_set_visible(window_picker,TRUE);
	if(picker_mouse) {
		analog_button_on(picker_button,TRUE);
		gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
		if(selected) gtk_widget_grab_focus(gtk_widget_get_last_child(selected));
	}
	schedule_region();
}
void panel_picker_end(uint32_t serial) {
	if(!serial || serial==picker_serial) hide_window_picker();
}
// Window actions for one card. The menu is modal like the +N grid: it takes
// keyboard focus on demand and owns the surrounding click.
static void card_menu_closed(void) {
	g_clear_pointer(&card_menu_node,g_free);
	if(!expanded && !slash_open) return_keys();
	schedule_region();
}
void panel_card_menu(uint64_t id,int x,int y,int w,int h,gboolean pinned,const char *title,const char *app) {
	if(!id) {card_menu_close();return;}
	if(card_menu_visible() || !node_dock_shown() || expanded || slash_open || turn_back_target ||
			relay_target || screenshot_visible() || notice_log_visible() || mission_log_visible() ||
			node_volume_keys || media_keys || tray_keys || systems_keys || node_switcher_visible() ||
			(node_settings && gtk_widget_get_visible(node_settings))) {
		if(!card_menu_visible()) map_pointer_card_menu(0);
		return;
	}
	if(picker_serial) {
		// The grid hands its keyboard focus straight to the menu.
		picker_mouse=FALSE;
		dismiss_window_picker(0);
	}
	node_pressed=-1;
	panel_node_strip_pointer(-1,FALSE);
	gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
	card_menu_open(id,x,y,w,h,pinned,title,app,output_width,panel_dock_clear()+16);
	card_menu_node=g_strdup(node_notice_source());
	schedule_region();
}
static gboolean picker_card_menu(void) {
	return picker_serial && picker_selected && map_pointer_card_menu(picker_selected);
}
static gboolean picker_key(guint key) {
	if(key==GDK_KEY_Escape) {dismiss_window_picker(0);return TRUE;}
	if(key==GDK_KEY_Menu || gdk_keyval_to_lower(key)==GDK_KEY_m) {picker_card_menu();return TRUE;}
	if(key==GDK_KEY_Return || key==GDK_KEY_KP_Enter) {dismiss_window_picker(picker_selected);return TRUE;}
	// IM-4: arrows or W A S D move, whatever the Caps Lock state.
	guint lower=gdk_keyval_to_lower(key);
	key=lower==GDK_KEY_w || key==GDK_KEY_Up?GDK_KEY_w:lower==GDK_KEY_s || key==GDK_KEY_Down?GDK_KEY_s:
		lower==GDK_KEY_a || key==GDK_KEY_Left?GDK_KEY_a:lower==GDK_KEY_d || key==GDK_KEY_Right?GDK_KEY_d:0;
	if(!key) return FALSE;
	int current=0;
	while(current<picker_tile_count && picker_row_id(picker_tiles[current])!=picker_selected) current++;
	if(current==picker_tile_count || !picker_cols) return TRUE;
	int next=current;
	if(key==GDK_KEY_w) next-=picker_cols;
	else if(key==GDK_KEY_s) next+=picker_cols;
	else if(key==GDK_KEY_a && current%picker_cols>0) next--;
	else if(key==GDK_KEY_d && current%picker_cols<picker_cols-1) next++;
	if(next>=0 && next<picker_tile_count) panel_picker_highlight(picker_serial,picker_row_id(picker_tiles[next]));
	return TRUE;
}
static void open_window_picker(GtkButton *button,gpointer unused) {
	(void)button;(void)unused;
	if(picker_serial) dismiss_window_picker(0);
	else invoke_command("windows previews");
}

// The command registry resolves scope and arguments. These guards reflect
// transient GTK state, and each action opens the same surface as its control.
const char *panel_native_command(const char *name,const char *arg) {
	if(strcmp(name,"screenshot")==0) {
		if(!panel_screenshot_enabled()) return "Screenshot capture is unavailable.";
		return screenshot_open_mode(arg)?NULL:"A screenshot is already open or pending.";
	}
	if(strcmp(name,"wallpaper")==0 && arg && *arg) {
		// Slideshow steering works in every view and never opens a board.
		static char reply[160];
		char *error=panelWallpaperSlideshow((char *)arg);
		if(!error) {close_slash();return NULL;}
		g_strlcpy(reply,error,sizeof reply);
		free(error);
		return reply;
	}
	if((!enabled && !node_dock_shown()) || relay_target || turn_back_target ||
			map_hud_arcade_active() || screenshot_visible())
		return "The shell is busy. Try again after the current action.";

	if(strcmp(name,"comms")==0) {
		if(!home_visible && arg && *arg) return "Return to Home to talk to Mothership.";
		return open_coordinator(arg)?NULL:"Comms is unavailable.";
	}
	close_coordinator();
	if(g_str_has_prefix(name,"media ")) {
		return media_player_transport(name+sizeof("media ")-1)?NULL:"No player in this view supports that action.";
	}
	if(strcmp(name,"systems mute")==0 || strcmp(name,"systems mic-mute")==0) {
		gboolean input=strcmp(name,"systems mic-mute")==0;
		return systems_board_toggle_sound_mute(input)?NULL:"No default sound device is available.";
	}
	if(strcmp(name,"systems volume")==0 || strcmp(name,"systems mic-volume")==0) {
		gboolean input=strcmp(name,"systems mic-volume")==0;
		if(!systems_board_set_volume(input,(int)g_ascii_strtoll(arg,NULL,10)))
			return "No default sound device is available.";
		close_slash();
		open_systems(SYSTEMS_SOUND);
		return NULL;
	}
	if(strcmp(name,"systems bluetooth power")==0 || strcmp(name,"systems wifi power")==0) {
		gboolean on=strcmp(arg,"on")==0;
		gboolean bluetooth=strcmp(name,"systems bluetooth power")==0;
		if(bluetooth ? bt_powering() : wifi_toggling()) return "A radio power change is already pending.";
		if(bluetooth ? bt_state(NULL)==(on?BT_ON:BT_OFF) : wifi_state()==(on?WIFI_ON:WIFI_OFF))
			return NULL;
		if(!(bluetooth ? bt_set_power(on) : wifi_set_enabled(on))) return "The radio is unavailable.";
		close_slash();
		open_systems(bluetooth?SYSTEMS_BLUETOOTH:SYSTEMS_NETWORK);
		return NULL;
	}
	if(strcmp(name,"settings reload")==0) {
		if(!home_visible || expanded) return "Close the current panel before reloading settings.";
		if(!panelReloadConfig()) return "Could not reload. Kept your current options.";
		panel_home_notice("Configuration reloaded.");
		return NULL;
	}
	if(strcmp(name,"arcade")==0) {
		return start_arcade()?NULL:"The arcade is unavailable.";
	}
	if(strcmp(name,"wallpaper")==0) {
		// The same board as B on Home and Settings' Wallpaper & Slideshow.
		if(!home_visible) return "The wallpaper picker opens on Home.";
		if(dock_settings_open) {
			g_clear_handle_id(&settings_close_id,g_source_remove);
			set_expanded(FALSE);
		}
		if(expanded) return "Close the current panel before opening another.";
		close_slash();
		media_player_close();
		system_tray_close();
		mission_log_dismiss();
		systems_board_close();
		readout_board_close();
		notice_log_close();
		if(!wallpaper_picker_visible() && !wallpaper_picker_open()) return "The wallpaper picker is unavailable.";
		cancel_fleet_press();
		map_hud_window_cancel();
		gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
		update_dock();
		return NULL;
	}
	if(strcmp(name,"settings")==0 && node_dock_shown()) {
		close_slash();
		open_node_settings();
		return NULL;
	}
	if(strcmp(name,"settings rules")==0) {
		if(settings_close_id) return "Settings are closing. Try again in a moment.";
		close_slash();
		if(node_dock_shown()) {
			open_node_rules();
			return NULL;
		}
		if(!dock_settings_open) open_dock_settings();
		open_home_rules();
		return NULL;
	}
	if(strcmp(name,"settings")==0 ||
			strcmp(name,"settings fleet")==0 || strcmp(name,"settings display")==0 ||
			strcmp(name,"settings shortcuts")==0) {
		if(settings_close_id) return "Settings are closing. Try again in a moment.";
		if(strcmp(name,"settings fleet")==0) {
			if(!saved_map.background_color[0]) return "Fleet settings are unavailable.";
			close_slash();
			if(!expanded) toggle_center(NULL,GINT_TO_POINTER(TRUE));
			close_dock_settings();
			open_map_settings(NULL,NULL);
		} else {
			close_slash();
			if(!dock_settings_open) open_dock_settings();
			if(strcmp(name,"settings display")==0) open_display_settings(NULL,NULL);
			if(strcmp(name,"settings shortcuts")==0) open_shortcuts(NULL,NULL);
		}
		return NULL;
	}
	if(expanded || (node_settings && gtk_widget_get_visible(node_settings)))
		return "Close the current panel before opening another.";
	if(strcmp(name,"media")==0) {
		if(!media_player_tray_width()) return "There is no media player in this view.";
		close_slash();
		if(!media_player_visible() && !open_media_player()) return "There is no media player in this view.";
		return NULL;
	}
	if(strcmp(name,"tray")==0) {
		if(!map_tray_ready || !system_tray_has_items() || !gtk_widget_get_mapped(system_tray_map_button()))
			return "The system tray is unavailable or empty.";
		close_slash();
		if(!tray_keys && !show_system_tray()) return "The system tray is unavailable.";
		return NULL;
	}
	if(strcmp(name,"theme")==0) {
		// The same board as T on Home.
		if(!home_visible || !map_pointer_theme_available()) return "Themes are unavailable in this view.";
		close_slash();
		media_player_close();
		system_tray_close();
		mission_log_dismiss();
		systems_board_close();
		readout_board_close();
		notice_log_close();
		if(!theme_switcher_open()) return "The theme switcher is unavailable.";
		cancel_fleet_press();
		map_hud_window_cancel();
		gtk_layer_set_keyboard_mode(window,KEYS_ON_DEMAND);
		update_dock();
		return NULL;
	}
	if(strcmp(name,"volume")==0 || strcmp(name,"windows previews")==0) {
		if(!node_dock_shown()) return "Open a Node first.";
		if(strcmp(name,"volume")==0) {
			close_slash();
			if(!node_volume_keys) show_node_volume();
		} else {
			if(node_window_count<2) return "At least two windows are required.";
			if(!picker_serial && !panel_request_window_picker()) return "The window picker is unavailable.";
			close_slash();
		}
		return NULL;
	}
	if(strcmp(name,"notices")==0) {
		close_slash();
		if(notice_log_visible()) return NULL;
		if(node_dock_shown()) show_node_notice();
		else {
			media_player_close();
			system_tray_close();
			mission_log_dismiss();
			systems_board_close();
			readout_board_close();
			notice_log_toggle();
		}
		return NULL;
	}
	if(strcmp(name,"missions")==0) {
		close_slash();
		if(!mission_log_visible()) {
			media_player_close();
			system_tray_close();
			systems_board_close();
			readout_board_close();
			notice_log_close();
			mission_log_toggle();
		}
		return NULL;
	}
	if(strcmp(name,"calendar")==0 || strcmp(name,"telemetry")==0) {
		close_slash();
		open_readout_board(strcmp(name,"calendar")==0?READOUT_BOARD_CALENDAR:READOUT_BOARD_LOAD);
		return NULL;
	}
	if(strcmp(name,"muster")==0) {
		extern int panelMusterReopen(void);
		close_slash();
		return panelMusterReopen()?NULL:"There is no muster roll to offer in this session.";
	}
	gboolean scan=strcmp(name,"systems scan")==0;
	gboolean wifi_scan=strcmp(name,"systems wifi scan")==0;
	enum systems_module module=SYSTEMS_LAST;
	if(strcmp(name,"systems sound")==0) module=SYSTEMS_SOUND;
	if(strcmp(name,"systems bluetooth")==0 || scan) module=SYSTEMS_BLUETOOTH;
	if(strcmp(name,"systems network")==0 || wifi_scan) module=SYSTEMS_NETWORK;
	if(strcmp(name,"systems power")==0) module=SYSTEMS_POWER;
	if(strcmp(name,"systems")==0 || module!=SYSTEMS_LAST) {
		if(!home_visible || !home_dock_shown) return "The Systems board is unavailable.";
		close_slash();
		open_systems(module);
		if(scan) systems_board_scan();
		if(wifi_scan) systems_board_wifi_scan();
		return NULL;
	}
	return "Unknown shell action.";
}

static void init_window_picker(GtkOverlay *overlay) {
	window_picker=gtk_overlay_new();
	gtk_widget_set_halign(window_picker,GTK_ALIGN_CENTER);
	gtk_widget_set_valign(window_picker,GTK_ALIGN_END);
	gtk_widget_set_margin_bottom(window_picker,panel_dock_clear()+16);
	gtk_overlay_set_child(GTK_OVERLAY(window_picker),analog_glass_new());
	picker_grid=gtk_grid_new();
	gtk_grid_set_column_homogeneous(GTK_GRID(picker_grid),TRUE);
	gtk_grid_set_row_homogeneous(GTK_GRID(picker_grid),TRUE);
	gtk_grid_set_column_spacing(GTK_GRID(picker_grid),PICKER_GAP);
	gtk_grid_set_row_spacing(GTK_GRID(picker_grid),PICKER_GAP);
	gtk_widget_set_margin_start(picker_grid,PICKER_INSET);
	gtk_widget_set_margin_end(picker_grid,PICKER_INSET);
	gtk_widget_set_margin_top(picker_grid,PICKER_INSET);
	gtk_widget_set_margin_bottom(picker_grid,PICKER_INSET);
	gtk_overlay_add_overlay(GTK_OVERLAY(window_picker),picker_grid);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(window_picker),picker_grid,TRUE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(window_picker),GTK_ACCESSIBLE_PROPERTY_LABEL,"Windows in this Node",-1);
	gtk_widget_set_visible(window_picker,FALSE);
	gtk_overlay_add_overlay(overlay,window_picker);
}
static void dock_settled(void) {
	// Show the Node lane and strip, or retire them, at the settled shape.
	node_panel_update();
	if(home_guide) gtk_widget_set_visible(home_guide,home_guide_wanted && home_dock_home_settled());
	media_reposition();
	systems_board_layout(output_width,output_height,home_dock_systems_center(),panel_dock_clear()+16);
	schedule_region();
}
static void dock_moved(void) {
	if(home_dock_node_lane(NULL,NULL,NULL)) node_panel_update();
	notice_layout(output_width,output_height,home_dock_notice_center(),panel_dock_clear()+16,notice_top_clearance);
	schedule_region();
}

// Units share one width so the number fields line up.
static GtkWidget *node_unit_label(GtkSizeGroup *group,const char *text) {
	GtkWidget *label=gtk_label_new(text);
	gtk_label_set_xalign(GTK_LABEL(label),0);
	gtk_size_group_add_widget(group,label);
	return label;
}
static void node_panel_init(GtkOverlay *overlay) {
	// Node controls live on the shared Home dock; it owns their wing slots.
	node_dock=home_dock_widget();
	node_hover=gtk_drawing_area_new();
	gtk_widget_set_visible(node_hover,FALSE);
	gtk_fixed_put(GTK_FIXED(node_dock),node_hover,0,0);
	GtkEventController *motion=gtk_event_controller_motion_new();
	g_signal_connect(motion,"enter",G_CALLBACK(node_motion_at),NULL);
	g_signal_connect(motion,"motion",G_CALLBACK(node_motion_at),NULL);
	g_signal_connect(motion,"leave",G_CALLBACK(node_motion_leave),NULL);
	gtk_widget_add_controller(node_hover,motion);
	GtkGesture *click=gtk_gesture_click_new();
	gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click),GDK_BUTTON_PRIMARY);
	g_signal_connect(click,"pressed",G_CALLBACK(node_click),NULL);
	g_signal_connect(click,"released",G_CALLBACK(node_release),NULL);
	gtk_widget_add_controller(node_hover,GTK_EVENT_CONTROLLER(click));
	const char *names[]={NULL,"Return to Home","Node Panel Settings","Silent running"};
	for(int i=1;i<4;i++){
		GtkWidget *icon=gtk_drawing_area_new(),*button=i==3?gtk_toggle_button_new():gtk_button_new();
		gtk_widget_set_size_request(icon,12,22);
		gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(icon),node_glyph,GINT_TO_POINTER(i),NULL);
		gtk_button_set_child(GTK_BUTTON(button),icon);
		gtk_widget_add_css_class(button,"home-dock-button");
		gtk_widget_add_css_class(button,"node-dock-action");
		home_mechanical_button(button,FALSE);
		gtk_widget_set_focus_on_click(button,FALSE);
		gtk_accessible_update_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_LABEL,names[i],-1);
		g_signal_connect(button,"clicked",G_CALLBACK(node_button),GINT_TO_POINTER(i));
		node_actions[i]=button;
	}
	node_bell_ink=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(node_bell_ink),node_bell_draw,NULL,NULL);
	node_bell=gtk_button_new();
	gtk_button_set_child(GTK_BUTTON(node_bell),node_bell_ink);
	gtk_widget_add_css_class(node_bell,"home-dock-button");
	gtk_widget_add_css_class(node_bell,"node-dock-action");
	home_mechanical_button(node_bell,FALSE);
	gtk_widget_set_focus_on_click(node_bell,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(node_bell),GTK_ACCESSIBLE_PROPERTY_LABEL,"Notifications for this Node",-1);
	g_signal_connect(node_bell,"clicked",G_CALLBACK(open_node_notice),NULL);
	node_speaker=gtk_button_new_from_icon_name("audio-volume-high-symbolic");
	gtk_widget_add_css_class(node_speaker,"home-dock-button");
	gtk_widget_add_css_class(node_speaker,"node-dock-action");
	gtk_widget_add_css_class(node_speaker,"node-volume-trigger");
	home_mechanical_button(node_speaker,FALSE);
	gtk_widget_set_focus_on_click(node_speaker,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(node_speaker),GTK_ACCESSIBLE_PROPERTY_LABEL,"Volume for this Node",-1);
	g_signal_connect(node_speaker,"clicked",G_CALLBACK(open_node_volume),NULL);
	GtkWidget *const left[3]={node_actions[1],node_actions[2],node_actions[3]};
	GtkWidget *const right[3]={node_bell,node_speaker,NULL};
	home_dock_node_buttons(left,right);
	home_dock_morph_handlers(dock_settled,dock_moved);
	picker_button=gtk_button_new_with_label("+1");
	picker_button_label=gtk_button_get_child(GTK_BUTTON(picker_button));
	gtk_widget_set_halign(picker_button_label,GTK_ALIGN_CENTER);
	gtk_widget_set_valign(picker_button_label,GTK_ALIGN_CENTER);
	gtk_widget_add_css_class(picker_button,"window-picker-trigger");
	analog_button_style(picker_button,0,0);
	picker_attention_area=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(picker_attention_area),picker_attention_paint,NULL,NULL);
	gtk_widget_set_can_target(picker_attention_area,FALSE);
	gtk_overlay_add_overlay(GTK_OVERLAY(gtk_button_get_child(GTK_BUTTON(picker_button))),picker_attention_area);
	gtk_widget_set_focus_on_click(picker_button,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(picker_button),GTK_ACCESSIBLE_PROPERTY_LABEL,
		"Show windows outside the preview lane",-1);
	g_signal_connect(picker_button,"clicked",G_CALLBACK(open_window_picker),NULL);
	gtk_widget_set_size_request(picker_button,PICKER_BUTTON_SIZE,PICKER_BUTTON_SIZE);
	gtk_widget_set_visible(picker_button,FALSE);
	gtk_fixed_put(GTK_FIXED(node_dock),picker_button,0,0);
	loadout_offer=gtk_button_new_with_label("Launch sequence");
	gtk_widget_add_css_class(loadout_offer,"window-picker-trigger");
	analog_button_style(loadout_offer,12,0);
	gtk_widget_set_focus_on_click(loadout_offer,FALSE);
	g_signal_connect(loadout_offer,"clicked",G_CALLBACK(launch_loadout),NULL);
	gtk_widget_set_size_request(loadout_offer,-1,PICKER_BUTTON_SIZE);
	gtk_widget_set_visible(loadout_offer,FALSE);
	gtk_fixed_put(GTK_FIXED(node_dock),loadout_offer,0,0);
	// Leave all dock chrome/input on the original shell surface. A telemetry
	// tick updates this small paint-only buffer, not the full-screen shell.
	node_telemetry_layer=paint_only_layer("mothership-node-telemetry","Mothership Node Telemetry",NULL,NULL);
	gtk_layer_set_anchor(node_telemetry_layer,RIGHT_EDGE,FALSE);
	gtk_layer_set_anchor(node_telemetry_layer,BOTTOM_EDGE,FALSE);
	node_readout=home_node_telemetry_new();
	gtk_window_set_child(node_telemetry_layer,node_readout);
	// The keyboard guide stays on its noninteractive layer below app windows.
	GtkWidget *annotations=node_annotations=gtk_overlay_new();
	gtk_widget_set_halign(annotations,GTK_ALIGN_FILL);
	gtk_widget_set_valign(annotations,GTK_ALIGN_END);
	gtk_widget_set_size_request(annotations,-1,SHELL_NODE_GUIDE_HEIGHT);
	gtk_widget_set_margin_bottom(annotations,panel_dock_clear()+SHELL_NODE_GUIDE_GAP);
	gtk_widget_set_can_target(annotations,FALSE);
	node_keys=gtk_drawing_area_new();
	gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(node_keys),NODE_GUIDE_WIDTH);
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(node_keys),SHELL_NODE_GUIDE_HEIGHT);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(node_keys),node_keycaps,NULL,NULL);
	gtk_widget_set_halign(node_keys,GTK_ALIGN_START);gtk_widget_set_valign(node_keys,GTK_ALIGN_CENTER);
	gtk_widget_set_can_target(node_keys,FALSE);gtk_widget_set_visible(node_keys,FALSE);
	gtk_overlay_add_overlay(GTK_OVERLAY(annotations),node_keys);
	wallpaper_add_guide(annotations);
	node_settings=gtk_overlay_new();
	gtk_widget_set_halign(node_settings,GTK_ALIGN_CENTER);gtk_widget_set_valign(node_settings,GTK_ALIGN_END);
	gtk_widget_set_margin_bottom(node_settings,panel_dock_clear()+16);
	GtkWidget *back=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(back),draw_settings_face,NULL,NULL);
	gtk_overlay_set_child(GTK_OVERLAY(node_settings),back);
	GtkWidget *body=gtk_box_new(GTK_ORIENTATION_VERTICAL,12);
	gtk_widget_add_css_class(body,"shell-settings-content");
	if(shell.machined)gtk_widget_add_css_class(body,"shell-settings-plate");
	gtk_overlay_add_overlay(GTK_OVERLAY(node_settings),body);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(node_settings),body,TRUE);
	node_settings_main=body;
	GtkWidget *head=gtk_label_new("Node Panel Settings");
	gtk_widget_add_css_class(head,"shell-settings-title");
	gtk_label_set_xalign(GTK_LABEL(head),0);
	gtk_box_append(GTK_BOX(body),head);
	gtk_box_append(GTK_BOX(body),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	GtkWidget *label=gtk_label_new("Keyboard guide");
	gtk_label_set_xalign(GTK_LABEL(label),0);gtk_widget_set_hexpand(label,TRUE);
	gtk_box_append(GTK_BOX(row),label);
	gtk_box_append(GTK_BOX(row),mechanical_on_off(&node_guide_off,&node_guide_on,"Keyboard guide"));
	gtk_box_append(GTK_BOX(body),row);
	row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	label=gtk_label_new("Telemetry");
	gtk_label_set_xalign(GTK_LABEL(label),0);gtk_widget_set_hexpand(label,TRUE);
	gtk_box_append(GTK_BOX(row),label);
	gtk_box_append(GTK_BOX(row),mechanical_on_off(&node_telemetry_off,&node_telemetry_on,"Telemetry"));
	gtk_box_append(GTK_BOX(body),row);
	row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	label=gtk_label_new("Group windows by app");
	gtk_label_set_xalign(GTK_LABEL(label),0);gtk_widget_set_hexpand(label,TRUE);
	gtk_box_append(GTK_BOX(row),label);
	gtk_box_append(GTK_BOX(row),mechanical_on_off(&group_by_app_off,&group_by_app_on,"Group windows by app"));
	gtk_box_append(GTK_BOX(body),row);
	row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	label=gtk_label_new("Preview height");
	gtk_label_set_xalign(GTK_LABEL(label),0);gtk_widget_set_hexpand(label,TRUE);
	gtk_box_append(GTK_BOX(row),label);
	node_preview_height=gtk_spin_button_new_with_range(SHELL_PREVIEW_HEIGHT_MIN,SHELL_PREVIEW_HEIGHT_MAX,2);
	gtk_widget_add_css_class(node_preview_height,"home-mechanical-spin");
	gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(node_preview_height),TRUE);
	gtk_editable_set_width_chars(GTK_EDITABLE(node_preview_height),3);
	gtk_accessible_update_property(GTK_ACCESSIBLE(node_preview_height),GTK_ACCESSIBLE_PROPERTY_LABEL,"Preview height",-1);
	gtk_accessible_update_property(GTK_ACCESSIBLE(node_preview_height),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,
		"Height of the window previews in the dock, in pixels. Above 40 the cards stand above the dock.",-1);
	gtk_box_append(GTK_BOX(row),node_preview_height);
	GtkSizeGroup *units=gtk_size_group_new(GTK_SIZE_GROUP_HORIZONTAL);
	gtk_box_append(GTK_BOX(row),node_unit_label(units,"px"));
	gtk_box_append(GTK_BOX(body),row);
	row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	label=gtk_label_new("Preview zoom");
	gtk_label_set_xalign(GTK_LABEL(label),0);gtk_widget_set_hexpand(label,TRUE);
	gtk_box_append(GTK_BOX(row),label);
	node_preview_zoom=gtk_spin_button_new_with_range(NODE_PREVIEW_ZOOM_MIN,NODE_PREVIEW_ZOOM_MAX,1);
	gtk_widget_add_css_class(node_preview_zoom,"home-mechanical-spin");
	gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(node_preview_zoom),TRUE);
	gtk_editable_set_width_chars(GTK_EDITABLE(node_preview_zoom),3);
	gtk_accessible_update_property(GTK_ACCESSIBLE(node_preview_zoom),GTK_ACCESSIBLE_PROPERTY_LABEL,"Preview zoom",-1);
	gtk_accessible_update_property(GTK_ACCESSIBLE(node_preview_zoom),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,
		"Size of the Alt+Tab and hover preview, in percent. At 100 neither shows.",-1);
	gtk_box_append(GTK_BOX(row),node_preview_zoom);
	gtk_box_append(GTK_BOX(row),node_unit_label(units,"%"));
	gtk_box_append(GTK_BOX(body),row);
	g_object_unref(units);
	node_layout_row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	label=gtk_label_new("Layout");
	gtk_label_set_xalign(GTK_LABEL(label),0);gtk_widget_set_hexpand(label,TRUE);
	gtk_box_append(GTK_BOX(node_layout_row),label);
	node_layout_flow=gtk_toggle_button_new_with_label("Flow");
	node_layout_stage=gtk_toggle_button_new_with_label("Stage");
	gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(node_layout_stage),GTK_TOGGLE_BUTTON(node_layout_flow));
	home_mechanical_button(node_layout_flow,FALSE);
	home_mechanical_button(node_layout_stage,FALSE);
	gtk_box_append(GTK_BOX(node_layout_row),node_layout_flow);
	gtk_box_append(GTK_BOX(node_layout_row),node_layout_stage);
	g_signal_connect(node_layout_flow,"clicked",G_CALLBACK(node_stage_choice),GINT_TO_POINTER(0));
	g_signal_connect(node_layout_stage,"clicked",G_CALLBACK(node_stage_choice),GINT_TO_POINTER(1));
	gtk_box_append(GTK_BOX(body),node_layout_row);
	row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	label=gtk_label_new("Silent running");
	gtk_label_set_xalign(GTK_LABEL(label),0);gtk_widget_set_hexpand(label,TRUE);
	gtk_box_append(GTK_BOX(row),label);
	const char *silent_labels[]={"Off","Notices","Notices + audio"};
	for(int i=0;i<3;i++) {
		silent_input[i]=gtk_toggle_button_new_with_label(silent_labels[i]);
		home_mechanical_button(silent_input[i],FALSE);
		if(i) gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(silent_input[i]),GTK_TOGGLE_BUTTON(silent_input[0]));
		g_autofree char *name=g_strdup_printf("Silent running: %s",silent_labels[i]);
		gtk_accessible_update_property(GTK_ACCESSIBLE(silent_input[i]),GTK_ACCESSIBLE_PROPERTY_LABEL,name,-1);
		gtk_box_append(GTK_BOX(row),silent_input[i]);
	}
	gtk_box_append(GTK_BOX(body),row);
	loadout_row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	label=gtk_label_new("Loadout");
	gtk_label_set_xalign(GTK_LABEL(label),0);gtk_widget_set_hexpand(label,TRUE);
	gtk_box_append(GTK_BOX(loadout_row),label);
	loadout_count=gtk_label_new("None");
	gtk_box_append(GTK_BOX(loadout_row),loadout_count);
	gtk_box_append(GTK_BOX(body),loadout_row);
	loadout_actions=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	gtk_widget_set_halign(loadout_actions,GTK_ALIGN_END);
	GtkWidget *save_loadout=gtk_button_new_with_label("Save current apps");
	home_mechanical_button(save_loadout,FALSE);
	g_signal_connect(save_loadout,"clicked",G_CALLBACK(loadout_action),GINT_TO_POINTER(0));
	gtk_box_append(GTK_BOX(loadout_actions),save_loadout);
	loadout_clear=gtk_button_new_with_label("Clear");
	home_mechanical_button(loadout_clear,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(loadout_clear),GTK_ACCESSIBLE_PROPERTY_LABEL,"Clear loadout",-1);
	g_signal_connect(loadout_clear,"clicked",G_CALLBACK(loadout_action),GINT_TO_POINTER(1));
	gtk_box_append(GTK_BOX(loadout_actions),loadout_clear);
	gtk_box_append(GTK_BOX(body),loadout_actions);
	loadout_entry_row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	label=gtk_label_new("Launch on entry");
	gtk_label_set_xalign(GTK_LABEL(label),0);gtk_widget_set_hexpand(label,TRUE);
	gtk_box_append(GTK_BOX(loadout_entry_row),label);
	gtk_box_append(GTK_BOX(loadout_entry_row),mechanical_on_off(&loadout_entry_off,&loadout_entry_on,"Launch on entry"));
	gtk_box_append(GTK_BOX(body),loadout_entry_row);
	loadout_result=gtk_label_new("");
	gtk_label_set_wrap(GTK_LABEL(loadout_result),TRUE);
	gtk_label_set_xalign(GTK_LABEL(loadout_result),0);
	gtk_widget_set_visible(loadout_result,FALSE);
	gtk_box_append(GTK_BOX(body),loadout_result);
	node_guide_error=gtk_label_new("");
	gtk_label_set_wrap(GTK_LABEL(node_guide_error),TRUE);
	gtk_widget_set_visible(node_guide_error,FALSE);
	gtk_box_append(GTK_BOX(body),node_guide_error);
	row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	node_rules_link=gtk_button_new_with_label("Window Rules ↗");
	home_mechanical_button(node_rules_link,FALSE);
	g_signal_connect(node_rules_link,"clicked",G_CALLBACK(command_clicked),"settings rules");
	gtk_box_append(GTK_BOX(row),node_rules_link);
	label=gtk_label_new("Float chosen windows when they open");
	gtk_widget_add_css_class(label,"shell-settings-hint");
	gtk_label_set_xalign(GTK_LABEL(label),0);
	gtk_label_set_ellipsize(GTK_LABEL(label),PANGO_ELLIPSIZE_END);
	gtk_box_append(GTK_BOX(row),label);
	gtk_box_append(GTK_BOX(body),row);
	gtk_box_append(GTK_BOX(body),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
	row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	gtk_widget_set_halign(row,GTK_ALIGN_END);
	const char *buttons[]={"Cancel","Save"};
	for(int i=0;i<2;i++){
		GtkWidget *b=gtk_button_new_with_label(buttons[i]);
		home_mechanical_button(b,i==1);
		g_signal_connect(b,"clicked",i?G_CALLBACK(node_save):G_CALLBACK(node_cancel),NULL);
		gtk_box_append(GTK_BOX(row),b);
	}
	gtk_box_append(GTK_BOX(body),row);
	node_rules_body=window_rules_new(TRUE,node_rules_close,node_rules_conceal);
	if(shell.machined)gtk_widget_add_css_class(node_rules_body,"shell-settings-plate");
	gtk_overlay_add_overlay(GTK_OVERLAY(node_settings),node_rules_body);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(node_settings),node_rules_body,TRUE);
	gtk_widget_set_visible(node_rules_body,FALSE);
	gtk_widget_set_visible(node_settings,FALSE);
	gtk_overlay_add_overlay(overlay,node_settings);
}

/* ---------- Home Settings: index rail and section bay ---------- */

static void home_section_toggled(GtkToggleButton *key,gpointer page) {
	if(gtk_toggle_button_get_active(key))
		gtk_stack_set_visible_child(GTK_STACK(home_settings_stack),GTK_WIDGET(page));
}

static void home_rail_add(GtkWidget *key) {
	if(!home_rail_keys) home_rail_keys=g_ptr_array_new();
	home_mechanical_button(key,FALSE);
	gtk_widget_add_css_class(key,"settings-rail-key");
	g_ptr_array_add(home_rail_keys,key);
	gtk_grid_attach(GTK_GRID(home_settings_rail),key,0,(int)home_rail_keys->len-1,1,1);
}

// Section keys come first in the rail; the sub-page links follow them.
static int home_section_index(GtkWidget *widget) {
	for(guint i=0;home_rail_keys && i<home_rail_keys->len;i++) {
		GtkWidget *key=g_ptr_array_index(home_rail_keys,i);
		if(widget==key || (widget && gtk_widget_is_ancestor(widget,key))) return (int)i;
	}
	return -1;
}

static void home_settings_show(const char *id) {
	GtkWidget *page=home_settings_stack?gtk_stack_get_child_by_name(GTK_STACK(home_settings_stack),id):NULL;
	GtkWidget *key=page?g_object_get_data(G_OBJECT(page),"rail-key"):NULL;
	if(key) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(key),TRUE);
}

// [ and ] page through the sections; focus stays where it was unless it was
// on the rail, where it follows the lit key.
static void home_settings_page_step(int dir) {
	GPtrArray *keys=home_rail_keys;
	int sections=0,current=0;
	while(keys && sections<(int)keys->len && GTK_IS_TOGGLE_BUTTON(g_ptr_array_index(keys,sections))) {
		if(gtk_toggle_button_get_active(g_ptr_array_index(keys,sections))) current=sections;
		sections++;
	}
	if(!sections) return;
	GtkWidget *next=g_ptr_array_index(keys,(current+dir+sections)%sections);
	gboolean on_rail=home_section_index(gtk_window_get_focus(window))>=0;
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(next),TRUE);
	if(on_rail) gtk_widget_grab_focus(next);
}

// The movement keys walk the rail, and the lit section follows the focus.
// Tab leaves the rail for the bay.
static gboolean home_rail_key(GtkEventControllerKey *c,guint key,guint code,GdkModifierType mods,gpointer data) {
	(void)c;(void)code;(void)data;
	if(mods&(GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK)) return FALSE;
	int dir=0;
	switch(gdk_keyval_to_lower(key)) {
	case GDK_KEY_Up: case GDK_KEY_Left: case GDK_KEY_w: case GDK_KEY_a: dir=-1; break;
	case GDK_KEY_Down: case GDK_KEY_Right: case GDK_KEY_s: case GDK_KEY_d: dir=1; break;
	default: return FALSE;
	}
	const int at=home_section_index(gtk_window_get_focus(window)),n=(int)home_rail_keys->len;
	if(at<0) return FALSE;
	for(int step=1;step<n;step++) {
		GtkWidget *next=g_ptr_array_index(home_rail_keys,(at+dir*step+n*step)%n);
		if(!gtk_widget_get_visible(next)) continue;
		gtk_widget_grab_focus(next);
		if(GTK_IS_TOGGLE_BUTTON(next)) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(next),TRUE);
		break;
	}
	return TRUE;
}

// Narrow outputs stack the rail above the bay as a 3-column key grid.
static void home_settings_layout(gboolean narrow) {
	if(!home_settings_split || !home_rail_keys || narrow==home_settings_narrow) return;
	home_settings_narrow=narrow;
	gtk_orientable_set_orientation(GTK_ORIENTABLE(home_settings_split),
		narrow?GTK_ORIENTATION_VERTICAL:GTK_ORIENTATION_HORIZONTAL);
	gtk_widget_set_size_request(home_settings_rail_pocket,narrow?-1:172,-1);
	gtk_widget_set_visible(home_settings_rail_hint,!narrow);
	for(guint i=0;i<home_rail_keys->len;i++) {
		GtkWidget *key=g_object_ref(g_ptr_array_index(home_rail_keys,i));
		gtk_grid_remove(GTK_GRID(home_settings_rail),key);
		gtk_grid_attach(GTK_GRID(home_settings_rail),key,narrow?(int)i%3:0,narrow?(int)i/3:(int)i,1,1);
		g_object_unref(key);
	}
}

// One section of the bay: an engraved name and a one-line caption, then rows.
static GtkWidget *home_settings_page(const char *id,const char *key_label,const char *name,const char *caption) {
	GtkWidget *page=g_object_new(GTK_TYPE_BOX,"orientation",GTK_ORIENTATION_VERTICAL,
		"accessible-role",GTK_ACCESSIBLE_ROLE_GROUP,NULL);
	gtk_widget_add_css_class(page,"settings-bay");
	gtk_accessible_update_property(GTK_ACCESSIBLE(page),GTK_ACCESSIBLE_PROPERTY_LABEL,key_label,-1);
	GtkWidget *head=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,10);
	gtk_widget_add_css_class(head,"settings-bay-head");
	GtkWidget *title=gtk_label_new(name);
	gtk_widget_add_css_class(title,"settings-engraved");
	gtk_widget_set_valign(title,GTK_ALIGN_BASELINE_CENTER);
	gtk_box_append(GTK_BOX(head),title);
	GtkWidget *line=gtk_label_new(caption);
	gtk_widget_add_css_class(line,"shell-settings-hint");
	gtk_widget_set_valign(line,GTK_ALIGN_BASELINE_CENTER);
	gtk_label_set_xalign(GTK_LABEL(line),0);
	gtk_label_set_ellipsize(GTK_LABEL(line),PANGO_ELLIPSIZE_END);
	gtk_widget_set_hexpand(line,TRUE);
	gtk_box_append(GTK_BOX(head),line);
	gtk_box_append(GTK_BOX(page),head);
	gtk_stack_add_named(GTK_STACK(home_settings_stack),page,id);

	const int number=home_rail_keys?(int)home_rail_keys->len+1:1;
	GtkWidget *key=gtk_toggle_button_new();
	GtkWidget *face=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	GtkWidget *word=gtk_label_new(key_label);
	gtk_label_set_xalign(GTK_LABEL(word),0);
	gtk_widget_set_hexpand(word,TRUE);
	gtk_box_append(GTK_BOX(face),word);
	char index[8];
	g_snprintf(index,sizeof index,"%d",number);
	GtkWidget *ix=gtk_label_new(index);
	gtk_widget_add_css_class(ix,"settings-rail-index");
	gtk_box_append(GTK_BOX(face),ix);
	gtk_button_set_child(GTK_BUTTON(key),face);
	if(number>1) gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(key),g_ptr_array_index(home_rail_keys,0));
	home_rail_add(key);
	gtk_accessible_update_property(GTK_ACCESSIBLE(key),GTK_ACCESSIBLE_PROPERTY_LABEL,key_label,-1);
	gtk_accessible_update_relation(GTK_ACCESSIBLE(key),GTK_ACCESSIBLE_RELATION_CONTROLS,home_settings_stack,NULL,-1);
	g_object_set_data(G_OBJECT(page),"rail-key",key);
	g_signal_connect(key,"toggled",G_CALLBACK(home_section_toggled),page);
	if(number==1) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(key),TRUE);
	return page;
}

static GtkWidget *home_settings_row_text(const char *title,const char *detail,GtkWidget *target,GtkWidget **name) {
	GtkWidget *text=gtk_box_new(GTK_ORIENTATION_VERTICAL,1);
	gtk_widget_set_hexpand(text,TRUE);
	*name=gtk_label_new_with_mnemonic(title);
	gtk_label_set_mnemonic_widget(GTK_LABEL(*name),target);
	gtk_widget_add_css_class(*name,"settings-row-title");
	gtk_label_set_xalign(GTK_LABEL(*name),0);
	gtk_box_append(GTK_BOX(text),*name);
	GtkWidget *more=gtk_label_new(detail);
	gtk_widget_add_css_class(more,"shell-settings-hint");
	gtk_label_set_xalign(GTK_LABEL(more),0);
	gtk_label_set_wrap(GTK_LABEL(more),TRUE);
	gtk_box_append(GTK_BOX(text),more);
	return text;
}

static void home_settings_switch_row(GtkWidget *page,const char *title,const char *detail,GtkWidget *control) {
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,12),*name;
	gtk_widget_add_css_class(row,"settings-row");
	gtk_box_append(GTK_BOX(row),home_settings_row_text(title,detail,control,&name));
	gtk_box_append(GTK_BOX(row),control);
	gtk_box_append(GTK_BOX(page),row);
}

static GtkWidget *home_settings_number(double low,double high,double step,int digits,int chars) {
	GtkWidget *value=gtk_spin_button_new_with_range(low,high,step);
	gtk_spin_button_set_digits(GTK_SPIN_BUTTON(value),digits);
	gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(value),TRUE);
	gtk_editable_set_width_chars(GTK_EDITABLE(value),chars);
	return value;
}

// A number row: name and readout, then the machined scale and its end values.
static void home_settings_scale_row(GtkWidget *page,const char *title,const char *detail,GtkWidget *value,
		const char *unit,gboolean logarithmic,const char *low,const char *high) {
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_VERTICAL,5),*name;
	gtk_widget_add_css_class(row,"settings-row");
	GtkWidget *head=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,10);
	gtk_box_append(GTK_BOX(head),home_settings_row_text(title,detail,value,&name));
	gtk_box_append(GTK_BOX(head),settings_readout_new(GTK_SPIN_BUTTON(value),unit));
	gtk_box_append(GTK_BOX(row),head);
	gtk_box_append(GTK_BOX(row),settings_scale_new(GTK_SPIN_BUTTON(value),logarithmic,gtk_label_get_text(GTK_LABEL(name))));
	GtkWidget *ends=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
	gtk_widget_add_css_class(ends,"settings-scale-ends");
	GtkWidget *from=gtk_label_new(low),*to=gtk_label_new(high);
	gtk_label_set_xalign(GTK_LABEL(from),0);
	gtk_widget_set_hexpand(from,TRUE);
	gtk_box_append(GTK_BOX(ends),from);
	gtk_box_append(GTK_BOX(ends),to);
	gtk_box_append(GTK_BOX(row),ends);
	gtk_box_append(GTK_BOX(page),row);
}

static void toast_mode_described(GtkToggleButton *mode,gpointer data) {
	static const char *what[]={"Only the Node you are in raises toasts.","Every Node raises toasts.","No toasts are shown."};
	if(toast_mode_note && gtk_toggle_button_get_active(mode))
		gtk_label_set_text(GTK_LABEL(toast_mode_note),what[GPOINTER_TO_INT(data)]);
}

static void init_home_controls(GtkOverlay *overlay) {
	dock=home_dock_new(home_action);
	gtk_overlay_add_overlay(overlay,dock);
	node_panel_init(overlay);
	init_window_picker(overlay);
	card_menu_init(overlay,card_menu_closed);
	home_guide=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(home_guide),draw_home_guide,NULL,NULL);
	gtk_widget_set_halign(home_guide,GTK_ALIGN_START);
	gtk_widget_set_valign(home_guide,GTK_ALIGN_END);
	gtk_widget_set_margin_bottom(home_guide,panel_dock_clear()+16+MAP_PANEL_GAP);
	gtk_widget_set_can_target(home_guide,FALSE);
	gtk_widget_set_visible(home_guide,FALSE);
	gtk_overlay_add_overlay(overlay,home_guide);
	slash_box=slash_ui_new(close_slash,schedule_region);
	gtk_overlay_add_overlay(overlay,slash_box);
	notice_init(overlay,notice_region_changed);
	mission_log_init(overlay,schedule_region);
	goal_map_init(overlay,update_dock);
	coordinator_preview_init(overlay,close_coordinator,open_coordinator_button,schedule_region);
	node_volume_init(overlay,volume_region_changed);
	transmit_picker_init(overlay,transmit_changed);
	muster_board_init(overlay,muster_changed);
	systems_board_init(overlay,systems_region_changed);
	systems_board_set_opener(open_systems);
	power_watch(power_changed);
	readout_board_init(overlay,readout_region_changed);
	load_bay_init(overlay,load_bay_closed,load_bay_keys,load_bay_resized,schedule_region);
	home_dock_readout_handler(readout_activated);
	home_dock_status_handlers(status_activated,status_changed);
	system_tray_init(overlay,tray_region_changed,show_system_tray);
	media_player_init(overlay,GTK_FIXED(dock),toggle_media_player,media_region_changed);
	g_signal_connect(system_tray_map_button(),"clicked",G_CALLBACK(open_system_tray),NULL);
	map_hud_tray_visibility_handler(home_tray_visibility);
	home_settings=gtk_overlay_new();
	gtk_widget_add_css_class(home_settings,"home-settings-motion");
	gtk_box_append(GTK_BOX(form),home_settings);
	gtk_widget_set_visible(home_settings,FALSE);
	GtkWidget *settings_face=gtk_drawing_area_new();
	gtk_widget_set_can_target(settings_face,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(settings_face),draw_settings_face,NULL,NULL);
	gtk_overlay_set_child(GTK_OVERLAY(home_settings),settings_face);
	GtkWidget *content=home_settings_body=gtk_box_new(GTK_ORIENTATION_VERTICAL,9);
	gtk_widget_add_css_class(content,"shell-settings-content");
	if(shell.machined)gtk_widget_add_css_class(content,"shell-settings-plate");
	gtk_overlay_add_overlay(GTK_OVERLAY(home_settings),content);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(home_settings),content,TRUE);
	gtk_widget_set_vexpand(home_settings,TRUE);

	GtkWidget *head=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	GtkWidget *heading=gtk_label_new("HOME PANEL SETTINGS");
	gtk_widget_add_css_class(heading,"shell-settings-title");
	gtk_widget_set_halign(heading,GTK_ALIGN_START);
	gtk_widget_set_hexpand(heading,TRUE);
	gtk_label_set_ellipsize(GTK_LABEL(heading),PANGO_ELLIPSIZE_END);
	gtk_box_append(GTK_BOX(head),heading);
	GtkWidget *comma=gtk_label_new(",");
	gtk_widget_add_css_class(comma,"shell-settings-key");
	gtk_accessible_update_property(GTK_ACCESSIBLE(comma),GTK_ACCESSIBLE_PROPERTY_LABEL,"Comma",-1);
	gtk_box_append(GTK_BOX(head),comma);
	GtkWidget *esc=gtk_button_new_with_label("Esc");
	home_mechanical_button(esc,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(esc),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Close without saving",-1);
	g_signal_connect(esc,"clicked",G_CALLBACK(dock_cancel),NULL);
	gtk_box_append(GTK_BOX(head),esc);
	gtk_box_append(GTK_BOX(content),head);
	gtk_box_append(GTK_BOX(content),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

	// An index rail beside one section bay (approved 2026-12-09). The
	// sub-pages keep their own bodies and save paths; their rail keys open them.
	GtkWidget *body=gtk_scrolled_window_new();
	gtk_widget_add_css_class(body,"home-settings-scroll");
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(body),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(body),FALSE);
	gtk_widget_set_vexpand(body,TRUE);
	gtk_box_append(GTK_BOX(content),body);
	home_settings_split=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,12);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(body),home_settings_split);
	home_settings_rail=gtk_grid_new();
	gtk_grid_set_row_spacing(GTK_GRID(home_settings_rail),3);
	gtk_grid_set_column_spacing(GTK_GRID(home_settings_rail),3);
	gtk_grid_set_column_homogeneous(GTK_GRID(home_settings_rail),TRUE);
	gtk_widget_add_css_class(home_settings_rail,"settings-rail");
	GtkEventController *rail_keys=gtk_event_controller_key_new();
	gtk_event_controller_set_propagation_phase(rail_keys,GTK_PHASE_CAPTURE);
	g_signal_connect(rail_keys,"key-pressed",G_CALLBACK(home_rail_key),NULL);
	gtk_widget_add_controller(home_settings_rail,rail_keys);
	GtkWidget *rail_column=gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
	gtk_widget_set_valign(rail_column,GTK_ALIGN_START);
	home_settings_rail_pocket=settings_pocket_new(home_settings_rail);
	gtk_accessible_update_property(GTK_ACCESSIBLE(home_settings_rail),GTK_ACCESSIBLE_PROPERTY_LABEL,"Settings sections",-1);
	gtk_box_append(GTK_BOX(rail_column),home_settings_rail_pocket);
	home_settings_rail_hint=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
	gtk_widget_add_css_class(home_settings_rail_hint,"settings-rail-hint");
	const char *hint_parts[]={"[","]","page"};
	for(int i=0;i<3;i++) {
		GtkWidget *part=gtk_label_new(hint_parts[i]);
		gtk_widget_add_css_class(part,i<2?"shell-settings-key":"settings-engraved");
		gtk_box_append(GTK_BOX(home_settings_rail_hint),part);
	}
	gtk_box_append(GTK_BOX(rail_column),home_settings_rail_hint);
	gtk_box_append(GTK_BOX(home_settings_split),rail_column);
	home_settings_stack=gtk_stack_new();
	gtk_stack_set_transition_type(GTK_STACK(home_settings_stack),GTK_STACK_TRANSITION_TYPE_NONE);
	gtk_widget_set_hexpand(home_settings_stack,TRUE);
	gtk_box_append(GTK_BOX(home_settings_split),home_settings_stack);

	GtkWidget *page=home_settings_page("layout","Layout","LAYOUT","Guide, pointer and dock spacing");
	home_guide_on=settings_switch_new("Home keyboard guide");
	home_settings_switch_row(page,"Keyboard guide","Key strip above the dock on Home",home_guide_on);
	cursor_size_input=home_settings_number(CURSOR_SIZE_MIN,CURSOR_SIZE_MAX,4,0,3);
	gtk_accessible_update_property(GTK_ACCESSIBLE(cursor_size_input),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Pointer size in logical pixels", -1);
	home_settings_scale_row(page,"Cursor _size","Mothership pointer",cursor_size_input,"px",FALSE,"16","64");
	dock_gap_input=home_settings_number(0,SHELL_DOCK_GAP_MAX,1,0,3);
	gtk_widget_set_sensitive(dock_gap_input,map_pointer_dock_gap_available());
	gtk_accessible_update_property(GTK_ACCESSIBLE(dock_gap_input),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,
		"Space below the panel in logical pixels", -1);
	home_settings_scale_row(page,"Panel _gap","Dock to screen edge · 0 when maximized",dock_gap_input,"px",FALSE,"0","64");

	page=home_settings_page("load","Load bay","LOAD BAY","When the Load bay shows and which rows it hides");
	load_bay_on=settings_switch_new("Keep the Load bay open");
	home_settings_switch_row(page,"Keep open","Whenever Home has room",load_bay_on);
	// A Load row is quiet, and hidden, when CPU and RAM are both under these.
	quiet_cpu_input=home_settings_number(0,100,.1,1,4);
	quiet_ram_input=home_settings_number(0,65536,10,0,5);
	GtkWidget *quiet_inputs[]={quiet_cpu_input,quiet_ram_input};
	const char *quiet_names[]={"Quiet below CPU percent","Quiet below RAM MiB"};
	for(int i=0;i<2;i++)
		gtk_accessible_update_property(GTK_ACCESSIBLE(quiet_inputs[i]),GTK_ACCESSIBLE_PROPERTY_LABEL,quiet_names[i],
			GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Load hides rows under both values; 0 turns one off",-1);
	// Both limits are small numbers on wide ranges, so their scales are logarithmic.
	home_settings_scale_row(page,"_Quiet below · CPU","Hide rows under this CPU share",quiet_cpu_input,"%",TRUE,"0 off","100");
	home_settings_scale_row(page,"Quiet below · RAM","…and under this memory use",quiet_ram_input,"MiB",TRUE,"0 off","64 GiB");
	GtkWidget *quiet_note=gtk_label_new("A row hides only when it is under both. 0 turns that limit off.");
	gtk_widget_add_css_class(quiet_note,"shell-settings-hint");
	gtk_label_set_xalign(GTK_LABEL(quiet_note),0);
	gtk_label_set_wrap(GTK_LABEL(quiet_note),TRUE);
	gtk_box_append(GTK_BOX(page),quiet_note);

	page=home_settings_page("wallpaper","Wallpaper","WALLPAPER","The active wallpaper and video playback");
	GtkWidget *wallpaper_row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,12);
	gtk_widget_add_css_class(wallpaper_row,"settings-row");
	wallpaper_summary=gtk_label_new("");
	gtk_widget_add_css_class(wallpaper_summary,"shell-settings-hint");
	gtk_label_set_xalign(GTK_LABEL(wallpaper_summary),0);
	gtk_label_set_ellipsize(GTK_LABEL(wallpaper_summary),PANGO_ELLIPSIZE_MIDDLE);
	gtk_widget_set_hexpand(wallpaper_summary,TRUE);
	gtk_box_append(GTK_BOX(wallpaper_row),wallpaper_summary);
	GtkWidget *wallpaper_link=gtk_button_new_with_label("Wallpaper & Slideshow ↗");
	home_mechanical_button(wallpaper_link,FALSE);
	gtk_widget_set_valign(wallpaper_link,GTK_ALIGN_CENTER);
	g_signal_connect(wallpaper_link,"clicked",G_CALLBACK(command_clicked),"wallpaper");
	gtk_box_append(GTK_BOX(wallpaper_row),wallpaper_link);
	gtk_box_append(GTK_BOX(page),wallpaper_row);
	video_on=settings_switch_new("Video wallpaper");
	home_settings_switch_row(page,"Video wallpaper","4K video can increase GPU load.",video_on);

	page=home_settings_page("toasts","Toasts","SHOW TOASTS","Notification toasts across Nodes");
	GtkWidget *toast_modes=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
	gtk_box_set_homogeneous(GTK_BOX(toast_modes),TRUE);
	gtk_widget_add_css_class(toast_modes,"settings-row");
	const char *toast_labels[]={"Current Node","All Nodes","Off"};
	for(int i=0;i<3;i++) {
		toast_mode_input[i]=gtk_toggle_button_new_with_label(toast_labels[i]);
		home_mechanical_button(toast_mode_input[i],FALSE);
		if(i) gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(toast_mode_input[i]),GTK_TOGGLE_BUTTON(toast_mode_input[0]));
		g_signal_connect(toast_mode_input[i],"toggled",G_CALLBACK(toast_mode_described),GINT_TO_POINTER(i));
		gtk_box_append(GTK_BOX(toast_modes),toast_mode_input[i]);
	}
	gtk_accessible_update_property(GTK_ACCESSIBLE(toast_modes),GTK_ACCESSIBLE_PROPERTY_LABEL,"Show toasts",-1);
	gtk_box_append(GTK_BOX(page),toast_modes);
	toast_mode_note=gtk_label_new("");
	gtk_widget_add_css_class(toast_mode_note,"shell-settings-hint");
	gtk_label_set_xalign(GTK_LABEL(toast_mode_note),0);
	gtk_label_set_wrap(GTK_LABEL(toast_mode_note),TRUE);
	gtk_box_append(GTK_BOX(page),toast_mode_note);

	// The sub-page keys open the existing bodies. Display is last so its
	// absence outside native mode leaves no hole in the narrow grid.
	GtkWidget *shortcut_link=gtk_button_new_with_label("Shortcuts ↗");
	g_signal_connect(shortcut_link,"clicked",G_CALLBACK(command_clicked),"settings shortcuts");
	home_rules_link=gtk_button_new_with_label("Window Rules ↗");
	g_signal_connect(home_rules_link,"clicked",G_CALLBACK(command_clicked),"settings rules");
	GtkWidget *display_link=gtk_button_new_with_label("Display ↗");
	display_settings_bind_link(display_link);
	g_signal_connect(display_link,"clicked",G_CALLBACK(command_clicked),"settings display");
	GtkWidget *links[]={shortcut_link,home_rules_link,display_link};
	for(size_t i=0;i<G_N_ELEMENTS(links);i++) home_rail_add(links[i]);
	home_settings_layout(FALSE);
	home_settings_note=gtk_label_new("");
	gtk_label_set_wrap(GTK_LABEL(home_settings_note),TRUE);
	gtk_widget_add_css_class(home_settings_note,"shell-settings-hint");
	gtk_label_set_xalign(GTK_LABEL(home_settings_note),0);
	gtk_widget_set_visible(home_settings_note,FALSE);
	gtk_box_append(GTK_BOX(content),home_settings_note);
	gtk_box_append(GTK_BOX(content),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

	GtkWidget *actions=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	gtk_box_append(GTK_BOX(content),actions);
	GtkWidget *map=gtk_button_new_with_label("Fleet Settings ↗");
	gtk_widget_add_css_class(map,"shell-settings-link");
	g_signal_connect(map,"clicked",G_CALLBACK(command_clicked),"settings fleet");
	gtk_box_append(GTK_BOX(actions),map);
	GtkWidget *spacer=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
	gtk_widget_set_hexpand(spacer,TRUE);
	gtk_box_append(GTK_BOX(actions),spacer);
	GtkWidget *cancel=gtk_button_new_with_label("Cancel");
	home_mechanical_button(cancel,FALSE);
	g_signal_connect(cancel,"clicked",G_CALLBACK(dock_cancel),NULL);
	gtk_box_append(GTK_BOX(actions),cancel);
	GtkWidget *save=gtk_button_new_with_label("Save");
	home_mechanical_button(save,TRUE);
	g_signal_connect(save,"clicked",G_CALLBACK(dock_save),NULL);
	gtk_box_append(GTK_BOX(actions),save);
	display_settings_body=display_settings_new(display_close);
	gtk_overlay_add_overlay(GTK_OVERLAY(home_settings),display_settings_body);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(home_settings),display_settings_body,TRUE);
	gtk_widget_set_visible(display_settings_body,FALSE);
	shortcuts_body=shortcut_settings_new(shortcuts_close);
	gtk_overlay_add_overlay(GTK_OVERLAY(home_settings),shortcuts_body);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(home_settings),shortcuts_body,TRUE);
	gtk_widget_set_visible(shortcuts_body,FALSE);
	home_rules_body=window_rules_new(FALSE,home_rules_close,home_rules_conceal);
	if(shell.machined)gtk_widget_add_css_class(home_rules_body,"shell-settings-plate");
	gtk_overlay_add_overlay(GTK_OVERLAY(home_settings),home_rules_body);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(home_settings),home_rules_body,TRUE);
	gtk_widget_set_visible(home_rules_body,FALSE);
}

static void empty_input(GtkWidget *widget, gpointer data) {
	(void)data;
	GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(widget));
	if (surface != NULL) {
		cairo_region_t *empty = cairo_region_create();
		gdk_surface_set_input_region(surface, empty);
		cairo_region_destroy(empty);
	}
}

GtkWindow *paint_only_layer(const char *name, const char *title,
		GtkDrawingAreaDrawFunc draw, GtkWidget **canvas) {
	GtkWindow *layer = GTK_WINDOW(gtk_window_new());
	gtk_window_set_title(layer, title);
	gtk_window_set_decorated(layer, FALSE);
	gtk_widget_set_focusable(GTK_WIDGET(layer), FALSE);
	gtk_widget_add_css_class(GTK_WIDGET(layer), "mothership-shell");
	gtk_layer_init_for_window(layer);
	gtk_layer_set_namespace(layer, name);
	gtk_layer_set_keyboard_mode(layer, KEYS_NONE);
	for (int edge = 0; edge < 4; ++edge) gtk_layer_set_anchor(layer, edge, TRUE);
	if (canvas) {
		*canvas=gtk_drawing_area_new();
		gtk_widget_set_focusable(*canvas,FALSE);
		gtk_widget_set_can_target(*canvas,FALSE);
		gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(*canvas),draw,NULL,NULL);
		gtk_window_set_child(layer,*canvas);
	}
	g_signal_connect(layer, "realize", G_CALLBACK(empty_input), NULL);
	g_signal_connect(layer, "map", G_CALLBACK(empty_input), NULL);
	return layer;
}

// Keep a transparent one-pixel node even before the initial allocation
// and across dock/menu transitions. It never joins the Wayland input region.
static void mark_clear_buffer(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer unused) {
	(void)area;(void)w;(void)h;(void)unused;
	cairo_set_operator(cr,CAIRO_OPERATOR_SOURCE);
	cairo_set_source_rgba(cr,0,0,0,0);
	cairo_paint(cr);
}

char *panel_saved_gtk_theme(void) {
	g_autofree char *path = g_build_filename(g_get_user_config_dir(), "gtk-4.0", "settings.ini", NULL);
	g_autoptr(GKeyFile) settings = g_key_file_new();
	if (!g_key_file_load_from_file(settings, path, G_KEY_FILE_NONE, NULL)) {
		return NULL;
	}
	return g_key_file_get_string(settings, "Settings", "gtk-theme-name", NULL);
}

struct panel_theme_styles { GtkCssProvider *base,*pack; };
static struct panel_theme_styles *shown_theme_styles;

static void theme_css_error(GtkCssProvider *provider,GtkCssSection *section,const GError *error,gpointer data) {
	(void)provider;(void)section;
	if(error->domain==GTK_CSS_PARSER_WARNING) return;
	*(gboolean *)data=TRUE;
	g_warning("Mothership shell style: %s",error->message);
}

void panel_theme_free(void *styles) {
	struct panel_theme_styles *theme=styles;
	if(!theme) return;
	g_object_unref(theme->base);
	g_object_unref(theme->pack);
	g_free(theme);
}

void *panel_theme_prepare(const char *base,const char *pack_css,const char *path) {
	struct panel_theme_styles *theme=g_new0(struct panel_theme_styles,1);
	theme->base=gtk_css_provider_new();
	theme->pack=gtk_css_provider_new();
	gboolean invalid=FALSE;
	gulong base_error=g_signal_connect(theme->base,"parsing-error",G_CALLBACK(theme_css_error),&invalid);
	gulong pack_error=g_signal_connect(theme->pack,"parsing-error",G_CALLBACK(theme_css_error),&invalid);
	gtk_css_provider_load_from_string(theme->base,base);
	if(path && *path) gtk_css_provider_load_from_path(theme->pack,path);
	else if(pack_css && *pack_css) gtk_css_provider_load_from_string(theme->pack,pack_css);
	g_signal_handler_disconnect(theme->base,base_error);
	g_signal_handler_disconnect(theme->pack,pack_error);
	if(!invalid) return theme;
	panel_theme_free(theme);
	return NULL;
}

void panel_theme_install(void *styles) {
	struct panel_theme_styles *theme=styles;
	GdkDisplay *display=gdk_display_get_default();
	if(shown_theme_styles==theme) return;
	if(shown_theme_styles) {
		gtk_style_context_remove_provider_for_display(display,GTK_STYLE_PROVIDER(shown_theme_styles->pack));
		gtk_style_context_remove_provider_for_display(display,GTK_STYLE_PROVIDER(shown_theme_styles->base));
	}
	shown_theme_styles=theme;
	if(theme) {
		gtk_style_context_add_provider_for_display(display,GTK_STYLE_PROVIDER(theme->base),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
		gtk_style_context_add_provider_for_display(display,GTK_STYLE_PROVIDER(theme->pack),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION+3);
	}
}

static void theme_redraw_tree(GtkWidget *widget) {
	gtk_widget_queue_draw(widget);
	for(GtkWidget *child=gtk_widget_get_first_child(widget);child;child=gtk_widget_get_next_sibling(child))
		theme_redraw_tree(child);
}

void panel_theme_redraw(void) {
	map_tag_palette();
	update_dock();
	map_hud_theme_changed();
	theme_redraw_tree(GTK_WIDGET(window));
}
int panel_init(void) {
	map_tag_palette();
	if (!gtk_init_check() || gtk_layer_get_protocol_version() < 4) {
		return 0;
	}
	/* The named GTK app theme belongs to client processes only. */
	g_object_set(gtk_settings_get_default(),
		"gtk-theme-name", "Default",
		"gtk-interface-color-scheme", GTK_INTERFACE_COLOR_SCHEME_DEFAULT,
		NULL);
	window = GTK_WINDOW(gtk_window_new());
	gtk_window_set_title(window, "Mothership Command Center");
	gtk_window_set_default_size(window, 1, 1);
	gtk_window_set_resizable(window, TRUE);
	gtk_window_set_decorated(window, FALSE);
	gtk_layer_init_for_window(window);
	gtk_layer_set_namespace(window, "mothership-command-center");
	for(int edge=0;edge<4;edge++) gtk_layer_set_anchor(window,edge,TRUE);
	gtk_layer_set_keyboard_mode(window, KEYS_NONE);

	gtk_widget_add_css_class(GTK_WIDGET(window), "mothership-shell");
	map_hud_init();
	map_hud_set_stealth_handler(stealth_node);
	map_hud_set_selection_handler(map_selection_changed);
	map_hud_set_cryo_handler(cryo_node);
	map_hud_set_turn_back_handler(turn_back_from_map);
	map_pointer_init(window);
	GtkWidget *overlay = gtk_overlay_new();
	gtk_window_set_child(window, overlay);
	GtkWidget *viewport=gtk_drawing_area_new();
	gtk_widget_set_can_target(viewport,FALSE);
	gtk_widget_set_focusable(viewport,TRUE);
	g_signal_connect(viewport,"resize",G_CALLBACK(viewport_changed),NULL);
	gtk_overlay_set_child(GTK_OVERLAY(overlay),viewport);
	map_clear_buffer=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(map_clear_buffer),mark_clear_buffer,NULL,NULL);
	gtk_widget_set_size_request(map_clear_buffer,1,1);
	gtk_widget_set_halign(map_clear_buffer,GTK_ALIGN_START);
	gtk_widget_set_valign(map_clear_buffer,GTK_ALIGN_START);
	gtk_widget_set_can_target(map_clear_buffer,FALSE);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),map_clear_buffer);
	form = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_widget_set_focusable(form, TRUE);
	gtk_widget_add_css_class(form, "mothership-controls");
	gtk_widget_set_margin_start(form, 12);
	gtk_widget_set_margin_end(form, 12);
	gtk_widget_set_margin_top(form, 8);
	gtk_widget_set_margin_bottom(form, 8);
	gtk_widget_set_halign(form,GTK_ALIGN_END);
	gtk_widget_set_valign(form,GTK_ALIGN_END);
	gtk_widget_set_size_request(form,450,-1);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay), form);
	entry_button = gtk_button_new_with_label("Command Center");
	gtk_widget_set_halign(entry_button, GTK_ALIGN_END);
	gtk_widget_set_valign(entry_button, GTK_ALIGN_END);
	gtk_widget_set_margin_end(entry_button,12);
	gtk_widget_set_margin_bottom(entry_button,12);
	g_signal_connect(entry_button, "clicked", G_CALLBACK(toggle_center), GINT_TO_POINTER(TRUE));
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay), entry_button);
	normal = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	gtk_box_append(GTK_BOX(form), normal);
	GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	gtk_box_append(GTK_BOX(normal), bar);
	GtkWidget *heading = gtk_label_new("Command Center");
	gtk_widget_add_css_class(heading, "heading");
	gtk_widget_add_css_class(heading, "shell-system-title");
	gtk_box_append(GTK_BOX(bar), heading);
	title = gtk_label_new("Connecting…");
	gtk_widget_add_css_class(title,"shell-readout");
	gtk_label_set_ellipsize(GTK_LABEL(title),PANGO_ELLIPSIZE_END);
	gtk_widget_set_hexpand(title, TRUE);
	gtk_label_set_xalign(GTK_LABEL(title), 0);
	gtk_box_append(GTK_BOX(bar), title);
	add_settings_button(GTK_BOX(bar));
	GtkWidget *hide = gtk_button_new_with_label("Hide");
	g_signal_connect(hide, "clicked", G_CALLBACK(toggle_center), GINT_TO_POINTER(FALSE));
	gtk_box_append(GTK_BOX(bar), hide);

	GtkWidget *create_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_append(GTK_BOX(normal), create_row);
	entry = gtk_entry_new();
	gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "Node name");
	gtk_entry_set_max_length(GTK_ENTRY(entry), 32);
	gtk_widget_set_hexpand(entry, TRUE);
	gtk_box_append(GTK_BOX(create_row), entry);
	g_signal_connect(entry, "changed", G_CALLBACK(text_changed), NULL);
	g_signal_connect(entry, "activate", G_CALLBACK(submit), GINT_TO_POINTER(1));
	GtkGesture *gesture = gtk_gesture_click_new();
	gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(gesture), GTK_PHASE_CAPTURE);
	g_signal_connect(gesture, "pressed", G_CALLBACK(open_input), NULL);
	gtk_widget_add_controller(entry, GTK_EVENT_CONTROLLER(gesture));
	create = button("Create Node", 1, create_row);

	GtkWidget *lists = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	gtk_widget_set_vexpand(lists, TRUE);
	gtk_box_append(GTK_BOX(normal), lists);
	nodes = list_column(lists, "Nodes");
	windows = list_column(lists, "Live windows");

	GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_append(GTK_BOX(normal), actions);
	move = button("Attach / Move", 2, actions);
	fly = button("Connect", 3, actions);
	home = button("Home", 4, actions);
	terminal = button("Terminal", 5, actions);
	files = button("File Manager", 6, actions);
	GtkWidget *screenshot_entry = gtk_button_new_with_label("Screenshot");
	gtk_box_append(GTK_BOX(actions), screenshot_entry);
	node_layouts = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_append(GTK_BOX(normal), node_layouts);
	layout_buttons[0] = button("Stack", 8, node_layouts);
	layout_buttons[1] = button("Float", 9, node_layouts);
	layout_buttons[2] = button("Flow", 10, node_layouts);
	next_stack = button("Next window", 11, node_layouts);

	status = gtk_label_new("");
	gtk_widget_add_css_class(status,"shell-readout");
	gtk_label_set_xalign(GTK_LABEL(status), 0);
	gtk_label_set_ellipsize(GTK_LABEL(status), PANGO_ELLIPSIZE_END);
	gtk_box_append(GTK_BOX(form), status);
	init_map_settings();
	init_home_controls(GTK_OVERLAY(overlay));
	init_turn_back(GTK_OVERLAY(overlay));
	theme_switcher_init(GTK_OVERLAY(overlay),theme_closed);
	wallpaper_picker_init(GTK_OVERLAY(overlay),wallpaper_closed);
	screenshot_init(window, GTK_OVERLAY(overlay), screenshot_entry,
		prepare_screenshot, schedule_region, panel_home_notice);
	// Both toast overlays paint and pick in front of all Panel dialogs.
	notice_toast_init(GTK_OVERLAY(overlay),toast_anchor_dialog,schedule_region);
	GtkGesture *dismiss_popup=gtk_gesture_click_new();
	gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(dismiss_popup),GTK_PHASE_CAPTURE);
	g_signal_connect(dismiss_popup,"pressed",G_CALLBACK(dismiss_popup_press),NULL);
	g_signal_connect(dismiss_popup,"released",G_CALLBACK(dismiss_popup_release),NULL);
	gtk_widget_add_controller(GTK_WIDGET(window),GTK_EVENT_CONTROLLER(dismiss_popup));
	g_signal_connect(window,"notify::is-active",G_CALLBACK(lose_window_focus),NULL);
	GtkEventController *repeat_guard=gtk_event_controller_key_new();
	gtk_event_controller_set_propagation_phase(repeat_guard,GTK_PHASE_CAPTURE);
	g_signal_connect(repeat_guard,"key-pressed",G_CALLBACK(shell_key_repeat),NULL);
	gtk_widget_add_controller(GTK_WIDGET(window),repeat_guard);
	GtkEventController *keys = gtk_event_controller_key_new();
	g_signal_connect(keys, "key-pressed", G_CALLBACK(key_pressed), NULL);
	g_signal_connect(repeat_guard,"key-released",G_CALLBACK(key_released),NULL);
	gtk_widget_add_controller(GTK_WIDGET(window), keys);
	g_signal_connect(window, "close-request", G_CALLBACK(close_window), NULL);
	g_signal_connect(gtk_settings_get_default(),"notify::gtk-enable-animations",G_CALLBACK(animations_changed),NULL);
	refresh_actions();
	set_expanded(FALSE);
	gtk_window_set_focus(window,viewport);
	return 1;
}

void panel_run(void) {
	loop = g_main_loop_new(NULL, FALSE);
	g_main_loop_run(loop);
	cancel_connect_relay();
	g_main_loop_unref(loop);
}

static gboolean quit_loop(gpointer data) {
	g_main_loop_quit(loop);
	return G_SOURCE_REMOVE;
}

void panel_quit(void) {
	g_idle_add(quit_loop, NULL);
}
