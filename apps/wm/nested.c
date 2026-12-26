//go:build linux && cgo && wlroots

#include <errno.h>
#include <linux/input-event-codes.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <wayland-client-core.h>
#include <wayland-server-core.h>
#include <wlr/backend/wayland.h>
#include <wlr/backend/drm.h>
#include <wlr/backend/headless.h>
#include <wlr/backend/session.h>
#include <wlr/render/allocator.h>
#include <wlr/render/gles2.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_damage_ring.h>
#include <wlr/types/wlr_data_control_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_ext_data_control_v1.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_linux_drm_syncobj_v1.h>
#include <wlr/types/wlr_presentation_time.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/transform.h>
#include <wlr/util/edges.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include <wlr/types/wlr_xdg_foreign_v1.h>
#include <wlr/types/wlr_xdg_foreign_v2.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/xcursor.h>

#include "nested-seat.h"
#include "nested-parent.h"
#include "generated-map-pointer.h"
#include "../../internal/shellpaint/paint.h"
#include "../../internal/wayland/map-frame.h"
#include "nested-layout.h"
#include "flow-group.h"
#include "flow-order.h"
#include "strip-motion.h"
#include "node-motion.h"
#include "node-contour.h"
#include "group-chrome.h"

enum { WINDOW_CHROME_GROUP_COLUMNS=100,WINDOW_CHROME_GROUP_ROWS };
#include "window-chrome.h"
#include "window-decoration.h"
#include "window-status.h"
#include "window-tabs.h"
#include "video-frost.h"
#include "scene-glass.h"
#include "render-debug.h"
#include "preview-projection.h"
#include "window-icon.h"
#include "stage-scale.h"
#include "surface-sync.h"
#include "owned-preview.h"
#include "screenshot-capture.h"
#include "pip-shell.h"
#include "window-attention.h"
#include "panel-identity.h"
#include "input-method.h"
#include "night-watch.h"
#include "screencast.h"
#include <wlr/render/color.h>

enum control_phase {
	STARTING,
	SERVING,
	STARTUP_INTERRUPTED,
};

struct mothership_control {
	atomic_int phase;
	int parent_fd;
	int stop_write_fd;
};

struct mothership_control *mothership_control_create(int parent_fd, int stop_write_fd) {
	struct mothership_control *control = calloc(1, sizeof(*control));
	if (control != NULL) {
		atomic_init(&control->phase, STARTING);
		control->parent_fd = parent_fd;
		control->stop_write_fd = stop_write_fd;
	}
	return control;
}

void mothership_control_destroy(struct mothership_control *control) {
	free(control);
}

int mothership_control_serve(struct mothership_control *control) {
	int expected = STARTING;
	return atomic_compare_exchange_strong(&control->phase, &expected, SERVING);
}

void mothership_control_interrupt(struct mothership_control *control) {
	int expected = STARTING;
	if (atomic_compare_exchange_strong(&control->phase, &expected, STARTUP_INTERRUPTED)) {
		/* wlroots can block in a parent roundtrip before servicing the stop pipe.
		 * Shutdown only our own connection, never libwayland state or the peer's listener. */
		if(control->parent_fd>=0) {
			while (shutdown(control->parent_fd, SHUT_RDWR) < 0 && errno == EINTR) {}
			return;
		}
	}
	if (expected == SERVING || control->parent_fd<0) {
		/* Both pipe ends stay open until the control watcher has returned. */
		const char wake = 1;
		while (write(control->stop_write_fd, &wake, sizeof(wake)) < 0 && errno == EINTR) {
		}
	}
}

struct xdg_view;
struct shell_panel;

struct domain_member {
	uint64_t id;
	uint64_t epoch;
};

enum { PIN_MAP_MAX = 96, PIN_CLICK_SLOP = 6 };
// Window Rules: at most 32 float rules, compared when a toplevel maps.
enum { FLOAT_RULES_MAX = 32, FLOAT_RULE_APP_MAX = 256, FLOAT_RULE_TEXT_MAX = 512 };
struct float_rule {
	char app[FLOAT_RULE_APP_MAX];
	uint32_t condition;
	char text[FLOAT_RULE_TEXT_MAX];
};

struct pin_tile {
	struct wlr_scene_tree *tree;
	struct wlr_scene_buffer *face, *image;
	struct wlr_box box;
	uint64_t id, generation;
	int width, height;
	float scale;
	unsigned theme_generation;
};

struct pin_item {
	struct xdg_view *view;
	struct wlr_box box;
};

struct window_unfold {
	int64_t started;
	double from, progress;
};

// A quick run of switches can still show the Nodes before the last one.
enum { NODE_LEAVING = 3 };

struct nested {
	struct wl_display *server;
	struct nested_parent parent_window;
	struct wlr_backend *backend;
	struct wlr_session *hw_session;
	bool native_output,headless_test;
	struct wl_listener native_added,session_active,session_destroy;
	struct wlr_output *output;
	struct wlr_output_cursor *cursor;
	struct wlr_xcursor_theme *cursor_theme;
	struct wlr_xcursor_image *cursor_image;
	bool cursor_visible;
	int cursor_size,cursor_pixels;
	struct wlr_scene_output *scene_output;
	struct render_debug *render_debug;
	struct {bool pending;int w,h,hz,scale;} display_request;
	uint64_t reveal_ack;
	int64_t reveal_start;
	bool revealing;
	struct wlr_box aperture;
	struct wlr_scene_rect *background;
	struct wlr_scene *scene;
	struct wlr_scene_tree *wallpaper_tree, *app_tree, *hud_tree, *shell_tree, *node_strip_tree;
	struct wlr_scene_tree *dialog_tree;
	// The committed Window Rules float table and the one being received.
	struct float_rule float_rules[FLOAT_RULES_MAX], float_pending[FLOAT_RULES_MAX];
	int float_rule_count, float_pending_count;
	bool float_pending_open;
	// A Window Rules pick: the compositor owns input until it ends.
	struct {
		bool active, drawn_valid;
		uint32_t serial;
		uint64_t hover;
		struct wlr_box drawn;
		int drawn_w, drawn_h, drawn_scale;
		struct wlr_scene_buffer *overlay;
	} rule_pick;
	struct pip_shell *pip;
	struct wlr_box pip_home_area;
	bool pip_home_covered;
	struct wl_list dialogs;
	struct wlr_scene_tree *node_switcher_tree;
	struct wlr_box node_strip;
	struct {
		struct wlr_scene_rect *background,*ring,*placeholder,*focus_marks[9],*pin_mark[4];
		struct wlr_scene_rect *attention[ATTENTION_ROWS],*attention_sweep;
		struct wlr_scene_buffer *image,*icon;
		uint64_t id;
		int painted_left,painted_right,painted_top,painted_height;
		struct wlr_box painted, reorder_from;
		double focus_ink,focus_from,focus_to;
		double attention_ink,attention_from,attention_to;
		int64_t focus_start_ms,attention_start_ms;
		// A new window's card fades in; a closed window's card is kept
		// as a fading copy until it has sunk out of the tray.
		int64_t enter_start_ms,leave_start_ms;
		int leave_image_y,leave_icon_y;
		// How far the card has parked: 0 shows the live preview with the icon
		// in its corner, 1 only the large centered icon.
		double park,park_from,park_to;
		int64_t park_start_ms;
		// Which received icon the node holds; 0 for none.
		uint64_t icon_serial;
		// How many windows share the card's frame, as last drawn.
		struct wlr_scene_buffer *tabs;
		struct {int count;double scale;unsigned theme;} tabs_drawn;
	} preview[NODE_WINDOWS];
	// The focus marker while it travels between cards.
	struct wlr_scene_rect *strip_marker[9];
	struct wlr_scene_tree *strip_marker_tree;
	struct {
		uint64_t to;
		enum strip_marker_mode mode;
		int64_t start;
		struct strip_box from,drawn;
		bool drawn_valid;
	} strip_focus;
	// The hovered card, and the one whose preview a click has dismissed until
	// the pointer leaves it.
	uint64_t strip_hover,strip_hover_done;
	// The shell's open card menu lights its card's edge; a card press waits
	// for its release over the same card.
	uint64_t card_menu_id;
	bool card_menu_lit;
	struct { uint64_t id; double x, y; } card_press;
	double strip_cursor_y;
	double return_cursor_x;
	uint64_t return_hover;
	bool return_previews_shown;
	double strip_offset;
	int last_window_count,last_window_overflow,last_overflow_attention;
	// Attention marks: start order for replay, Panel quiet while the
	// current Node runs silent, and a pending +N pulse.
	uint64_t attention_order;
	bool attention_quiet,attention_overflow_pulse;
	uint64_t picker_mark_id;
	// The exact window Alt+Tab stands on, which may be a hidden tab.
	uint64_t picker_tab_id;
	uint64_t cycle_ids[NODE_WINDOWS],picker_ids[NODE_WINDOWS];
	int cycle_count,picker_count;
	bool cycle_has_origin;
	struct wlr_scene_tree *picker_tree;
	struct wlr_box picker_tiles[NODE_WINDOWS];
	struct wlr_scene_buffer *picker_preview[NODE_WINDOWS],*picker_icon[NODE_WINDOWS];
	uint64_t picker_icon_serial[NODE_WINDOWS];
	struct wlr_scene_rect *picker_attention[NODE_WINDOWS][ATTENTION_ROWS];
	struct wlr_scene_tree *picker_focus_tree;
	struct wlr_scene_rect *picker_focus_face,*picker_focus_marks[9];
	struct wlr_scene_buffer *picker_focus_image[FLOW_GROUP_MAX];
	struct wlr_box picker_focus_from,picker_focus_now;
	struct preview_projection picker_beam;
	double picker_rail_before,picker_rail_from,picker_rail_to;
	int64_t picker_rail_started,picker_light_start;
	double picker_light,picker_light_from;
	bool picker_lit;
	bool picker_rail_sliding;
	uint64_t picker_focus_id;
	int picker_scale,preview_height;
	// Raised when the Panel must be asked again for every card icon.
	unsigned icon_round;
	uint64_t icon_serial;
	int64_t picker_focus_started;
	uint32_t picker_serial;
	bool picker_keyboard;
	bool strip_motion;
	// Dock and slip between Home and Nodes. The arriving Node is the live
	// projection in app_tree; each leaving Node keeps its frames in its own
	// tree, without input, until it has gone. See node-motion.h.
	struct {
		bool enabled, active, waiting, home, resumed;
		int64_t deadline;
		// The shown Node's place in key order, or 0 before the Panel sends one.
		int order;
		struct node_tween hud;
		struct node_layer in, resume;
		struct node_contour contour;
		struct node_leaving {
			struct wlr_scene_tree *root, *tree;
			struct node_contour contour;
			struct node_layer layer;
			struct xdg_view *views[NODE_WINDOWS];
			int count;
			bool used, framed;
			uint64_t serial;
		} leaving[NODE_LEAVING];
		uint64_t serial;
	} node_motion;
	// The key tab over the focused window while Meta is held.
	struct {
		struct wl_event_source *timer;
		uint64_t id;
		int64_t last;
		double risen;
		bool up;
	} keys;
	struct shell_panel *wallpaper, *panel, *map_hud, *node_telemetry;
	struct shell_panel *node_switcher;
	struct wl_resource *map_pointer;
	struct {
		struct wl_event_source *pid_source;
		int pid_fd;
		pid_t panel_pid;
		struct panel_identity identity;
		struct wl_resource *resource;
		bool opening, pending, active;
		uint64_t window, targets[NODE_WINDOWS];
		size_t target_count;
	} screenshot;
	bool map_aim_enabled,map_aim_valid;
	double map_aim_x,map_aim_y;
	bool fleet_input_enabled, comms_map, video_frost_requested;
	int video_frost_margin;
	int dock_gap,sent_dock_gap;
	bool dock_gap_control;
	// Night watch: temperatures in kelvin; 6500 is off. The current one is
	// set as the output's gamma table on the next frame while dirty.
	struct {
		double from,to,shown;
		int64_t start_us;
		unsigned ramp_ms;
		bool dirty;
	} night;
	// Transmit: capture globals for the ScreenCast backend only.
	struct screencast *screencast;
	enum map_tray_corner video_frost_tray;
	struct video_frost *video_frost;
	struct {
		struct scene_glass *glass;
		struct wlr_box box;
		unsigned alpha;
	} scene_glass[SCENE_GLASS_COUNT];
	int fleet_margin;
	struct wl_listener new_panel;
	struct wlr_xdg_activation_v1 *activation;
	struct wl_listener request_activate;
	struct nested_seat *seat;
	// Fcitx text input; its candidate popups sit above every other layer.
	struct input_method_relay *input_method;
	struct wlr_scene_tree *input_method_tree;
	struct xdg_view *slots[NODE_WINDOWS], *drag, *focused;
	int flow_offset, flow_low, flow_high;
	int flow_slide_from, flow_slide_to, flow_slide_duration;
	int64_t flow_slide_start;
	bool flow_sliding, flow_slide_redirect;
	// Wheel stepping: travel since the last step, and the direction this
	// touchpad swipe has already stepped (0 before its first step).
	double flow_wheel;
	long long flow_wheel_at;
	int flow_wheel_spent;
	struct {
		bool active, strip_only;
		int64_t start;
		// Tray-only arrivals and departures set their own pace; 0 uses 190 ms.
		int delay, duration;
		// Minimize and restore slide the other windows on the window spring.
		bool spring;
		double remaining, flow_from, strip_from;
	} reorder;
	uint64_t next_layout_order;
	struct xdg_view *stage_painted;
	struct wlr_scene_tree *stage_overlay;
	struct {
		struct stage_scale sprite;
		struct wlr_box anchor;
	} stage_flight[FLOW_GROUP_MAX];
	int stage_flight_count;
	struct wlr_scene_tree *maximize_overlay;
	struct {
		struct stage_scale sprite;
		struct window_unfold fold;
		uint64_t id;
	} window_close[FLOW_GROUP_MAX];
	struct {
		struct stage_scale sprite;
		struct xdg_view *view;
		struct wlr_box from, painted, button;
		int64_t start;
	} maximize;
	struct {
		struct stage_scale sprite;
		struct wlr_box anchor;
		uint64_t id;
		int64_t started;
		bool opening;
		// Scale between card (0) and frame (1): where it began and is drawn.
		double from,amount;
	} tray_flight[FLOW_GROUP_MAX];
	// Stage switch: drawn scale, where this phase began, and its direction.
	double stage_amount, stage_from, stage_rail_from, stage_rail_to;
	int64_t stage_tick;
	bool stage_incoming;
	struct xdg_view *mode_slide_view;
	int mode_slide_x,mode_slide_y,mode_slide_from_x,mode_slide_from_y;
	int64_t mode_slide_start;
	// A Stage window gliding back to the center after a resize.
	bool mode_slide_stage;
	struct rect drag_rect;
	int drag_x, drag_y;
	bool drag_resize;
	struct {
		struct xdg_view *view;
		struct window_resize_preview *preview;
		struct rect start;
		double x, y;
		enum group_divider divider;
	} resize;
	enum node_layout layout;
	int visible_count;
	uint64_t next_window_id,next_group_id,next_group_order;
	struct {
		uint64_t source,target,tabs;
		int64_t since,pickup_started;
		struct rect pickup;
		double x,y,from_x,from_y;
		bool tray,moved,beam;
	} group_grab;
	// Same-app windows share one frame while the Panel's setting is on.
	bool group_by_app;
	uint64_t next_tab_id;
	// A press on one tab: a click opens it, a drag takes it off the frame.
	struct { uint64_t tab,over; double x,y,from_x,from_y; bool moved,close; } tab_grab;
	// The previous tab's picture, over the frame of the tab that is opening.
	struct { struct stage_scale sprite; uint64_t id; int64_t start,redrawn; uint32_t serial; int redraws; } tab_hold;
	struct {
		uint64_t id;
		int64_t started;
		struct rect from;
	} group_join;
	struct wlr_scene_buffer *group_ghost;
	struct wlr_scene_rect *group_marks[9],*group_tray_ring[NODE_WINDOWS][4],*strip_plate[NODE_WINDOWS][2];
	struct group_chrome *group_grips[NODE_WINDOWS/2];
	struct wl_list views;
	struct domain_member members[NODE_WINDOWS];
	uint64_t focus_order;
	bool domain_active, home_active, default_node_active;
	uint64_t home_close_id;
	int domain_fd;
	struct wl_event_source *domain_source;
	// Keep membership independent of the bounded scene projection.
	struct {
		struct wl_list windows; // newest first
		bool moved;
		uint64_t grabbed_id;
		double grab_x, grab_y;
		int count, painted_count, layout_width, layout_height;
		struct pin_item items[PIN_MAP_MAX];
		struct pin_tile tiles[PIN_MAP_MAX], peek;
		uint64_t peek_id;
		struct wlr_box peek_box;
		int peek_width,peek_height;
		bool hover_valid;
		double hover_x,hover_y;
		struct wlr_scene_tree *tree;
	} pin;
	// Coarse idle for the Mission Log: no input for IDLE_SECONDS.
	struct wl_event_source *idle_timer,*hung_timer;
	// Media decks: the clock that advances playing decks, and the focus
	// report last sent to the Panel.
	struct wl_event_source *media_timer;
	uint64_t media_focus_sent;
	// The scales of a shared frame show all its windows, not the focused one.
	bool load_total;
	int media_focus_deck;
	// The deck under a seek-line hover or drag, wheel steps toward one deck's
	// volume, and the timer that clears readouts and key lights.
	uint64_t media_aim;
	bool media_scrubbing;
	uint64_t media_wheel_view;
	long long media_wheel_at,media_readout_at;
	double media_wheel;
	struct wl_event_source *media_readout;
	int64_t last_input_ms;
	bool idle_reported;
	struct wl_listener backend_destroy;
	struct wl_listener output_destroy;
	struct wl_listener frame;
	struct wl_listener toplevel, new_popup, new_decoration;
	bool stopping;
	bool cleaning;
	bool ready;
	const char *failure;
};

struct xdg_view {
	struct nested *wm;
	struct wlr_xdg_toplevel *toplevel;
	struct wlr_xdg_toplevel_decoration_v1 *decoration;
	struct wl_listener decoration_request, decoration_destroy;
	struct wlr_scene_tree *frame, *content, *popups, *tree;
	struct wlr_scene_rect *bar, *grip;
	struct rect floating, placement, flow_base, flow_unit;
	int stage_width, stage_height;
	uint64_t group_id,group_order;
	int group_sx,group_sy;
	bool group_maximized;
	// Windows with the same nonzero tab_id share a frame. Only the open one
	// has a slot; it carries the frame's place, size and state.
	uint64_t tab_id;
	bool tab_open;
	// The user separated this window; a float rule keeps it out for good.
	bool tab_apart,tab_rule;
	struct window_chrome *chrome;
	// The app's own name from the Panel; empty or NULL falls back to the title.
	char *app_name;
	// What the frame points out, from the Panel; note may be NULL.
	struct view_load {unsigned char cpu,ram;uint32_t flags;char *note;} status;
	// The load of every window in this one's frame, and the frame the Panel
	// was last told: the oldest window's ID, or 0 for a window alone.
	struct view_load total;
	bool load_shared; // this frame shows its group's pair of scales
	uint64_t unit_sent;
	// Set while the client leaves a ping unanswered: when that ping was sent.
	int64_t hung_since,pinged_at;
	bool hung_ping;
	struct window_return_preview *return_preview;
	struct owned_preview preview_copy;
	uint64_t preview_generation;
	int content_top, content_bottom, content_edge, flow_width, flow_height;
	enum frame_kind frame_kind;
	// A recorded Flow size from Muster, applied when the Node next lays it out.
	int muster_width, muster_height;
	bool flowed_out, maximized, configured_maximized, configured_stage;
	// Matched a Window Rules float rule when it mapped. It keeps the Float
	// through its first Node membership and opens at its mapped size.
	bool rule_float;
	int rule_w, rule_h;
	int configure_w, configure_h;
	uint64_t id;
	uint64_t epoch, focused_at, home_focused_at;
	uint64_t node_order, home_order;
	int reorder_x, reorder_y;
	bool mapped, assigned, home_marker, minimized, focus_on_show;
	bool catalogued, dialog;
	// Held for Cryosleep: its process is frozen, so it gets no configure,
	// frame callback, input or focus until desktopd releases it.
	bool frozen;
	char launch_token[33];
	// Nonzero while the window asks for attention: its start order. The
	// arrival sweep of its card started at attention_pulse (ms), or 0.
	uint64_t attention;
	int64_t attention_pulse;
	struct xdg_view *dialog_parent;
	struct wl_list dialog_link;
	int slot;
	bool opening_pending;
	struct window_unfold opening;
	struct wl_list link, pin_link;
	struct wl_listener map, unmap, capture_unmap, commit, configure, destroy, tree_destroy, app_id, title;
	struct wl_listener request_maximize, request_minimize, request_move, request_resize;
	struct wl_listener set_parent, ping_timeout;
	struct screencast_window *cast;
	// The Panel's player for this window, shown as a deck in its footer.
	struct {
		uint32_t state,caps,position,length;
		long long sampled;
		char *title,*artist;
		unsigned char *art;
		int art_w,art_h;
		unsigned char levels[WINDOW_MEDIA_BANDS+2];
		int level_count;
		bool shown,art_dirty,levels_dirty;
		// When another tab handed the player over, until the Panel confirms it.
		int64_t lent;
	} media;
	// The lower edge slides when a deck comes or goes: sunk is 1 at the plain
	// edge and 0 with the whole deck. It waits for the app to grow first.
	struct { double sunk,from; int64_t start; bool up,waits; } deck;
	// The app icon on the tray card, and the round and size last asked for.
	struct {
		struct wlr_buffer *buffer;
		uint64_t serial;
		unsigned round;
		int pixels;
	} icon;
};

struct shell_panel {
	struct nested *wm;
	struct shell_panel **slot;
	struct wlr_layer_surface_v1 *layer;
	struct wlr_scene_layer_surface_v1 *scene;
	bool wants_keyboard, paint_only, compact;
	int compact_width,compact_height;
	struct wl_listener commit, map, unmap, destroy, new_popup;
};

struct shell_popup {
	struct nested *wm;
	struct wlr_xdg_popup *popup;
	struct wl_listener commit, destroy;
};

struct app_popup {
	struct nested *wm;
	struct wlr_xdg_popup *popup;
	struct wlr_xdg_surface *toplevel;
	struct wlr_scene_tree *scene;
	struct wl_listener commit, reposition, destroy, scene_destroy;
};

static void constrain_app_popup(struct app_popup *entry) {
	int x, y;
	struct wlr_scene_tree *popups = entry->toplevel->data;
	wlr_scene_node_coords(&popups->node, &x, &y);
	// The popup tree starts at the window geometry, but wlroots expects
	// the constraint in root surface coordinates.
	struct wlr_box viewport = {
		.x = entry->toplevel->geometry.x - x,
		.y = entry->toplevel->geometry.y - y,
		.width = entry->wm->parent_window.width,
		.height = entry->wm->parent_window.height,
	};
	wlr_xdg_popup_unconstrain_from_box(entry->popup, &viewport);
}

static void app_popup_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct app_popup *entry = wl_container_of(listener, entry, commit);
	if (entry->popup->base->initial_commit) constrain_app_popup(entry);
}

static void app_popup_reposition(struct wl_listener *listener, void *data) {
	(void)data;
	struct app_popup *entry = wl_container_of(listener, entry, reposition);
	constrain_app_popup(entry);
}

static void app_popup_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct app_popup *entry = wl_container_of(listener, entry, destroy);
	wlr_scene_node_destroy(&entry->scene->node);
}

static void app_popup_scene_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct app_popup *entry = wl_container_of(listener, entry, scene_destroy);
	entry->popup->base->data = NULL;
	wl_list_remove(&entry->commit.link);
	wl_list_remove(&entry->reposition.link);
	wl_list_remove(&entry->destroy.link);
	wl_list_remove(&entry->scene_destroy.link);
	free(entry);
}

static void on_app_popup(struct wl_listener *listener, void *data) {
	struct nested *wm = wl_container_of(listener, wm, new_popup);
	struct wlr_xdg_popup *popup = data;
	if (popup->parent == NULL) return; // Layer-surface popups use their own path.
	struct wlr_xdg_surface *parent = wlr_xdg_surface_try_from_wlr_surface(popup->parent);
	if (parent == NULL || parent->data == NULL) return;
	struct wlr_scene_tree *parent_scene = parent->data;
	while (parent->role == WLR_XDG_SURFACE_ROLE_POPUP) {
		parent = wlr_xdg_surface_try_from_wlr_surface(parent->popup->parent);
	}
	struct app_popup *entry = calloc(1, sizeof(*entry));
	if (entry == NULL || (entry->scene = wlr_scene_xdg_surface_create(parent_scene, popup->base)) == NULL) {
		free(entry);
		wl_resource_post_no_memory(popup->resource);
		return;
	}
	entry->wm = wm;
	entry->popup = popup;
	entry->toplevel = parent;
	popup->base->data = entry->scene;
	entry->commit.notify = app_popup_commit;
	wl_signal_add(&popup->base->surface->events.commit, &entry->commit);
	entry->reposition.notify = app_popup_reposition;
	wl_signal_add(&popup->events.reposition, &entry->reposition);
	entry->destroy.notify = app_popup_destroy;
	wl_signal_add(&popup->events.destroy, &entry->destroy);
	entry->scene_destroy.notify = app_popup_scene_destroy;
	wl_signal_add(&entry->scene->node.events.destroy, &entry->scene_destroy);
}

static void screenshot_reset(struct nested *);
static void screenshot_problem(struct nested *, const char *, bool);

static void shell_popup_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shell_popup *entry = wl_container_of(listener, entry, commit);
	if (!entry->popup->base->initial_commit) return;
	// The layer surface spans the output and is anchored at (0, 0).
	struct wlr_box viewport = {
		.width = entry->wm->parent_window.width,
		.height = entry->wm->parent_window.height,
	};
	wlr_xdg_popup_unconstrain_from_box(entry->popup, &viewport);
	wlr_xdg_surface_schedule_configure(entry->popup->base);
}

static void shell_popup_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shell_popup *entry = wl_container_of(listener, entry, destroy);
	wl_list_remove(&entry->commit.link);
	wl_list_remove(&entry->destroy.link);
	free(entry);
}

static void panel_new_popup(struct wl_listener *listener, void *data) {
	struct shell_panel *panel = wl_container_of(listener, panel, new_popup);
	struct wlr_xdg_popup *popup = data;
	if (panel->paint_only) return;
	struct shell_popup *entry = calloc(1, sizeof(*entry));
	if (entry == NULL || wlr_scene_xdg_surface_create(panel->scene->tree, popup->base) == NULL) {
		free(entry);
		wl_resource_post_no_memory(popup->resource);
		return;
	}
	entry->wm = panel->wm;
	entry->popup = popup;
	entry->commit.notify = shell_popup_commit;
	wl_signal_add(&popup->base->surface->events.commit, &entry->commit);
	entry->destroy.notify = shell_popup_destroy;
	wl_signal_add(&popup->events.destroy, &entry->destroy);
}

static void position_panel(struct shell_panel *panel) {
	if (panel == NULL || panel->wm->output == NULL || !panel->layer->initialized) {
		return;
	}
	int width = panel->wm->parent_window.width;
	int height = panel->wm->parent_window.height;
	if (width <= 12 || height <= 12) {
		return;
	}
	if (panel->compact) {
		const struct wlr_layer_surface_v1_state *state=&panel->layer->current;
		int x=(int)fmax(0,fmin(width-1,state->margin.left));
		int y=(int)fmax(0,fmin(height-1,state->margin.top));
		int w=(int)fmax(1,fmin(width-x,state->desired_width));
		int h=(int)fmax(1,fmin(height-y,state->desired_height));
		wlr_scene_node_set_position(&panel->scene->tree->node,x,y);
		if (panel->compact_width!=w || panel->compact_height!=h) {
			panel->compact_width=w;panel->compact_height=h;
			wlr_layer_surface_v1_configure(panel->layer,w,h);
		}
		return;
	}
	// One GTK window owns the home dock, keyboard mode and its menus.
	// The shell restricts hits to its actual visible controls using a
	// Wayland input region; the rest of this viewport is transparent.
	wlr_scene_node_set_position(&panel->scene->tree->node, 0, 0);
	wlr_layer_surface_v1_configure(panel->layer, width, height);
}

static bool home_fleet(const struct nested *wm) {
	return wm->home_active && !wm->default_node_active;
}

static void pin_reset_layout(struct nested *);
static void pin_hide_tiles(struct nested *);

static void refresh_blank_shell(struct nested *wm) {
	bool blank=wm->home_active && wm->visible_count==0;
	nested_seat_blank_shell(wm->seat,blank && wm->panel && wm->panel->layer->surface->mapped
		? wm->panel->layer->surface : NULL);
}

static void panel_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shell_panel *panel = wl_container_of(listener, panel, commit);
	struct wlr_layer_surface_v1 *layer = panel->layer;
	if(layer->surface->mapped)
		render_debug_surface(panel->wm->render_debug,panel==panel->wm->wallpaper?RENDER_WALLPAPER:
			panel==panel->wm->map_hud?RENDER_MAP:RENDER_PANEL,0,layer->surface);
	if (layer->initial_commit || (panel->compact && (layer->current.committed &
			(WLR_LAYER_SURFACE_V1_STATE_DESIRED_SIZE|WLR_LAYER_SURFACE_V1_STATE_MARGIN)))) {
		position_panel(panel);
	}
	bool wants = !panel->paint_only && layer->surface->mapped && layer->current.keyboard_interactive ==
		ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND;
	if (wants != panel->wants_keyboard) {
		panel->wants_keyboard = wants;
		nested_seat_panel(panel->wm->seat, layer->surface, wants);
	}
}

static void panel_map(struct wl_listener *listener, void *data) {
	(void)data;
	struct shell_panel *panel = wl_container_of(listener, panel, map);
	if (panel == panel->wm->map_hud && !wl_list_empty(&panel->wm->pin.windows) && panel->wm->output)
		wlr_output_schedule_frame(panel->wm->output);
	if (panel->paint_only) return;
	refresh_blank_shell(panel->wm);
	puts("SHELL_READY");
	fflush(stdout);
}

static void panel_unmap(struct wl_listener *listener, void *data) {
	(void)data;
	struct shell_panel *panel = wl_container_of(listener, panel, unmap);
	if (panel == panel->wm->map_hud && !wl_list_empty(&panel->wm->pin.windows) && panel->wm->output)
		wlr_output_schedule_frame(panel->wm->output);
	if (panel->compact) panel->compact_width=panel->compact_height=0;
	if (!panel->paint_only) {
		pin_reset_layout(panel->wm);
		if (panel == panel->wm->panel)
			screenshot_problem(panel->wm, "The Panel closed.", true);
		nested_seat_cancel_node_switch(panel->wm->seat);
		nested_seat_cancel_map_pointer(panel->wm->seat);
		nested_seat_blank_shell(panel->wm->seat,NULL);
		panel->wants_keyboard = false;
		nested_seat_panel(panel->wm->seat, panel->layer->surface, false);
	}
}

static void map_pointer_detach(struct nested *);

static void panel_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shell_panel *panel = wl_container_of(listener, panel, destroy);
	struct nested *wm = panel->wm;
	// A Panel that closes its surface before its map pointer (a handoff)
	// must not leave card menu, attention or picker state for the next one.
	bool watched = !panel->paint_only && wm->map_pointer;
	if (!panel->paint_only) {
		if (panel == panel->wm->panel) screenshot_reset(panel->wm);
		nested_seat_cancel_node_switch(panel->wm->seat);
		nested_seat_cancel_map_pointer(panel->wm->seat);
		nested_seat_blank_shell(panel->wm->seat,NULL);
		nested_seat_panel(panel->wm->seat, panel->layer->surface, false);
		panel->wm->fleet_input_enabled=false;
		panel->wm->map_pointer=NULL;
		panel->wm->home_close_id=0;
		pin_reset_layout(panel->wm);
		for(unsigned i=0;i<SCENE_GLASS_COUNT;i++) panel->wm->scene_glass[i].alpha=0;
		panel->wm->display_request.pending=false;
		panel->wm->video_frost_requested=false;
		panel->wm->video_frost_tray=MAP_TRAY_HIDDEN;
		video_frost_hide(panel->wm->video_frost);
		panel->wm->map_aim_enabled=panel->wm->map_aim_valid=false;
	}
	*panel->slot = NULL;
	wl_list_remove(&panel->commit.link);
	wl_list_remove(&panel->map.link);
	wl_list_remove(&panel->unmap.link);
	wl_list_remove(&panel->destroy.link);
	wl_list_remove(&panel->new_popup.link);
	free(panel);
	if (watched) map_pointer_detach(wm);
}

static void on_new_panel(struct wl_listener *listener, void *data) {
	struct nested *wm = wl_container_of(listener, wm, new_panel);
	struct wlr_layer_surface_v1 *layer = data;
	struct shell_panel **slot;
	struct wlr_scene_tree *tree;
	if (strcmp(layer->namespace, "mothership-wallpaper") == 0) {
		slot = &wm->wallpaper;
		tree = wm->wallpaper_tree;
	} else if (strcmp(layer->namespace, "mothership-center-map") == 0) {
		slot = &wm->map_hud;
		tree = wm->hud_tree;
	} else if (strcmp(layer->namespace, "mothership-command-center") == 0) {
		slot = &wm->panel;
		tree = wm->shell_tree;
	} else if (strcmp(layer->namespace,"mothership-node-telemetry")==0 && wm->panel &&
			wl_resource_get_client(layer->resource)==wl_resource_get_client(wm->panel->layer->resource)) {
		slot=&wm->node_telemetry;
		tree=wm->shell_tree;
	} else if (strcmp(layer->namespace, "mothership-node-switcher") == 0 && wm->panel &&
			wl_resource_get_client(layer->resource) == wl_resource_get_client(wm->panel->layer->resource)) {
		slot = &wm->node_switcher;
		tree = wm->node_switcher_tree;
	} else {
		wlr_layer_surface_v1_destroy(layer);
		return;
	}
	if (*slot != NULL || wm->output == NULL ||
			(layer->output != NULL && layer->output != wm->output)) {
		wlr_layer_surface_v1_destroy(layer);
		return;
	}
	layer->output = wm->output;
	struct shell_panel *panel = calloc(1, sizeof(*panel));
	if (panel == NULL) {
		wlr_layer_surface_v1_destroy(layer);
		return;
	}
	panel->scene = wlr_scene_layer_surface_v1_create(tree, layer);
	if (slot==&wm->wallpaper) video_frost_raise(wm->video_frost);
	if (panel->scene == NULL) {
		free(panel);
		wlr_layer_surface_v1_destroy(layer);
		return;
	}
	panel->paint_only = slot!=&wm->panel;
	panel->compact = slot==&wm->node_telemetry;
	panel->slot = slot;
	*slot = panel;
	panel->wm = wm;
	panel->layer = layer;
	panel->commit.notify = panel_commit;
	wl_signal_add(&layer->surface->events.commit, &panel->commit);
	panel->map.notify = panel_map;
	wl_signal_add(&layer->surface->events.map, &panel->map);
	panel->unmap.notify = panel_unmap;
	wl_signal_add(&layer->surface->events.unmap, &panel->unmap);
	panel->destroy.notify = panel_destroy;
	wl_signal_add(&layer->events.destroy, &panel->destroy);
	panel->new_popup.notify = panel_new_popup;
	wl_signal_add(&layer->events.new_popup, &panel->new_popup);
}

static void stop(struct nested *wm, const char *reason) {
	if (wm->failure == NULL) {
		wm->failure = reason;
	}
	wm->stopping = true;
	wl_display_terminate(wm->server);
}

static int on_stop_fd(int fd, uint32_t mask, void *data) {
	(void)fd;
	(void)mask;
	stop(data, NULL);
	return 0;
}

static void on_backend_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct nested *wm = wl_container_of(listener, wm, backend_destroy);
	wl_list_remove(&listener->link);
	nested_seat_detach_local(wm->seat);
	if(wm->native_added.notify) {
		wl_list_remove(&wm->native_added.link);
		wm->native_added.notify=NULL;
	}
	wm->backend = NULL;
	if (!wm->cleaning) {
		stop(wm, wm->native_output?"native display backend ended":"parent Wayland connection ended");
	}
}

static void on_output_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct nested *wm = wl_container_of(listener, wm, output_destroy);
	screenshot_problem(wm, "The display disconnected.", true);
	wl_list_remove(&wm->frame.link);
	wl_list_remove(&listener->link);
	wm->output = NULL;
	wm->cursor = NULL; /* owned by the output */
	wm->scene_output = NULL; /* wlroots destroys it with the output. */
	if (!wm->stopping) {
		stop(wm, wm->native_output?"native display disconnected":wm->ready?NULL:"parent closed the output during startup");
	}
}

static bool domain_send(struct nested *,const char *,uint64_t);
static void pin_draw(struct nested *,struct timespec);
static void pin_forget(struct nested *,struct xdg_view *);
static bool pin_ready(const struct nested *);
static void pin_replay(struct nested *);
static uint64_t pin_at(struct nested *,double,double);
static void pin_grab(struct nested *,enum nested_move_phase,double,double);
static void select_projection(struct nested *);
static void apply_view_clip(struct xdg_view *);
static void node_motion_settle(struct nested *);
static void node_motion_frame(struct nested *,struct timespec);
static void node_motion_forget(struct xdg_view *);
static bool node_view(struct nested *);
static bool is_flow(struct nested *);
static bool is_stage(struct nested *);
static void update_return_hover(struct nested *);
static struct xdg_view *find_view(struct nested *,uint64_t);
static void request_window_close(struct xdg_view *);
static void strip_focus_view(struct nested *,struct xdg_view *);
static void focus_shown_view(struct nested *);
static void place_view(struct xdg_view *);
static void media_scrub_start(struct nested *,struct xdg_view *,double x);
static void media_scrub(struct nested *,enum nested_move_phase,double x,double y);
static void media_hover(struct nested *,bool inside,double x,double y);
static void media_aim_at(struct nested *,struct xdg_view *,double fraction,bool dragging);
static void media_forget(struct xdg_view *);
static void media_place(struct xdg_view *,bool had,bool relabel);
static void media_clock(struct nested *);
static bool media_wheel(struct nested *,double x,double y,unsigned axis,double delta);
static void send_focused_window(struct nested *);
static void send_window_units(struct nested *);
static void window_units_forget(struct nested *);
static void frame_load(struct xdg_view *,struct xdg_view **,int,struct window_frame *);
static void strip_reveal_window(struct nested *,struct xdg_view *);
static void group_frame(struct nested *,struct timespec);
static void flow_reorder_finish(struct nested *);
static void decorate_frames(struct nested *);
static void keys_frame(struct nested *,int64_t);
static void deck_slides_frame(struct nested *,int64_t);
static void tab_hold_clear(struct nested *);
static bool tab_hold_capture(struct xdg_view *,struct wlr_scene_tree *parent);
static void tab_hold_frame(struct nested *);
static void resize_cancel(struct nested *);
static bool group_large(struct nested *wm) {
	return (is_flow(wm) || is_stage(wm)) && wm->parent_window.width>=FLOW_GROUP_MIN_WIDTH &&
		wm->parent_window.height>=FLOW_GROUP_MIN_HEIGHT;
}
static bool group_visible(struct xdg_view *v) {
	return v && v->mapped && v->tree && !v->minimized &&
		(is_stage(v->wm) || (!v->flowed_out && !v->maximized));
}
static int group_members(struct nested *wm,struct xdg_view *v,
		struct xdg_view *out[FLOW_GROUP_MAX],bool visible) {
	int n=0;
	if(!v || !v->group_id || !group_large(wm) || (visible && !group_visible(v)))return 0;
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *part=wm->slots[i];
		if(!part || part->group_id!=v->group_id || (visible && !group_visible(part)))continue;
		if(n>=FLOW_GROUP_MAX) return 0;
		int j=n++;
		while(j>0 && out[j-1]->group_order>part->group_order) {
			out[j]=out[j-1];j--;
		}
		out[j]=part;
	}
	return n;
}

static uint64_t recent_rank(struct nested *wm,struct xdg_view *v) {
	return v==wm->focused?UINT64_MAX:wm->home_active?v->home_focused_at:v->focused_at;
}
// --- Same-app tabs: queries ----------------------------------------------
// The window that shows this one's frame: its stack's open tab, or itself.
static struct xdg_view *tab_front(struct xdg_view *v) {
	if(!v || !v->tab_id || v->tab_open) return v;
	struct xdg_view *part;
	wl_list_for_each(part,&v->wm->views,link)
		if(part->tab_id==v->tab_id && part->tab_open) return part;
	return v;
}

// The stack's windows in the order they were opened, or 0 for a lone window.
static int tab_members(struct xdg_view *v,struct xdg_view *out[NODE_WINDOWS]) {
	int n=0;
	struct xdg_view *part;
	if(v->tab_id) wl_list_for_each(part,&v->wm->views,link) {
		if(part->tab_id!=v->tab_id || !part->mapped || n==NODE_WINDOWS) continue;
		int j=n++;
		while(j>0 && out[j-1]->id>part->id) {out[j]=out[j-1];j--;}
		out[j]=part;
	}
	return n>1?n:0;
}

// The window behind a card's attention mark: the open tab first.
static struct xdg_view *tab_marked(struct xdg_view *v) {
	struct xdg_view *tabs[NODE_WINDOWS];
	if(v->attention) return v;
	const int n=tab_members(v,tabs);
	for(int i=0;i<n;i++) if(tabs[i]->attention) return tabs[i];
	return NULL;
}

static struct xdg_view *group_maximized_member(struct xdg_view *members[FLOW_GROUP_MAX],int count) {
	if(count<2)return NULL;
	for(int i=0;i<count;i++)
		if(members[i]->group_maximized)return members[i];
	return NULL;
}

static bool group_shows_view(struct xdg_view *view) {
	struct xdg_view *members[FLOW_GROUP_MAX];
	int count=group_members(view->wm,view,members,true);
	struct xdg_view *maximized=group_maximized_member(members,count);
	return !maximized || maximized==view;
}

static bool restore_group_for_focus(struct xdg_view *view) {
	if(!view->group_id)return false;
	struct nested *wm=view->wm;
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *member=wm->slots[i];
		if(member==view || member->group_id!=view->group_id || !member->group_maximized)continue;
		member->group_maximized=false;
		return true;
	}
	return false;
}

static bool active_group_maximized(struct nested *wm,struct xdg_view *view) {
	if(!view || wm->focused!=view || view->slot<0 || !view->group_maximized ||
			view->minimized || (!is_flow(wm) && !is_stage(wm))) return false;
	struct xdg_view *members[FLOW_GROUP_MAX];
	return group_members(wm,view,members,true)>=2;
}

static int effective_dock_gap(struct nested *wm) {
	struct xdg_view *v=wm->focused;
	if(wm->dock_gap_control && node_view(wm) && v && v->slot>=0 && !v->minimized &&
			((is_flow(wm) && v->maximized) || active_group_maximized(wm,v))) return 0;
	return wm->dock_gap;
}

static int strip_card_height(struct nested *wm) {
	return shell_preview_height(wm->preview_height,wm->parent_window.height);
}
// Tall tray cards stand above the Node rail; the work area ends above them.
static int node_dock_rise(struct nested *wm) {
	return node_view(wm)?shell_preview_rise(strip_card_height(wm)):0;
}
static int node_dock_top_at(struct nested *wm,int height,int gap) {
	return shell_dock_top(height,gap+node_dock_rise(wm));
}
static int node_dock_top(struct nested *wm) {
	return node_dock_top_at(wm,wm->parent_window.height,effective_dock_gap(wm));
}

static struct rect stage_bounds(struct nested *wm) {
	int height=wm->parent_window.height;
	int work=node_dock_top_at(wm,height,wm->dock_gap)-SHELL_NODE_GUIDE_HEIGHT-SHELL_NODE_GUIDE_GAP;
	return stage_rect(wm->parent_window.width,work>120?work:height);
}

static struct rect group_bounds(struct nested *wm,struct xdg_view *view) {
	struct rect r=is_stage(wm)?stage_bounds(wm):view->flow_unit;
	bool vertical=is_flow(wm) && flow_vertical(wm->layout,wm->parent_window.width,wm->parent_window.height);
	if(wm->dock_gap_control && active_group_maximized(wm,view)) {
		r.height=node_dock_top(wm)-r.y;
	} else if(vertical) r.y+=wm->flow_offset;
	if(is_flow(wm) && !vertical) r.x+=wm->flow_offset;
	return r;
}

static void group_window_tiles(struct rect area,int count,int sx,int sy,
		struct rect tiles[FLOW_GROUP_MAX]) {
	flow_group_frames(area,count,sx,sy,220,140,tiles);
}

static int stage_members(struct nested *wm,struct xdg_view *view,struct xdg_view *members[FLOW_GROUP_MAX]) {
	if(!group_visible(view) || view->slot<0)return 0;
	int count=group_members(wm,view,members,true);
	struct xdg_view *maximized=group_maximized_member(members,count);
	if(maximized) {
		members[0]=maximized;
		return 1;
	}
	if(count>=2)return count;
	members[0]=view;
	return 1;
}

static bool stage_same_unit(struct nested *wm,struct xdg_view *a,struct xdg_view *b) {
	return a==b || (a && b && a->group_id && a->group_id==b->group_id && group_large(wm));
}
static int64_t group_ms(void) {
	struct timespec t;
	if(clock_gettime(CLOCK_MONOTONIC,&t)!=0)return 0;
	return t.tv_sec*1000LL+t.tv_nsec/1000000;
}

static int64_t monotonic_us(struct timespec now) {
	return (int64_t)now.tv_sec*1000000 + now.tv_nsec/1000;
}

static bool picker_protocol(struct nested *wm) {
	return wm->map_pointer && wl_resource_get_version(wm->map_pointer)>=11;
}
static bool picker_scope(struct nested *wm) {
	return wm->domain_active && !wm->revealing &&
		(!wm->home_active || wm->default_node_active);
}
static void notify_window_count(struct nested *wm) {
	int count=picker_scope(wm)?wm->visible_count:0;
	if(picker_protocol(wm) && count!=wm->last_window_count) {
		wm->last_window_count=count;
		mothership_map_pointer_v1_send_window_count(wm->map_pointer,count);
	}
}

static bool node_strip_active(struct nested *wm) {
	return wm->node_strip.width>0 && wm->panel && wm->panel->layer->surface->mapped &&
		wm->domain_active && !wm->revealing &&
		(!wm->home_active || wm->default_node_active);
}

static bool preview_on_panel(struct nested *wm,struct xdg_view *view) {
	int i=view->slot;
	return node_strip_active(wm) && i>=0 && i<wm->visible_count && wm->preview[i].id==view->id &&
		wm->preview[i].painted_right>wm->preview[i].painted_left;
}
static bool attention_ready(const struct nested *wm) {
	return wm->map_pointer && wl_resource_get_version(wm->map_pointer)>=
		MOTHERSHIP_MAP_POINTER_V1_WINDOW_ATTENTION_SINCE_VERSION;
}
static void notify_window_overflow(struct nested *wm) {
	if(!wm->map_pointer || wl_resource_get_version(wm->map_pointer)<12) return;
	int hidden=0,marked=0;
	if(picker_scope(wm))
		for(int i=0;i<wm->visible_count;i++)
			if(wm->slots[i] && !preview_on_panel(wm,wm->slots[i])) {
				hidden++;
				if(tab_marked(wm->slots[i])) marked++;
			}
	if(hidden!=wm->last_window_overflow) {
		wm->last_window_overflow=hidden;
		mothership_map_pointer_v1_send_window_overflow(wm->map_pointer,hidden);
	}
	bool pulse=wm->attention_overflow_pulse && marked>0;
	wm->attention_overflow_pulse=false;
	if(attention_ready(wm) && (marked!=wm->last_overflow_attention || pulse)) {
		wm->last_overflow_attention=marked;
		mothership_map_pointer_v1_send_window_overflow_attention(wm->map_pointer,marked,pulse);
	}
}
enum { STRIP_PLATE=4 };
// App icon on a card: two fifths of its height within these limits, or no icon
// where a tile leaves less room than the least size. A minimized window's
// parked icon is three fifths of the card height.
enum { STRIP_ICON_MIN=12, STRIP_ICON_MAX=24, STRIP_ICON_LEAST=8, STRIP_ICON_INSET=3,
	STRIP_PARKED_MIN=16, STRIP_PARKED_MAX=40 };

static int strip_pitch(struct nested *wm) {
	return shell_preview_pitch(strip_card_height(wm));
}

static double strip_limit_for(struct nested *wm,double count) {
	return fmax(0,count*strip_pitch(wm)-wm->node_strip.width);
}

static double stage_ease(double t) {
	return t*t*(3.-2.*t);
}

#define GROUP_PITCH 1.65
static double strip_group_slot(struct nested *wm,int slot,int *part,int *size) {
	*part=0;*size=1;
	double cursor=0;
	bool placed[NODE_WINDOWS]={0};
	for(int i=0;i<wm->visible_count;i++) {
		if(placed[i])continue;
		struct xdg_view *group[FLOW_GROUP_MAX];
		int n=group_members(wm,wm->slots[i],group,false);
		if(n<2) {
			if(i==slot)return cursor;
			cursor+=1;
		} else {
			for(int j=0;j<n;j++) {
				placed[group[j]->slot]=true;
				if(group[j]->slot==slot) {*part=j;*size=n;return cursor;}
			}
			cursor+=GROUP_PITCH;
		}
	}
	return cursor;
}
static struct xdg_view *strip_hit(struct nested *wm,double x,double y) {
	if(!node_strip_active(wm))return NULL;
	bool horizontal_only=isnan(y);
	// Preview tiles paint in slot order, including where they cross in a swap.
	for(int i=wm->visible_count-1;i>=0;i--) {
		struct xdg_view *v=wm->slots[i];
		if(wm->preview[i].id==v->id && x>=wm->preview[i].painted_left && x<wm->preview[i].painted_right &&
			(horizontal_only || (y>=wm->preview[i].painted_top &&
			 y<wm->preview[i].painted_top+wm->preview[i].painted_height)))return v;
	}
	return NULL;
}
static bool strip_has_group(struct nested *wm) {
	if(!group_large(wm))return false;
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *v=wm->slots[i];
		struct xdg_view *members[FLOW_GROUP_MAX];
		if(v->group_id && group_members(wm,v,members,false)>=2)return true;
	}
	return false;
}
static double strip_slot(struct nested *wm,int slot) {
	int part,n;
	return group_large(wm)?strip_group_slot(wm,slot,&part,&n):slot;
}

static double strip_limit(struct nested *wm) {
	if(group_large(wm)) {
		int part,n;
		return strip_limit_for(wm,strip_group_slot(wm,-1,&part,&n));
	}
	return strip_limit_for(wm,wm->visible_count);
}

static double strip_reveal_at(struct nested *wm,double left,double right,double offset) {
	if(left<offset) offset=left;
	else if(right>offset+wm->node_strip.width) offset=right-wm->node_strip.width;
	return fmax(0,fmin(offset,strip_limit(wm)));
}

static struct wlr_box strip_rest_tile(struct nested *wm,struct xdg_view *v,double offset) {
	struct wlr_box lane=wm->node_strip;
	int part=0,count=1;
	double position=group_large(wm)?strip_group_slot(wm,v->slot,&part,&count):v->slot;
	const int h=strip_card_height(wm),pitch=strip_pitch(wm);
	if(h<1 || lane.width<24 || v->slot<0)return (struct wlr_box){0};
	int w=count>1?(int)round(GROUP_PITCH*pitch)-10:pitch-SHELL_PREVIEW_CELL_GAP;
	int x=lane.x-(int)round(offset)+(int)round(position*pitch)+(count>1?5:(pitch-w)/2);
	struct rect box={x,lane.y+lane.height-SHELL_PREVIEW_BOTTOM-h,w,h};
	struct rect tiles[FLOW_GROUP_MAX];
	flow_group_tiles(box,count,v->group_sx,v->group_sy,3,16,11,tiles);
	struct rect tile=tiles[part];
	return (struct wlr_box){tile.x,tile.y,tile.width,tile.height};
}

static double strip_goal(struct nested *wm,struct xdg_view *v,double offset) {
	if(!v || v->slot<0 || wm->node_strip.width<=0) return offset;
	int part=0,count=1;
	double slot=group_large(wm)?strip_group_slot(wm,v->slot,&part,&count):v->slot;
	double left=slot*strip_pitch(wm),right=left+(count>=2?GROUP_PITCH:1)*strip_pitch(wm);
	if(count>=2 && right-left>wm->node_strip.width) {
		struct wlr_box tile=strip_rest_tile(wm,v,0);
		if(tile.width>0) {
			left=tile.x-wm->node_strip.x;
			right=left+tile.width;
		}
	}
	return strip_reveal_at(wm,left,right,offset);
}

static void picker_rail_frame(struct nested *wm,int64_t ms) {
	if(!wm->picker_keyboard || !wm->picker_rail_sliding) return;
	if(wm->picker_rail_started<0) wm->picker_rail_started=ms;
	double t=wm->strip_motion?fmin(1,(ms-wm->picker_rail_started)/120.):1.;
	double eased=t*(2.-t);
	wm->strip_offset=wm->picker_rail_from+(wm->picker_rail_to-wm->picker_rail_from)*eased;
	wm->picker_rail_sliding=t<1.;
	if(wm->picker_rail_sliding) wlr_output_schedule_frame(wm->output);
}

static int strip_origin(struct nested *wm) {
	return wm->node_strip.x-(int)round(fmin(wm->strip_offset,strip_limit(wm)));
}

static struct xdg_view *strip_at(struct nested *wm,double x) {
	if(!node_strip_active(wm) || x<wm->node_strip.x ||
		x>=wm->node_strip.x+wm->node_strip.width) return NULL;
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *v=wm->slots[i];
		double left=strip_origin(wm)+strip_slot(wm,i)*strip_pitch(wm);
		if(x>=left && x<left+strip_pitch(wm)) return v;
	}
	return NULL;
}

static bool scroll_node_strip(void *data,struct wlr_surface *surface,double x,double y,
		double delta,bool wheel) {
	struct nested *wm=data;
	const struct wlr_box *b=&wm->node_strip;
	if(!node_strip_active(wm) || wm->stage_flight_count || wm->picker_count || wm->picker_keyboard || wm->panel->wants_keyboard || surface!=wm->panel->layer->surface ||
		x<b->x || x>=b->x+b->width || y<b->y || y>=b->y+b->height) return false;
	flow_reorder_finish(wm);
	double next=fmax(0,fmin(strip_limit(wm),wm->strip_offset+delta*(wheel?5.:1.)));
	if(next!=wm->strip_offset) {
		wm->strip_offset=next;
		wm->strip_hover=0;
		wlr_output_schedule_frame(wm->output);
	}
	return true;
}

static void strip_clear(struct nested *wm) {
	flow_reorder_finish(wm);
	wm->strip_hover=0;
	for(int i=0;i<NODE_WINDOWS;i++) {
		wm->preview[i].id=0;
		wm->preview[i].enter_start_ms=wm->preview[i].leave_start_ms=0;
		if(wm->preview[i].image && wm->preview[i].image->buffer)
			wlr_scene_buffer_set_buffer(wm->preview[i].image,NULL);
		if(wm->preview[i].icon_serial) {
			wlr_scene_node_set_enabled(&wm->preview[i].icon->node,false);
			wlr_scene_buffer_set_buffer(wm->preview[i].icon,NULL);
			wm->preview[i].icon_serial=0;
		}
	}
	wm->strip_focus=(__typeof__(wm->strip_focus)){0};
	if(wm->node_strip_tree)wlr_scene_node_set_enabled(&wm->node_strip_tree->node,false);
}

static void strip_rect(struct wlr_scene_rect *r,const struct wlr_box *lane,int x,int y,int w,int h) {
	int left=x>lane->x?x:lane->x,right=x+w<lane->x+lane->width?x+w:lane->x+lane->width;
	wlr_scene_node_set_enabled(&r->node,right>left);
	if(right<=left)return;
	wlr_scene_node_set_position(&r->node,left,y);
	wlr_scene_rect_set_size(r,right-left,h);
}

static void strip_focus_marks(struct wlr_scene_rect *marks[9],const struct wlr_box *lane,
		int x,int y,int w,int h,double opacity) {
	const int short_edge=w<h?w:h;
	const int leg=clamp_int(short_edge/3,3,9),underline=clamp_int(w-6,4,18);
	float ink[4];
	shell_premultiplied_rgba(ink,shell.focus,opacity);
	const struct wlr_box pieces[]={
		{x-1,y-1,leg,1},{x-1,y,1,leg-1},
		{x+w+1-leg,y-1,leg,1},{x+w,y,1,leg-1},
		{x-1,y+h,leg,1},{x-1,y+h-leg+1,1,leg-1},
		{x+w+1-leg,y+h,leg,1},{x+w,y+h-leg+1,1,leg-1},
		{x+(w-underline)/2,y+h+2,underline,2},
	};
	for(int i=0;i<9;i++) {
		if(opacity<=0) {wlr_scene_node_set_enabled(&marks[i]->node,false);continue;}
		wlr_scene_rect_set_color(marks[i],ink);
		strip_rect(marks[i],lane,pieces[i].x,pieces[i].y,pieces[i].width,pieces[i].height);
	}
}

// Tray focus: four short corners and a lit bar under the card, as wide as
// the card.
static void strip_marker_paint(struct wlr_scene_rect *marks[9],const struct wlr_box *lane,
		int x,int y,int w,int h,int baseline,double opacity) {
	const int short_edge=w<h?w:h;
	const int leg=clamp_int(short_edge/3,2,STRIP_MARKER_LEG);
	float ink[4];
	shell_premultiplied_rgba(ink,shell.focus,opacity);
	const struct wlr_box pieces[]={
		{x-1,y-1,leg,1},{x-1,y,1,leg-1},
		{x+w+1-leg,y-1,leg,1},{x+w,y,1,leg-1},
		{x-1,y+h,leg,1},{x-1,y+h-leg+1,1,leg-1},
		{x+w+1-leg,y+h,leg,1},{x+w,y+h-leg+1,1,leg-1},
		{x,baseline+1,w,2},
	};
	for(int i=0;i<9;i++) {
		if(opacity<=0 || w<=0 || h<=0) {wlr_scene_node_set_enabled(&marks[i]->node,false);continue;}
		wlr_scene_rect_set_color(marks[i],ink);
		strip_rect(marks[i],lane,pieces[i].x,pieces[i].y,pieces[i].width,pieces[i].height);
	}
}

// One-pixel outline from four rects, clipped to the lane.
static void strip_outline(struct wlr_scene_rect *edge[4],const struct wlr_box *lane,
		int x,int y,int w,int h,const float ink[4]) {
	const struct wlr_box pieces[]={{x,y,w,1},{x,y+h-1,w,1},{x,y+1,1,h-2},{x+w-1,y+1,1,h-2}};
	for(int i=0;i<4;i++) {
		wlr_scene_rect_set_color(edge[i],ink);
		strip_rect(edge[i],lane,pieces[i].x,pieces[i].y,pieces[i].width,pieces[i].height);
	}
}
static void strip_outline_hide(struct wlr_scene_rect *edge[4]) {
	for(int i=0;i<4;i++) wlr_scene_node_set_enabled(&edge[i]->node,false);
}

// A card or group taller than the rail stands in a framed plate, so the part
// above the rail reads as one body over any wallpaper.
static bool strip_standing(struct nested *wm) {
	return shell_preview_rise(strip_card_height(wm))>0;
}
static void strip_plate_hide(struct wlr_scene_rect *plate[2]) {
	for(int i=0;i<2;i++) wlr_scene_node_set_enabled(&plate[i]->node,false);
}
static void strip_plate_paint(struct wlr_scene_rect *plate[2],const struct wlr_box *lane,
		int x,int y,int w,int h,bool lit,double alpha) {
	float ink[4];
	shell_premultiplied_rgba(ink,shell_mix(shell.well,shell.edge,lit?1.:.7),alpha);
	wlr_scene_rect_set_color(plate[0],ink);
	strip_rect(plate[0],lane,x-STRIP_PLATE,y-STRIP_PLATE,w+2*STRIP_PLATE,h+2*STRIP_PLATE);
	shell_premultiplied_rgba(ink,shell.well,alpha);
	wlr_scene_rect_set_color(plate[1],ink);
	const struct wlr_box inside={lane->x+1,lane->y,lane->width-2,lane->height};
	strip_rect(plate[1],&inside,x-STRIP_PLATE+1,y-STRIP_PLATE+1,w+2*STRIP_PLATE-2,h+2*STRIP_PLATE-2);
}

// The card's thin edge separates dark windows from the bay. It brightens
// while the card's menu is open.
static void strip_card_edge(float ink[4],bool lit,double alpha) {
	shell_premultiplied_rgba(ink,shell_mix(shell.well,shell.member_edge,lit?1.:.5),alpha);
}

static bool strip_image(struct wlr_scene_buffer *image,struct xdg_view *view,
		const struct wlr_box *lane,int x,int y,int w,int h) {
	struct wlr_surface *surface=view->toplevel->base->surface;
	int left=x>lane->x?x:lane->x,right=x+w<lane->x+lane->width?x+w:lane->x+lane->width;
	struct wlr_buffer *buffer=surface->buffer?&surface->buffer->base:NULL;
	bool explicit=buffer && surface_has_explicit_sync(surface);
	if(explicit && right>left) {
		buffer=owned_preview_update(&view->preview_copy,view->wm->output,surface,view->preview_generation,
			wl_display_get_event_loop(view->wm->server));
	} else if(!explicit && view->preview_copy.timeline) {
		owned_preview_clear(&view->preview_copy);
	}
	if(!buffer || right<=left) {
		wlr_scene_node_set_enabled(&image->node,false);
		if(image->buffer) wlr_scene_buffer_set_buffer(image,NULL);
		return false;
	}
	struct wlr_fbox crop={(double)(left-x)/w,0,(double)(right-left)/w,1},source;
	enum wl_output_transform transform=explicit?WL_OUTPUT_TRANSFORM_NORMAL:surface->current.transform;
	wlr_fbox_transform(&crop,&crop,wlr_output_transform_invert(transform),1,1);
	if(explicit) {
		source=(struct wlr_fbox){0,0,buffer->width,buffer->height};
		owned_preview_bind(&view->preview_copy,image);
	} else {
		wlr_surface_get_buffer_source_box(surface,&source);
		if(image->buffer!=buffer) wlr_scene_buffer_set_buffer(image,buffer);
	}
	source=(struct wlr_fbox){source.x+crop.x*source.width,source.y+crop.y*source.height,
		crop.width*source.width,crop.height*source.height};
	wlr_scene_buffer_set_source_box(image,&source);
	wlr_scene_buffer_set_transform(image,transform);
	wlr_scene_buffer_set_dest_size(image,right-left,h);
	wlr_scene_node_set_position(&image->node,left,y);
	wlr_scene_node_set_enabled(&image->node,true);
	return true;
}

// The Panel owns the icon theme, so the WM asks it once per card, app ID and
// pixel size, and keeps the last icon until the answer arrives.
static bool authenticated_panel(struct nested *wm, struct wl_resource *resource);
static void strip_icon_ask(struct nested *wm,struct xdg_view *v,int pixels) {
	if(v->icon.round==wm->icon_round && v->icon.pixels==pixels) return;
	if(!wm->map_pointer || wl_resource_get_version(wm->map_pointer)<
			MOTHERSHIP_MAP_POINTER_V1_WINDOW_ICON_WANTED_SINCE_VERSION ||
			!authenticated_panel(wm,wm->map_pointer)) return;
	v->icon.round=wm->icon_round;
	v->icon.pixels=pixels;
	const char *app=v->toplevel->app_id;
	if(!app || strnlen(app,257)>256) app="";
	mothership_map_pointer_v1_send_window_icon_wanted(wm->map_pointer,v->id>>32,(uint32_t)v->id,app,(uint32_t)pixels);
}

static int preview_mix(int from,int to,double progress) {
	return from+(int)round((to-from)*progress);
}

static int icon_pixels(struct nested *wm,int size) {
	return clamp_int((int)lround(size*wm->output->scale),1,WINDOW_ICON_MAX);
}

// Paint a window's icon in a scene node, clipped to the lane. held is the
// serial of the icon the node already holds.
static void icon_paint(struct wlr_scene_buffer *icon,uint64_t *held,struct xdg_view *v,
		const struct wlr_box *lane,int left,int top,int size,double alpha) {
	const int from=left>lane->x?left:lane->x;
	const int to=left+size<lane->x+lane->width?left+size:lane->x+lane->width;
	const bool shown=v->icon.buffer && size>=STRIP_ICON_LEAST && to>from;
	wlr_scene_node_set_enabled(&icon->node,shown);
	if(!shown) return;
	// The scene may release an uploaded buffer, so compare serials, not pointers.
	if(*held!=v->icon.serial) {
		wlr_scene_buffer_set_buffer(icon,v->icon.buffer);
		*held=v->icon.serial;
	}
	const double texels=(double)v->icon.buffer->width/size;
	const struct wlr_fbox source={(from-left)*texels,0,(to-from)*texels,v->icon.buffer->height};
	wlr_scene_buffer_set_source_box(icon,&source);
	wlr_scene_buffer_set_dest_size(icon,to-from,size);
	wlr_scene_buffer_set_opacity(icon,(float)alpha);
	wlr_scene_node_set_position(&icon->node,from,top);
}

// The app icon sits in the card's lower-left corner, over the live preview.
// It grows with the card and shrinks to fit a narrow group tile. When the
// window is minimized it moves to the center at the parked size.
static void strip_icon(struct nested *wm,int slot,struct xdg_view *v,
		const struct wlr_box *lane,int x,int y,int w,int h,double alpha) {
	const int rest=clamp_int(strip_card_height(wm)*2/5,STRIP_ICON_MIN,STRIP_ICON_MAX);
	const int parked=clamp_int(strip_card_height(wm)*3/5,STRIP_PARKED_MIN,STRIP_PARKED_MAX);
	strip_icon_ask(wm,v,icon_pixels(wm,v->minimized?parked:rest));
	const double park=wm->preview[slot].park;
	const int room=(w<h?w:h)-2*STRIP_ICON_INSET,large=preview_mix(rest,parked,park);
	const int size=large<room?large:room;
	const int left=x+preview_mix(STRIP_ICON_INSET,(w-size)/2,park);
	const int top=y+preview_mix(h-STRIP_ICON_INSET-size,(h-size)/2,park);
	icon_paint(wm->preview[slot].icon,&wm->preview[slot].icon_serial,v,lane,left,top,size,alpha);
}

// Without an icon to show, a minimized window keeps its preview.
static bool strip_parked(const struct xdg_view *v) {
	return v->minimized && v->icon.buffer;
}

static bool flow_maximized_exclusive(const struct nested *wm) {
	return wm->focused && wm->focused->slot>=0 && wm->focused->maximized;
}

static bool flow_return_available(struct xdg_view *view) {
	struct nested *wm=view->wm;
	return is_flow(wm) && !wm->revealing && !flow_maximized_exclusive(wm) &&
		view->slot>=0 && view->mapped && view->tree && view->maximized &&
		!view->minimized && !view->flowed_out;
}

static bool draw_flow_return_previews(struct nested *wm) {
	enum { MARGIN=12, MIN_WIDTH=152, MAX_WIDTH=320, WIDTH_STEP=8, MIN_HEIGHT=104 };
	const int width=wm->parent_window.width,height=wm->parent_window.height;
	const struct wlr_box workspace={0,0,width,node_dock_top(wm)};
	const bool vertical=flow_vertical(wm->layout,width,height);
	bool shown=false;
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *view=wm->slots[i];
		if(!view) continue;
		const struct rect base=view->flow_base;
		const struct wlr_box slot={base.x+(vertical?0:wm->flow_offset),
			base.y+(vertical?wm->flow_offset:0),base.width,base.height};
		struct wlr_box visible;
		if(!flow_return_available(view) || !wlr_box_intersection(&visible,&slot,&workspace) ||
				visible.width<MIN_WIDTH+2*MARGIN || visible.height<MIN_HEIGHT+2*MARGIN) {
			window_return_preview_hide(view->return_preview);
			continue;
		}
		// Keep the title and action inside the visible part of the slot.
		// Width steps avoid rasterizing new chrome for every pixel of a pan.
		const int available=fmin(MAX_WIDTH,visible.width-2*MARGIN);
		const int card_w=available-available%WIDTH_STEP,pad=WINDOW_RETURN_PAD;
		const int card_h=fmin(visible.height-2*MARGIN,
			(card_w-2*pad)*9/16+pad+WINDOW_RETURN_FOOTER);
		const struct wlr_box box={
			clamp_int(slot.x+(slot.width-card_w)/2,visible.x+MARGIN,visible.x+visible.width-card_w-MARGIN),
			clamp_int(slot.y+(slot.height-card_h)/2,visible.y+MARGIN,visible.y+visible.height-card_h-MARGIN),
			card_w,card_h,
		};
		if(!view->return_preview) view->return_preview=window_return_preview_create(wm->app_tree);
		const char *title=view->toplevel->title;
		if(!title || !*title) title=view->toplevel->app_id;
		if(!title || !*title) title="Window";
		struct wlr_scene_buffer *image=window_return_preview_place(view->return_preview,&box,
			wm->output->scale,title,wm->return_hover==view->id);
		if(!image) {
			window_return_preview_hide(view->return_preview);
			continue;
		}
		const struct wlr_box recess={pad,pad,card_w-2*pad,card_h-pad-WINDOW_RETURN_FOOTER};
		struct wlr_surface *surface=view->toplevel->base->surface;
		const double ratio=surface->current.width>0 && surface->current.height>0?
			(double)surface->current.width/surface->current.height:16./9.;
		const int image_w=fmax(1,fmin(recess.width,recess.height*ratio));
		const int image_h=fmax(1,fmin(recess.height,recess.width/ratio));
		strip_image(image,view,&recess,recess.x+(recess.width-image_w)/2,
			recess.y+(recess.height-image_h)/2,image_w,image_h);
		shown=true;
	}
	return shown;
}

static bool card_menu_ready(const struct nested *wm) {
	return wm->map_pointer && wl_resource_get_version(wm->map_pointer)>=
		MOTHERSHIP_MAP_POINTER_V1_STRIP_CARD_MENU_SINCE_VERSION;
}

// Open the shell's window actions menu for one card, or dismiss it with
// NULL. Only the window ID, a resting box and its labels leave the WM.
static void card_menu_send(struct nested *wm,struct xdg_view *view) {
	if(!card_menu_ready(wm)) {wm->card_menu_id=0;wm->card_menu_lit=false;return;}
	if(!view) {
		if(!wm->card_menu_id) return;
		wm->card_menu_id=0;
		wm->card_menu_lit=false;
		mothership_map_pointer_v1_send_strip_card_menu(wm->map_pointer,0,0,0,0,0,0,0,"","");
		if(wm->output) wlr_output_schedule_frame(wm->output);
		return;
	}
	struct wlr_box box={0};
	for(int i=0;i<wm->picker_count;i++) if(wm->picker_ids[i]==view->id) box=wm->picker_tiles[i];
	wm->card_menu_lit=box.width<=0 && preview_on_panel(wm,view);
	if(box.width<=0) box=strip_rest_tile(wm,view,fmin(wm->strip_offset,strip_limit(wm)));
	wm->card_menu_id=view->id;
	mothership_map_pointer_v1_send_strip_card_menu(wm->map_pointer,view->id>>32,(uint32_t)view->id,
		box.x,box.y,box.width,box.height,!wl_list_empty(&view->pin_link),
		view->toplevel->title?view->toplevel->title:"",
		view->toplevel->app_id?view->toplevel->app_id:"");
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

// The menu's window unmapped or left the active Node.
static void card_menu_check(struct nested *wm) {
	if(!wm->card_menu_id) return;
	struct xdg_view *v=find_view(wm,wm->card_menu_id);
	if(!v || !v->mapped || v->slot<0 || !picker_scope(wm)) card_menu_send(wm,NULL);
}

// A pinned card carries a small cyan 45° diamond in its lower-right corner:
// rows of 7, 5, 3 and 1 px stacked about one center.
static void strip_pin_mark(struct wlr_scene_rect *mark[4],const struct wlr_box *lane,
		int x,int y,int w,int h,bool pinned) {
	bool fits=pinned && w>=16 && h>=14;
	for(int i=0;i<4;i++) {
		if(!fits) {wlr_scene_node_set_enabled(&mark[i]->node,false);continue;}
		strip_rect(mark[i],lane,x+w-7-(3-i),y+h-6-i,2*(3-i)+1,2*i+1);
	}
}

// A frame with tabs shows how many windows it holds in the card's top-left.
static void strip_tabs(struct nested *wm,int slot,struct xdg_view *v,const struct wlr_box *lane,
		int x,int y,int w,int h,double alpha) {
	__typeof__(wm->preview[0]) *p=&wm->preview[slot];
	struct xdg_view *tabs[NODE_WINDOWS];
	const int n=tab_members(v,tabs),left=x+3;
	const bool shown=n && w>=34 && h>=24 && left>=lane->x && left+WINDOW_TAB_COUNT_W<=lane->x+lane->width;
	if(shown && (p->tabs_drawn.count!=n || p->tabs_drawn.scale!=wm->output->scale ||
			p->tabs_drawn.theme!=shell_generation) &&
			window_chrome_count_tile(p->tabs,wm->output->scale,n)) {
		p->tabs_drawn.count=n;
		p->tabs_drawn.scale=wm->output->scale;
		p->tabs_drawn.theme=shell_generation;
	}
	wlr_scene_node_set_enabled(&p->tabs->node,shown);
	if(!shown) return;
	wlr_scene_buffer_set_opacity(p->tabs,(float)alpha);
	wlr_scene_node_set_position(&p->tabs->node,left,y+3);
}

// A marked card holds a solid amber 45° corner in its top-right; a new mark
// first sends one amber band across the card. Both clip with the card at
// the lane edges. Returns whether the sweep still needs frames.
static void attention_ink(struct wlr_scene_rect *r,double alpha) {
	float ink[4];
	shell_premultiplied_rgba(ink,shell.warn,alpha);
	wlr_scene_rect_set_color(r,ink);
}
static void attention_corner_paint(struct wlr_scene_rect *mark[ATTENTION_ROWS],const struct wlr_box *lane,
		int x,int y,int w,int h,double alpha) {
	struct attention_row rows[ATTENTION_ROWS];
	int count=alpha>0?attention_corner(x,y,w,h,rows):0;
	for(int i=0;i<ATTENTION_ROWS;i++) {
		if(i>=count) {wlr_scene_node_set_enabled(&mark[i]->node,false);continue;}
		attention_ink(mark[i],alpha);
		strip_rect(mark[i],lane,rows[i].x,rows[i].y,rows[i].width,rows[i].height);
	}
}
static bool strip_attention(struct nested *wm,int slot,struct xdg_view *v,int64_t ms,
		int x,int y,int w,int h) {
	__typeof__(wm->preview[0]) *p=&wm->preview[slot];
	const struct wlr_box *lane=&wm->node_strip;
	attention_corner_paint(p->attention,lane,x,y,w,h,p->attention_ink);
	int left=0,right=0;
	double ink=0;
	struct xdg_view *marked=tab_marked(v);
	if(marked) v=marked;
	bool sweeping=v->attention && v->attention_pulse && wm->strip_motion &&
		attention_sweep(x,w,ms-v->attention_pulse,&left,&right,&ink);
	if(!sweeping) v->attention_pulse=0;
	if(!sweeping || right<=left) {
		wlr_scene_node_set_enabled(&p->attention_sweep->node,false);
		return sweeping;
	}
	attention_ink(p->attention_sweep,.42*ink);
	strip_rect(p->attention_sweep,lane,left,y,right-left,h);
	return true;
}

static void strip_draw(struct nested *wm,struct timespec now) {
	notify_window_count(wm);
	card_menu_check(wm);
	if(!node_strip_active(wm)) {strip_clear(wm);notify_window_overflow(wm);return;}
	int64_t ms=now.tv_sec*1000LL+now.tv_nsec/1000000;
	picker_rail_frame(wm,ms);
	wm->strip_offset=fmin(wm->strip_offset,strip_limit(wm));
	int count=wm->visible_count,pitch=strip_pitch(wm),start=strip_origin(wm);
	bool compact=strip_has_group(wm);
	bool moving=false;
	// The focus marker travels from where it is drawn to the new card; a far
	// or clipped source crossfades on the cards instead.
	uint64_t mark=wm->picker_keyboard?wm->picker_mark_id:(wm->focused?wm->focused->id:0);
	int mark_slot=-1,from_slot=-1;
	for(int i=0;i<count;i++) if(wm->slots[i]->id==mark) {mark_slot=i;break;}
	if(mark_slot<0) mark=0;
	__typeof__(wm->strip_focus) *marker=&wm->strip_focus;
	if(marker->to!=mark) {
		for(int i=0;i<count;i++) if(wm->slots[i]->id==marker->to) {from_slot=i;break;}
		const struct wlr_box *strip_lane=&wm->node_strip;
		bool seen=marker->drawn_valid && marker->drawn.x+marker->drawn.width>strip_lane->x &&
			marker->drawn.x<strip_lane->x+strip_lane->width;
		marker->mode=strip_marker_mode(wm->strip_motion && !wm->stage_flight_count,
			marker->drawn_valid,from_slot,mark_slot,seen);
		marker->from=marker->drawn;
		marker->start=ms;
		marker->to=mark;
	}
	const bool travel=marker->mode==STRIP_MARKER_TRAVEL && ms<marker->start+STRIP_FOCUS_TRAVEL_MS;
	if(marker->mode==STRIP_MARKER_TRAVEL && !travel) marker->mode=STRIP_MARKER_STEADY;
	for(int i=0;i<count;i++){
		__typeof__(wm->preview[0]) *p=&wm->preview[i];
		uint64_t id=wm->slots[i]->id;
		double focus=wm->picker_keyboard?
			(wm->slots[i]->id==wm->picker_mark_id):(wm->slots[i]==wm->focused);
		if(p->id!=id) {
			p->id=id;
			p->reorder_from=(struct wlr_box){0};
			p->focus_ink=p->focus_from=p->focus_to=focus;
			p->focus_start_ms=ms;
			// Entering a Node shows existing marks steady, without fading in.
			p->attention_ink=p->attention_from=p->attention_to=tab_marked(wm->slots[i])!=NULL;
			p->attention_start_ms=ms;
			p->enter_start_ms=p->leave_start_ms=0;
			p->park=p->park_from=p->park_to=strip_parked(wm->slots[i]);
		}
		const double parked=strip_parked(wm->slots[i]);
		if(!wm->strip_motion) p->park=p->park_from=p->park_to=parked;
		else {
			if(p->park_to!=parked) {
				p->park_from=p->park;
				p->park_to=parked;
				p->park_start_ms=ms+(parked?STRIP_PARK_DELAY_MS:0);
			}
			const double t=strip_progress(ms,p->park_start_ms,STRIP_PARK_MS);
			p->park=p->park_from+(p->park_to-p->park_from)*strip_ease_in_out(t);
			moving|=t<1 && p->park_from!=p->park_to;
		}
		if(!wm->strip_motion || marker->mode!=STRIP_MARKER_FADE)
			p->focus_ink=p->focus_from=p->focus_to=travel?0:focus;
		else {
			if(p->focus_to!=focus) {
				p->focus_from=p->focus_ink;
				p->focus_to=focus;
				p->focus_start_ms=ms;
			}
			double t=strip_progress(ms,p->focus_start_ms,STRIP_FOCUS_FADE_MS);
			double eased=strip_ease_in_out(t);
			p->focus_ink=p->focus_from+(p->focus_to-p->focus_from)*eased;
			moving|=t<1 && p->focus_from!=p->focus_to;
		}
		// A cleared mark fades with the focus-marker crossfade.
		double marked=tab_marked(wm->slots[i])!=NULL;
		if(!wm->strip_motion) p->attention_ink=p->attention_from=p->attention_to=marked;
		else {
			if(p->attention_to!=marked) {
				p->attention_from=p->attention_ink;
				p->attention_to=marked;
				p->attention_start_ms=ms;
			}
			double t=fmin(1,(ms-p->attention_start_ms)/(double)ATTENTION_FADE_MS);
			p->attention_ink=p->attention_from+(p->attention_to-p->attention_from)*t*t*(3-2*t);
			moving|=t<1 && p->attention_from!=p->attention_to;
		}
	}
	wlr_scene_node_set_enabled(&wm->node_strip_tree->node,true);
	// A plate cut by the lane's end keeps a closing edge there: above the rail
	// there is no bay to hide the cut.
	const bool standing=strip_standing(wm);
	struct wlr_box card_lane=wm->node_strip;
	if(standing) {card_lane.x+=1;card_lane.width-=2;}
	const struct wlr_box *lane=&card_lane;
	// Card feet share this line. Only the focused card's lit bar is drawn on it.
	const int baseline=lane->y+lane->height-SHELL_PREVIEW_BOTTOM;
	struct strip_box target={0};
	bool target_found=false;
	for(int i=0;i<NODE_WINDOWS;i++) {
		__typeof__(wm->preview[0]) *p=&wm->preview[i];
		if(!p->image) continue;
		strip_outline_hide(wm->group_tray_ring[i]);
		strip_plate_hide(wm->strip_plate[i]);
		struct xdg_view *v=i<count?wm->slots[i]:NULL;
		if(!v) {
			// A closed window's card sinks and fades from its last drawn box.
			double e=p->leave_start_ms && wm->strip_motion && p->painted.width>0?
				strip_leave_progress(ms,p->leave_start_ms):1;
			if(e<1) {
				const struct wlr_box b=p->painted;
				const int sink=(int)round(STRIP_LEAVE_SINK*e);
				const double alpha=1-e;
				if(standing) strip_plate_paint(wm->strip_plate[i],&wm->node_strip,b.x,b.y+sink,b.width,b.height,false,alpha);
				float ink[4];
				strip_card_edge(ink,false,alpha);
				wlr_scene_rect_set_color(p->ring,ink);
				if(standing) wlr_scene_node_set_enabled(&p->ring->node,false);
				else strip_rect(p->ring,lane,b.x-1,b.y-1+sink,b.width+2,b.height+2);
				shell_premultiplied_rgba(ink,shell.well,alpha);
				wlr_scene_rect_set_color(p->background,ink);
				strip_rect(p->background,lane,b.x,b.y+sink,b.width,b.height);
				if(p->image->buffer) {
					wlr_scene_node_set_position(&p->image->node,p->image->node.x,p->leave_image_y+sink);
					wlr_scene_buffer_set_opacity(p->image,(float)(alpha*(1-p->park)));
				}
				// Its closed window's buffer may be gone; the scene keeps the texture.
				wlr_scene_node_set_position(&p->icon->node,p->icon->node.x,p->leave_icon_y+sink);
				wlr_scene_buffer_set_opacity(p->icon,(float)alpha);
				wlr_scene_node_set_enabled(&p->placeholder->node,false);
				strip_marker_paint(p->focus_marks,lane,0,0,0,0,baseline,0);
				strip_pin_mark(p->pin_mark,lane,0,0,0,0,false);
				wlr_scene_node_set_enabled(&p->tabs->node,false);
				attention_corner_paint(p->attention,lane,0,0,0,0,0);
				wlr_scene_node_set_enabled(&p->attention_sweep->node,false);
				wlr_scene_node_set_enabled(&p->ring->node.parent->node,true);
				p->painted_left=p->painted_right=0;
				moving=true;
				continue;
			}
			p->id=0;p->painted_left=p->painted_right=0;
			p->painted=(struct wlr_box){0};
			p->enter_start_ms=p->leave_start_ms=0;
			wlr_scene_node_set_enabled(&p->ring->node.parent->node,false);
			if(p->image->buffer) wlr_scene_buffer_set_buffer(p->image,NULL);
			wlr_scene_node_set_enabled(&p->icon->node,false);
			continue;
		}
		struct wlr_surface *s=v->toplevel->base->surface;
		struct wlr_buffer *buffer=s->buffer?&s->buffer->base:NULL;
		// The outside card is stable regardless of app aspect ratio.
		// Fit the live contents inside it; a maximized app must not
		// shorten or lower the rim of its preview.
		const int rest_w=pitch-SHELL_PREVIEW_CELL_GAP,rest_h=strip_card_height(wm);
		int w=rest_w,h=rest_h;
		double ratio=buffer && s->current.width>0 && s->current.height>0?
			(double)s->current.width/s->current.height:1.60;
		int part=0,members=1;
		double position=compact?strip_group_slot(wm,i,&part,&members):strip_slot(wm,i);
		int x=start+(int)round(position*pitch)+(pitch-w)/2;
		int y=wm->node_strip.y+wm->node_strip.height-SHELL_PREVIEW_BOTTOM-h;
		if(members>=2) {
			// The group is one tile split between its members.
			struct rect box={start+(int)round(position*pitch)+5,y,
				(int)round(GROUP_PITCH*pitch)-10,h};
			if(part==0) {
				int shift=wm->reorder.active?(int)round((wm->strip_offset-wm->reorder.strip_from)*wm->reorder.remaining):0;
				if(standing) strip_plate_paint(wm->strip_plate[i],&wm->node_strip,box.x+shift,box.y,box.width,box.height,false,1);
				else {
					float ink[4];
					shell_premultiplied_rgba(ink,shell.member_edge,.35);
					strip_outline(wm->group_tray_ring[i],lane,box.x-2+shift,box.y-2,box.width+4,box.height+4,ink);
				}
			}
			struct rect slots[FLOW_GROUP_MAX];
			flow_group_tiles(box,members,v->group_sx,v->group_sy,3,16,11,slots);
			struct rect tile=slots[part];x=tile.x;y=tile.y;w=tile.width;h=tile.height;
		}
		if(wm->reorder.active && p->reorder_from.width>0) {
			const struct wlr_box from=p->reorder_from;
			double t=1-wm->reorder.remaining;
			x=preview_mix(from.x,x,t);y=preview_mix(from.y,y,t);
			w=preview_mix(from.width,w,t);h=preview_mix(from.height,h,t);
		}
		// A new window's card waits for its gap, then fades in and rises
		// to the baseline.
		double alpha=1;
		if(p->enter_start_ms) {
			if(!wm->strip_motion || !strip_entering(ms,p->enter_start_ms)) p->enter_start_ms=0;
			else {
				alpha=strip_enter_progress(ms,p->enter_start_ms);
				y+=(int)round(STRIP_ENTER_RISE*(1-alpha));
				moving=true;
			}
		}
		p->painted=(struct wlr_box){x,y,w,h};
		p->painted_top=y;p->painted_height=h;
		p->painted_left=x>lane->x?x:lane->x;
		p->painted_right=x+w<lane->x+lane->width?x+w:lane->x+lane->width;
		if(v->id==mark) {target=(struct strip_box){x,y,w,h};target_found=true;}
		bool visible=x-1<lane->x+lane->width && x+w+1>lane->x && alpha>0;
		wlr_scene_node_set_enabled(&p->ring->node.parent->node,visible);
		if(!visible)continue;
		const bool lit=wm->card_menu_lit && v->id==wm->card_menu_id;
		if(standing && members<2) strip_plate_paint(wm->strip_plate[i],&wm->node_strip,x,y,w,h,lit,alpha);
		float ink[4];
		strip_card_edge(ink,lit,alpha);
		// A single card's plate is its frame; group members keep their edges.
		if(standing && members<2) wlr_scene_node_set_enabled(&p->ring->node,false);
		else strip_rect(p->ring,lane,x-1,y-1,w+2,h+2);
		wlr_scene_rect_set_color(p->ring,ink);
		strip_marker_paint(p->focus_marks,lane,x,y,w,h,baseline,p->focus_ink);
		shell_premultiplied_rgba(ink,shell.well,alpha);
		wlr_scene_rect_set_color(p->background,ink);
		strip_rect(p->background,lane,x,y,w,h);
		shell_premultiplied_rgba(ink,shell.member_edge,alpha);
		wlr_scene_rect_set_color(p->placeholder,ink);
		wlr_scene_buffer_set_opacity(p->image,(float)(alpha*(1-p->park)));
		if(p->park>=1) {
			// Release the app's buffer; hovering borrows a fresh one.
			wlr_scene_node_set_enabled(&p->placeholder->node,false);
			wlr_scene_node_set_enabled(&p->image->node,false);
			if(p->image->buffer) wlr_scene_buffer_set_buffer(p->image,NULL);
		} else if(buffer) {
			wlr_scene_node_set_enabled(&p->placeholder->node,false);
			int image_w=(int)fmax(1,fmin(w,h*ratio));
			int image_h=(int)fmax(1,fmin(h,w/ratio));
			if(!strip_image(p->image,v,lane,x+(w-image_w)/2,y+(h-image_h)/2,image_w,image_h))
				strip_rect(p->placeholder,lane,x+w/2-3,y+h/2-2,6,4);
		} else {
			wlr_scene_node_set_enabled(&p->image->node,false);
			if(p->image->buffer)wlr_scene_buffer_set_buffer(p->image,NULL);
			strip_rect(p->placeholder,lane,x+w/2-3,y+h/2-2,6,4);
		}
		strip_icon(wm,i,v,lane,x,y,w,h,alpha);
		strip_pin_mark(p->pin_mark,lane,x,y,w,h,alpha>=1 && !wl_list_empty(&v->pin_link));
		strip_tabs(wm,i,v,lane,x,y,w,h,alpha);
		moving|=strip_attention(wm,i,v,ms,x,y,w,h);
	}
	if(travel && target_found) {
		double t=strip_ease_out(strip_progress(ms,marker->start,STRIP_FOCUS_TRAVEL_MS));
		struct strip_box b=strip_box_mix(marker->from,target,t);
		wlr_scene_node_raise_to_top(&wm->strip_marker_tree->node);
		strip_marker_paint(wm->strip_marker,lane,(int)round(b.x),(int)round(b.y),
			(int)round(b.width),(int)round(b.height),baseline,1);
		marker->drawn=b;
		marker->drawn_valid=true;
		moving=true;
	} else {
		strip_marker_paint(wm->strip_marker,lane,0,0,0,0,baseline,0);
		marker->drawn=target;
		marker->drawn_valid=target_found;
	}
	notify_window_overflow(wm);
	if(moving) wlr_output_schedule_frame(wm->output);
}

static struct xdg_view *picker_view(struct nested *wm,uint64_t id);
static void picker_draw(struct nested *wm) {
	if(!wm->picker_tree) return;
	bool active=wm->picker_count>0 && picker_scope(wm) && node_strip_active(wm);
	if(!active && !wm->picker_tree->node.enabled) return;
	wlr_scene_node_set_enabled(&wm->picker_tree->node,active);
	for(int i=0;i<NODE_WINDOWS;i++) {
		struct wlr_scene_buffer *image=wm->picker_preview[i];
		if(!image) continue;
		struct xdg_view *v=active && i<wm->picker_count?picker_view(wm,wm->picker_ids[i]):NULL;
		const struct wlr_box *box=&wm->picker_tiles[i];
		struct wlr_surface *surface=v?v->toplevel->base->surface:NULL;
		if(v && v->minimized && box->width>0 && box->height>0 && !preview_on_panel(wm,v)) {
			strip_icon_ask(wm,v,icon_pixels(wm,STRIP_PARKED_MAX));
			if(strip_parked(v)) {
				const int fit=(box->width<box->height?box->width:box->height)*3/5;
				const int size=clamp_int(fit,1,STRIP_PARKED_MAX);
				wlr_scene_node_set_enabled(&image->node,false);
				if(image->buffer) wlr_scene_buffer_set_buffer(image,NULL);
				icon_paint(wm->picker_icon[i],&wm->picker_icon_serial[i],v,box,
					box->x+(box->width-size)/2,box->y+(box->height-size)/2,size,1);
				attention_corner_paint(wm->picker_attention[i],box,
					box->x,box->y,box->width,box->height,tab_marked(v)?1:0);
				continue;
			}
		}
		wlr_scene_node_set_enabled(&wm->picker_icon[i]->node,false);
		if(!surface || !surface->buffer ||
			box->width<=0 || box->height<=0 ||
			surface->current.width<=0 || surface->current.height<=0 || preview_on_panel(wm,v)) {
			wlr_scene_node_set_enabled(&image->node,false);
			if(image->buffer) wlr_scene_buffer_set_buffer(image,NULL);
			attention_corner_paint(wm->picker_attention[i],box,0,0,0,0,0);
			continue;
		}
		double ratio=(double)surface->current.width/surface->current.height;
		int w=(int)fmax(1,fmin(box->width,box->height*ratio));
		int h=(int)fmax(1,fmin(box->height,box->width/ratio));
		strip_image(image,v,box,
			box->x+(box->width-w)/2,box->y+(box->height-h)/2,w,h);
		// The grid shows a hidden window's mark steady on its tile.
		attention_corner_paint(wm->picker_attention[i],box,
			box->x+(box->width-w)/2,box->y+(box->height-h)/2,w,h,tab_marked(v)?1:0);
	}
}

static void picker_focus_clear(struct nested *wm) {
	wm->picker_focus_id=0;
	wm->picker_lit=false;
	wm->picker_light=wm->picker_light_from=0;
	if(wm->picker_focus_tree) wlr_scene_node_set_enabled(&wm->picker_focus_tree->node,false);
	preview_projection_clear(&wm->picker_beam);
	for(int i=0;i<FLOW_GROUP_MAX;i++) if(wm->picker_focus_image[i] && wm->picker_focus_image[i]->buffer)
		wlr_scene_buffer_set_buffer(wm->picker_focus_image[i],NULL);
}
// The window whose card projects a preview: the Alt+Tab selection, otherwise
// the hovered card while nothing else is using the tray.
static uint64_t picker_focus_target(struct nested *wm) {
	if(wm->picker_keyboard) return wm->picker_mark_id;
	if(wm->picker_count || wm->card_menu_id || wm->stage_flight_count || wm->reorder.active ||
			wm->group_grab.source || wm->strip_hover==wm->strip_hover_done) return 0;
	return wm->strip_hover;
}
static void picker_focus_draw(struct nested *wm,struct timespec now) {
	enum { LIGHT_IN_MS=150, LIGHT_OUT_MS=120, HOVER_REST_MS=100 };
	if(!wm->picker_focus_tree || wm->picker_scale<=100 || !node_strip_active(wm)) {
		if(wm->picker_focus_id) picker_focus_clear(wm);
		return;
	}
	const uint64_t target=picker_focus_target(wm);
	if(!target && !wm->picker_focus_id) return;
	const int64_t ms=now.tv_sec*1000LL+now.tv_nsec/1000000;
	if(wm->picker_lit!=(target!=0)) {
		wm->picker_lit=target!=0;
		wm->picker_light_from=wm->picker_light;
		wm->picker_light_start=ms;
		// A pointer crossing the tray does not flash a preview.
		if(target && !wm->picker_keyboard && wm->picker_light<=0) wm->picker_light_start+=HOVER_REST_MS;
	}
	const double run=fmax(0,ms-wm->picker_light_start);
	wm->picker_light=!wm->strip_motion?wm->picker_lit:
		wm->picker_lit?fmin(1,wm->picker_light_from+run/LIGHT_IN_MS):
		fmax(0,wm->picker_light_from-run/LIGHT_OUT_MS);
	if(!wm->picker_lit && wm->picker_light<=0) {picker_focus_clear(wm);return;}
	if(wm->picker_light<1) wlr_output_schedule_frame(wm->output);
	// A leaving preview fades from the window it last showed.
	struct xdg_view *v=picker_view(wm,target?target:wm->picker_focus_id);
	struct wlr_surface *surface=v?v->toplevel->base->surface:NULL;
	if(!surface || !surface->buffer ||
			surface->current.width<=0 || surface->current.height<=0) {
		picker_focus_clear(wm);return;
	}
	if(!preview_on_panel(wm,v)) {
		// The selected item is moving in from offscreen. Never cast light
		// from an unpainted thumbnail or show the previously selected app.
		wlr_scene_node_set_enabled(&wm->picker_focus_tree->node,false);
		preview_projection_clear(&wm->picker_beam);
		return;
	}
	int i=v->slot;
	struct wlr_box source={wm->preview[i].painted_left,wm->preview[i].painted_top,
		wm->preview[i].painted_right-wm->preview[i].painted_left,wm->preview[i].painted_height};
	const int margin=8,gap=44;
	int low=wm->node_strip.y-gap;
	int max_w=wm->parent_window.width-2*margin,max_h=low-margin;
	if(max_w<36 || max_h<36) {picker_focus_clear(wm);return;}
	const double scale=wm->picker_scale*.01;
	struct xdg_view *members[FLOW_GROUP_MAX]={0};
	int count=group_members(wm,v,members,false);
	if(count<2) {count=1;members[0]=v;}
	for(int j=0;j<count;j++) {
		int k=members[j]->slot;
		if(!preview_on_panel(wm,members[j]))continue;
		int right=source.x+source.width,bottom=source.y+source.height;
		source.x=(int)fmin(source.x,wm->preview[k].painted_left);
		source.y=(int)fmin(source.y,wm->preview[k].painted_top);
		source.width=(int)fmax(right,wm->preview[k].painted_right)-source.x;
		source.height=(int)fmax(bottom,wm->preview[k].painted_top+wm->preview[k].painted_height)-source.y;
	}
	int w=(int)fmin(max_w,scale*(count>1?336:164)),h=(int)fmin(max_h,scale*(count>1?180:100));
	int x=source.x+(source.width-w)/2;
	struct wlr_box goal={(int)fmax(margin,fmin(x,wm->parent_window.width-margin-w)),low-h,w,h};
	if(wm->picker_focus_id!=v->id) {
		wm->picker_focus_from=wm->picker_focus_id && wm->picker_light>0?wm->picker_focus_now:goal;
		wm->picker_focus_id=v->id;
		wm->picker_focus_started=ms;
	}
	double pan=wm->strip_motion?fmin(1,(ms-wm->picker_focus_started)/120.):1.;
	double ease=pan*(2.-pan);
	if(pan<1) wlr_output_schedule_frame(wm->output);
	const double opened=wm->picker_light;
	double opacity=opened*(2.-opened);
	struct wlr_box from=wm->picker_focus_from;
	struct wlr_box box={preview_mix(from.x,goal.x,ease),goal.y,goal.width,goal.height};
	wm->picker_focus_now=box;
	wlr_scene_node_set_enabled(&wm->picker_focus_tree->node,true);
	struct wlr_box lane={0,0,wm->parent_window.width,wm->parent_window.height};
	preview_projection_update(&wm->picker_beam,source,box,opened);
	float glass[4];
	shell_premultiplied_rgba(glass,shell.glass,.92*opacity);
	wlr_scene_rect_set_color(wm->picker_focus_face,glass);
	strip_rect(wm->picker_focus_face,&lane,box.x,box.y,box.width,box.height);

	struct rect boxes[FLOW_GROUP_MAX];
	flow_group_tiles((struct rect){box.x+4,box.y+4,box.width-8,box.height-8},count,v->group_sx,v->group_sy,
		clamp_int(FLOW_GROUP_GAP*box.width/wm->parent_window.width,0,24),12,12,boxes);
	for(int j=0;j<FLOW_GROUP_MAX;j++) {
		struct wlr_scene_buffer *image=wm->picker_focus_image[j];
		if(j>=count) {
			wlr_scene_node_set_enabled(&image->node,false);
			if(image->buffer)wlr_scene_buffer_set_buffer(image,NULL);
			continue;
		}
		// Alt+Tab on a hidden tab shows that tab in its frame's place.
		struct xdg_view *shown=members[j];
		if(shown==v && wm->picker_keyboard) {
			struct xdg_view *tab=find_view(wm,wm->picker_tab_id);
			if(tab && tab_front(tab)==v) shown=tab;
		}
		struct wlr_surface *s=shown->toplevel->base->surface;
		struct rect part=boxes[j];
		double ratio=s->current.height>0 && s->current.width>0?(double)s->current.width/s->current.height:1.;
		int bw=(int)fmax(1,fmin(part.width,part.height*ratio));
		int bh=(int)fmax(1,fmin(part.height,part.width/ratio));
		strip_image(image,shown,&lane,part.x+(part.width-bw)/2,part.y+(part.height-bh)/2,bw,bh);
		wlr_scene_buffer_set_opacity(image,.965*opacity);
		if(members[j]==v)
			strip_focus_marks(wm->picker_focus_marks,&lane,part.x,part.y,part.width,part.height,.82*opacity);
	}
	wlr_scene_node_set_enabled(&wm->picker_focus_marks[8]->node,false);
}

static void flow_slide_frame(struct nested *,struct timespec);
static void flow_reorder_frame(struct nested *,struct timespec);
static void mode_slide_frame(struct nested *,struct timespec);
static void mode_slide_finish(struct nested *);
static void mode_slide_begin(struct nested *,struct xdg_view *,struct rect);
static void maximize_finish(struct nested *);
static void maximize_frame(struct nested *,struct timespec);
static void stage_scale_frame(struct nested *,struct timespec);
static void tray_flights_frame(struct nested *,struct timespec);
static bool window_motion_frame(struct nested *,struct timespec);
static void window_motion_cancel(struct nested *);
static void display_commit(struct nested *,struct wl_resource *,int,int,int,int);
static bool screenshot_frame(struct nested *, const struct wlr_scene_output_state_options *);
static void screenshot_window_frame(struct nested *);
static bool place_dialogs(struct nested *);
static void rule_pick_frame(struct nested *);

static void pip_home_event(struct nested *wm) {
	if(!wm->map_pointer || wl_resource_get_version(wm->map_pointer)<
			MOTHERSHIP_MAP_POINTER_V1_PIP_HOME_AREA_SINCE_VERSION) return;
	struct wlr_box b=wm->pip_home_area;
	mothership_map_pointer_v1_send_pip_home_area(wm->map_pointer,b.x,b.y,b.width,b.height);
}

static void draw_pip(struct nested *wm,struct timespec now) {
	bool covered=(home_fleet(wm) && wm->pip_home_covered) || wm->map_aim_enabled || wm->picker_count || wm->picker_keyboard ||
		wm->screenshot.active || wm->screenshot.opening || wm->screenshot.pending ||
		(wm->panel && wm->panel->wants_keyboard);
	struct wlr_box home=pip_shell_render(wm->pip,wm->parent_window.width,
		wm->parent_window.height,wm->fleet_margin,effective_dock_gap(wm)+node_dock_rise(wm),home_fleet(wm),covered,
		wm->strip_motion,wm->output->scale,(int64_t)now.tv_sec*1000+now.tv_nsec/1000000);
	if(!wlr_box_equal(&home,&wm->pip_home_area)) {
		wm->pip_home_area=home;
		pip_home_event(wm);
	}
}

static void send_dock_gap(struct nested *wm) {
	int gap=effective_dock_gap(wm);
	if(!wm->dock_gap_control || !wm->map_pointer || wm->sent_dock_gap==gap ||
			wl_resource_get_version(wm->map_pointer)<MOTHERSHIP_MAP_POINTER_V1_DOCK_GAP_SINCE_VERSION) return;
	wm->sent_dock_gap=gap;
	mothership_map_pointer_v1_send_dock_gap(wm->map_pointer,wm->dock_gap,gap);
}

static bool authenticated_panel(struct nested *wm, struct wl_resource *resource);

static bool transmit_events(struct nested *wm) {
	return wm->map_pointer && wl_resource_get_version(wm->map_pointer)>=MOTHERSHIP_MAP_POINTER_V1_TRANSMIT_WINDOW_SINCE_VERSION;
}
static void transmit_window_named(void *data,uint64_t id,const char *identifier) {
	struct nested *wm=data;
	if(transmit_events(wm)) mothership_map_pointer_v1_send_transmit_window(wm->map_pointer,identifier,id>>32,(uint32_t)id);
}
static void transmit_window_gone(void *data,uint64_t id) {
	struct nested *wm=data;
	if(transmit_events(wm)) mothership_map_pointer_v1_send_transmit_window_gone(wm->map_pointer,id>>32,(uint32_t)id);
}
static void place_view(struct xdg_view *view);
static void transmit_mark(struct nested *wm,uint64_t window) {
	struct xdg_view *view=window?find_view(wm,window):NULL;
	if(!view || !view->chrome) return;
	window_chrome_transmit(view->chrome,screencast_window_live(wm->screencast,window));
	if(view->slot>=0) place_view(view);
}
static void transmit_session_begin(void *data,uint32_t session,uint64_t window,const char *connector) {
	struct nested *wm=data;
	transmit_mark(wm,window);
	if(transmit_events(wm))
		mothership_map_pointer_v1_send_transmit_session(wm->map_pointer,session,window>>32,(uint32_t)window,connector?connector:"");
	if(wm->output) wlr_output_schedule_frame(wm->output);
}
static void transmit_session_end(void *data,uint32_t session,uint64_t window) {
	struct nested *wm=data;
	transmit_mark(wm,window);
	if(transmit_events(wm)) mothership_map_pointer_v1_send_transmit_end(wm->map_pointer,session);
	if(wm->output) wlr_output_schedule_frame(wm->output);
}
static const struct screencast_hooks transmit_hooks={
	.window_named=transmit_window_named,.window_gone=transmit_window_gone,
	.session_begin=transmit_session_begin,.session_end=transmit_session_end,
};
// One display filter: capture globals only for the ScreenCast backend,
// input-method globals only for Fcitx.
static bool wm_global_filter(const struct wl_client *client,const struct wl_global *global,void *data) {
	struct nested *wm=data;
	return screencast_global_allowed(wm->screencast,client,global) &&
		input_method_relay_global_allowed(client,global,wm->input_method);
}
static void map_pointer_stop_transmit(struct wl_client *client,struct wl_resource *resource,uint32_t session) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(authenticated_panel(wm,resource)) screencast_stop(wm->screencast,session);
}

static bool night_watch_available(struct nested *wm) {
	return wm->native_output && wm->output && !wm->headless_test && wlr_output_get_gamma_size(wm->output)>0;
}

static void night_watch_send_available(struct nested *wm) {
	if(wm->map_pointer && wl_resource_get_version(wm->map_pointer)>=MOTHERSHIP_MAP_POINTER_V1_NIGHT_WATCH_AVAILABLE_SINCE_VERSION)
		mothership_map_pointer_v1_send_night_watch_available(wm->map_pointer,night_watch_available(wm));
}

// Commit the current Night watch gamma table for this frame. Returns true
// when it committed (alone or with a rendered frame): any enabled-output
// commit waits for a page flip, so the caller must not commit again until
// the next frame. Returns false when nothing changed, and the caller commits
// the scene as usual. Commits are paced to visible steps of the ramp.
static bool night_watch_commit(struct nested *wm,struct timespec now,const struct wlr_scene_output_state_options *options) {
	if(!wm->night.dirty) return false;
	if(!night_watch_available(wm)) {wm->night.dirty=false;return false;}
	double elapsed=(monotonic_us(now)-wm->night.start_us)/1000.;
	double k=night_watch_ramp(wm->night.from,wm->night.to,elapsed,wm->night.ramp_ms);
	bool done=k==wm->night.to;
	if(!done) wlr_output_schedule_frame(wm->output);
	if(!done && fabs(k-wm->night.shown)<30) return false;
	struct wlr_color_transform *tr=NULL;
	if(k<NIGHT_WATCH_MAX_K-.5) {
		size_t n=wlr_output_get_gamma_size(wm->output);
		if(n<2 || n>4096) n=256;
		uint16_t *ramp=calloc(3*n,sizeof *ramp);
		if(ramp) {
			night_watch_fill(k,n,ramp,ramp+n,ramp+2*n);
			tr=wlr_color_transform_init_lut_3x1d(n,ramp,ramp+n,ramp+2*n);
			free(ramp);
		}
		if(!tr) {wm->night.dirty=false;return false;}
	}
	// First a gamma-only commit: no buffer, so neither direct scanout nor
	// explicit-sync timelines take part. It still waits for a page flip, so
	// this frame commits nothing else.
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_color_transform(&state,tr);
	bool ok=wlr_output_test_state(wm->output,&state) && wlr_output_commit_state(wm->output,&state);
	wlr_output_state_finish(&state);
	// The scene renders on the next frame, after this flip completes.
	if(ok) wlr_output_schedule_frame(wm->output);
	if(!ok) {
		// Some drivers want the table with a frame: render one with it.
		wlr_output_state_init(&state);
		ok=wlr_scene_output_build_state(wm->scene_output,&state,options);
		if(ok) {
			wlr_output_state_set_color_transform(&state,tr);
			ok=wlr_output_test_state(wm->output,&state) && wlr_output_commit_state(wm->output,&state);
		}
		wlr_output_state_finish(&state);
	}
	if(tr) wlr_color_transform_unref(tr);
	if(!ok) {
		// The output refused a gamma table: restore true colour, stop asking
		// and tell the Panel.
		fprintf(stderr,"mothership-wm: the output rejected the Night watch gamma table at %.0f K\n",k);
		struct wlr_output_state reset;
		wlr_output_state_init(&reset);
		wlr_output_state_set_color_transform(&reset,NULL);
		bool restored=wlr_output_commit_state(wm->output,&reset);
		if(!restored) fputs("mothership-wm: could not restore the output gamma table\n",stderr);
		else wlr_output_schedule_frame(wm->output);
		wlr_output_state_finish(&reset);
		wm->night.dirty=false;
		wm->night.from=wm->night.to=wm->night.shown=NIGHT_WATCH_MAX_K;
		if(wm->map_pointer && wl_resource_get_version(wm->map_pointer)>=MOTHERSHIP_MAP_POINTER_V1_NIGHT_WATCH_AVAILABLE_SINCE_VERSION)
			mothership_map_pointer_v1_send_night_watch_available(wm->map_pointer,0);
		return restored;
	}
	wm->night.shown=k;
	wm->night.dirty=!done;
	return true;
}

static void map_pointer_set_night_watch(struct wl_client *client,struct wl_resource *resource,uint32_t kelvin,uint32_t ramp_ms) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!authenticated_panel(wm,resource) || !night_watch_available(wm)) return;
	double target=kelvin==0?NIGHT_WATCH_MAX_K:kelvin<NIGHT_WATCH_MIN_K?NIGHT_WATCH_MIN_K:
		kelvin>NIGHT_WATCH_MAX_K?NIGHT_WATCH_MAX_K:kelvin;
	if(target==wm->night.to && !wm->night.dirty) return;
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC,&now);
	wm->night.from=wm->night.shown;
	wm->night.to=target;
	wm->night.ramp_ms=ramp_ms>10000?10000:ramp_ms;
	wm->night.start_us=monotonic_us(now);
	wm->night.dirty=true;
	wlr_output_schedule_frame(wm->output);
}

// XF86MonBrightness keys belong to the watched Panel, which sets the backlight.
static bool brightness_key(void *data,int step) {
	struct nested *wm=data;
	if(!authenticated_panel(wm,wm->map_pointer) ||
			wl_resource_get_version(wm->map_pointer)<MOTHERSHIP_MAP_POINTER_V1_BRIGHTNESS_KEY_SINCE_VERSION) return false;
	mothership_map_pointer_v1_send_brightness_key(wm->map_pointer,step);
	return true;
}

static void on_frame(struct wl_listener *listener, void *data) {
	(void)data;
	struct nested *wm = wl_container_of(listener, wm, frame);
	if(wm->hw_session && !wm->hw_session->active) return;
	send_dock_gap(wm);
	send_focused_window(wm);
	send_window_units(wm);
	rule_pick_frame(wm);
	if(wm->display_request.pending && wm->map_pointer && !wm->output->frame_pending) {
		wm->display_request.pending=false;
		display_commit(wm,wm->map_pointer,wm->display_request.w,wm->display_request.h,
			wm->display_request.hz,wm->display_request.scale);
		// A successful modeset submits a buffer of its own.
		wlr_output_schedule_frame(wm->output);
		return;
	}
	struct timespec now;
	bool timed=clock_gettime(CLOCK_MONOTONIC,&now)==0;
	bool tracing=timed && render_debug_active(wm->render_debug);
	if(tracing && (wm->node_motion.active || wm->flow_sliding || wm->reorder.active || wm->mode_slide_view ||
			wm->stage_flight_count || wm->maximize.view || wm->picker_rail_sliding))
		render_debug_source(wm->render_debug,RENDER_MOTION);
	if(timed) {flow_reorder_frame(wm,now);draw_pip(wm,now);}
	if (timed) {node_motion_frame(wm,now);flow_slide_frame(wm,now);mode_slide_frame(wm,now);maximize_frame(wm,now);stage_scale_frame(wm,now);strip_draw(wm,now);pin_draw(wm,now);picker_draw(wm);picker_focus_draw(wm,now);group_frame(wm,now);tray_flights_frame(wm,now);
		deck_slides_frame(wm,now.tv_sec*1000LL+now.tv_nsec/1000000);
		keys_frame(wm,now.tv_sec*1000LL+now.tv_nsec/1000000);tab_hold_frame(wm);}
	if(timed && window_motion_frame(wm,now) && tracing)
		render_debug_source(wm->render_debug,RENDER_MOTION);
	enum video_frost_result frost=FROST_OFF;
	const double map=!wm->node_motion.active?home_fleet(wm):timed?
		node_tween_at(&wm->node_motion.hud,monotonic_us(now)):0;
	if (wm->video_frost_requested && map>0 && wm->map_hud &&
			wm->map_hud->layer->surface->mapped && wm->wallpaper) {
		video_frost_fade(wm->video_frost,map);
		frost=video_frost_update(wm->video_frost,wm->wallpaper->layer->surface,
			wm->parent_window.width,wm->parent_window.height,wm->video_frost_margin,wm->dock_gap,wm->video_frost_tray);
	} else video_frost_hide(wm->video_frost);
	decorate_frames(wm);
	unsigned scene_glass_trace=0;
	if(place_dialogs(wm)) nested_seat_refresh_dialog(wm->seat);
	wm->return_previews_shown=draw_flow_return_previews(wm);
	update_return_hover(wm);
	bool shell_drawn=wm->panel && wm->panel->layer->surface->mapped;
	struct wlr_scene_node *below_shell[]={
		&wm->background->node,&wm->wallpaper_tree->node,&wm->app_tree->node,
	};
	for(unsigned i=0;i<SCENE_GLASS_COUNT;i++) {
		unsigned alpha=shell_drawn?wm->scene_glass[i].alpha:0;
		scene_glass_trace|=scene_glass_update(wm->scene_glass[i].glass,wm->scene_glass[i].box,alpha,
			wm->drag!=NULL,wl_display_get_event_loop(wm->server),
			below_shell,sizeof below_shell/sizeof below_shell[0]);
	}
	struct timespec submit;
	const struct wlr_scene_output_state_options *options=NULL;
	if(tracing) {
		if(frost==FROST_REBUILT)render_debug_source(wm->render_debug,RENDER_FROST);
		if(scene_glass_trace) render_debug_source(wm->render_debug,scene_glass_trace);
		options=render_debug_scene_begin(wm->render_debug,wm->scene_output);
		clock_gettime(CLOCK_MONOTONIC,&submit);
	}
	bool submitted = wm->screenshot.pending && screenshot_frame(wm, options);
	if (!submitted && !(timed && night_watch_commit(wm, now, options)) &&
			!wlr_scene_output_commit(wm->scene_output, options)) {
		stop(wm, "could not render the nested output");
		return;
	}
	if(tracing) {
		render_debug_frame(wm->render_debug,now,submit,frost);
		render_debug_scene_end(wm->render_debug);
	}
	if (wm->reveal_ack) {
		uint64_t ack=wm->reveal_ack;
		wm->reveal_ack=0;
		domain_send(wm,"applied",ack);
	}
	if (timed) wlr_scene_output_send_frame_done(wm->scene_output,&now);
	if (wm->screenshot.window) screenshot_window_frame(wm);
}

static bool named_view(struct nested *wm) {
	return wm->domain_active && !wm->home_active;
}

static bool node_view(struct nested *wm) {
	return wm->default_node_active || named_view(wm);
}
static bool is_flow(struct nested *wm) {
	return node_view(wm) && flow_layout(wm->layout);
}

static bool is_stage(struct nested *wm) {
	return node_view(wm) && wm->layout==STAGE;
}
static bool view_has_frame(struct nested *wm) {return is_flow(wm) || is_stage(wm);}
static enum frame_client view_frame_client(const struct xdg_view *view) {
	if(!view->decoration) return FRAME_CLIENT_NONE;
	switch(view->decoration->requested_mode) {
	case WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE: return FRAME_CLIENT_SERVER;
	case WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE: return FRAME_CLIENT_CLIENT;
	default: return FRAME_CLIENT_ANY;
	}
}
// Frame this window would get in a Flow or Stage slot of any size.
static enum frame_kind view_frame_style(const struct xdg_view *view) {
	return frame_kind_for(true,INT_MAX,INT_MAX,view_frame_client(view));
}
static void set_view_decoration(struct xdg_view *view,bool framed) {
	struct wlr_xdg_toplevel_decoration_v1 *d=view->decoration;
	// Clients commonly create decorations before xdg_shell's first commit.
	// wlroots cannot schedule a configure until that surface is initialized.
	if(!d || !d->toplevel->base->initialized)return;
	enum wlr_xdg_toplevel_decoration_v1_mode mode=framed?
		WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE:WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE;
	if(d->scheduled_mode!=mode)wlr_xdg_toplevel_decoration_v1_set_mode(d,mode);
}

// A change in what the client negotiated changes the frame and the client
// size, so place the window again. Placement sends the decoration mode.
static void view_decoration_requested(struct wl_listener *listener,void *data) {
	(void)data;
	struct xdg_view *view=wl_container_of(listener,view,decoration_request);
	if(view->slot>=0 && !view->dialog) place_view(view);
	set_view_decoration(view,view->slot>=0 && !view->dialog && view_has_frame(view->wm) &&
		view->chrome && frame_server_side(view->frame_kind));
}

static void detach_view_decoration(struct xdg_view *view) {
	if(!view->decoration)return;
	wl_list_remove(&view->decoration_request.link);
	wl_list_remove(&view->decoration_destroy.link);
	view->decoration=NULL;
}

static void view_decoration_destroyed(struct wl_listener *listener,void *data) {
	(void)data;
	struct xdg_view *view=wl_container_of(listener,view,decoration_destroy);
	detach_view_decoration(view);
	// Without the object the client draws its own header again.
	if(view->slot>=0 && !view->dialog && !view->wm->cleaning) place_view(view);
}

static void on_new_decoration(struct wl_listener *listener,void *data) {
	struct nested *wm=wl_container_of(listener,wm,new_decoration);
	struct wlr_xdg_toplevel_decoration_v1 *d=data;
	struct xdg_view *view;
	wl_list_for_each(view,&wm->views,link) {
		if(view->toplevel!=d->toplevel)continue;
		view->decoration=d;
		view->decoration_request.notify=view_decoration_requested;
		view->decoration_destroy.notify=view_decoration_destroyed;
		wl_signal_add(&d->events.request_mode,&view->decoration_request);
		wl_signal_add(&d->events.destroy,&view->decoration_destroy);
		view_decoration_requested(&view->decoration_request,NULL);
		return;
	}
	// A toplevel we cannot manage must keep its own window controls.
	if(d->toplevel->base->initialized)
		wlr_xdg_toplevel_decoration_v1_set_mode(d,WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
}

static bool view_maximized(struct xdg_view *v) {
	return is_flow(v->wm) && v->maximized;
}

static bool view_floats(struct xdg_view *view) {
	return view->wm->layout==FLOAT || (is_flow(view->wm) && view->flowed_out);
}

static bool view_resizes_in_layout(struct xdg_view *view) {
	struct nested *wm=view->wm;
	if ((!is_flow(wm) && !is_stage(wm)) || view_floats(view) || view_maximized(view))
		return false;
	struct xdg_view *members[FLOW_GROUP_MAX];
	return group_members(wm,view,members,true)<2;
}

static int flow_rect_center(bool vertical,int w,int h,struct rect unit,bool grouped) {
	if (vertical) return (grouped?12:(h-unit.height)/2)-unit.y;
	return (w-unit.width)/2-unit.x;
}

static int flow_center(struct nested *wm, struct xdg_view *view) {
	int w=wm->parent_window.width,h=wm->parent_window.height;
	struct rect unit=view->flow_unit;
	bool grouped=unit.width!=view->flow_base.width || unit.height!=view->flow_base.height;
	return flow_rect_center(flow_vertical(wm->layout,w,h),w,h,unit,grouped);
}

// A resize preview uses the same slot and scroll bounds as the committed layout,
// while leaving all live view geometry unchanged.
static struct rect layout_flow(struct nested *wm,struct xdg_view *center,
		struct xdg_view *preview,struct rect proposed) {
	int w=wm->parent_window.width,h=wm->parent_window.height;
	struct rect preview_box={0};
	if (w<1 || h<1) return preview_box;
	bool vertical=flow_vertical(wm->layout,w,h);
	int cursor=0,high=0,low=0;
	bool first=true;
	bool placed[NODE_WINDOWS]={0};
	for (int i=0;i<wm->visible_count;i++) {
		struct xdg_view *v=wm->slots[i];
		if (placed[i] || v->flowed_out || v->minimized) continue;
		struct xdg_view *group[FLOW_GROUP_MAX];
		int n=group_members(wm,v,group,true);
		struct rect unit;
		if(n>=2) {
			const int pad=12;
			int bottom=node_dock_top_at(wm,h,wm->dock_gap)-SHELL_NODE_GUIDE_HEIGHT-SHELL_NODE_GUIDE_GAP;
			int gh=clamp_int(bottom-pad*2,240,h-pad*2);
			struct rect area={vertical?pad:cursor,vertical?cursor:(h-gh)/2,w-2*pad,gh};
			if(!vertical) area.y=pad; // Keep the bottom flush with work-area limits.
			struct rect tiles[FLOW_GROUP_MAX];
			if(!preview) group_window_tiles(area,n,v->group_sx,v->group_sy,tiles);
			for(int j=0;j<n;j++) {
				if(!preview) {
					group[j]->flow_base=tiles[j];
					group[j]->flow_unit=area;
				}
				placed[group[j]->slot]=true;
			}
			unit=area;
		} else {
			int requested_width=v->flow_width,requested_height=v->flow_height;
			if (!requested_width) {
				struct wlr_box g=v->toplevel->base->geometry;
				enum frame_kind kind=view_frame_style(v);
				int fw=2*frame_edge(kind),fh=frame_top(kind)+frame_bottom(kind);
				requested_width=g.width>0 && g.width<w ? g.width+fw : 720+fw;
				requested_height=g.height>0 && g.height<h ? g.height+fh : 520+fh;
			}
			int vw=clamp_int(v==preview?proposed.width:requested_width,w<180?w:180,w);
			int vh=clamp_int(v==preview?proposed.height:requested_height,h<100?h:100,h);
			unit=(struct rect){vertical?(w-vw)/2:cursor,vertical?cursor:(h-vh)/2,vw,vh};
			if(!preview) {
				v->flow_width=requested_width;
				v->flow_height=requested_height;
				v->flow_base=v->flow_unit=unit;
			} else if(v==preview) preview_box=unit;
		}
		low=flow_rect_center(vertical,w,h,unit,n>=2);
		if(first) high=low;
		first=false;
		cursor+=(vertical?unit.height:unit.width)+FLOW_GAP;
	}
	if(preview) {
		int offset=clamp_int(wm->flow_offset,low,high);
		if(vertical) preview_box.y+=offset;
		else preview_box.x+=offset;
		return preview_box;
	}
	wm->flow_high=high;
	wm->flow_low=low;
	if (center && center->slot>=0 && !center->minimized && !center->flowed_out)
		wm->flow_offset=flow_center(wm,center);
	wm->flow_offset=clamp_int(wm->flow_offset,low,high);
	return preview_box;
}

static void arrange_flow(struct nested *wm, struct xdg_view *center) {
	resize_cancel(wm);
	flow_reorder_finish(wm);
	wm->flow_sliding=false;
	if (is_flow(wm)) layout_flow(wm,center,NULL,(struct rect){0});
}

static struct wlr_box window_unfold_box(struct wlr_box frame,double progress) {
	// The Systems board uses this same quadratic width curve. Keep the
	// window's logical center fixed and its app pixels at their normal scale.
	int width=fmax(1,round(frame.width*progress*(2-progress)));
	frame.x+=(frame.width-width)/2;
	frame.width=width;
	return frame;
}

static void clip_chrome(struct xdg_view *view,struct wlr_scene_rect *scene,struct wlr_box rect,
		bool shown,const struct wlr_box *aperture) {
	if(!scene) return;
	struct wlr_box visible=rect;
	bool paint=shown && (!aperture || wlr_box_intersection(&visible,&rect,aperture));
	wlr_scene_node_set_enabled(&scene->node,paint);
	if(!paint) return;
	wlr_scene_node_set_position(&scene->node,visible.x-view->placement.x,visible.y-view->placement.y);
	wlr_scene_rect_set_size(scene,visible.width,visible.height);
}

// Show the part of a placed view inside the aperture, or all of it without one.
static void clip_view(struct xdg_view *view,const struct wlr_box *aperture,bool has_frame) {
	struct rect r=view->placement;
	struct wlr_box frame={r.x,r.y,r.width,r.height};
	int bar=view->content_top,bottom=view->content_bottom,edge=view->content_edge;
	struct wlr_box target={r.x+edge,r.y+bar,r.width-2*edge,r.height-bar-bottom},visible=target;
	bool shown=!aperture || wlr_box_intersection(&visible,&target,aperture);
	wlr_scene_node_set_enabled(&view->content->node,shown);
	wlr_scene_node_set_enabled(&view->popups->node,shown);
	if(shown) {
		struct wlr_box clip={
			view->toplevel->base->geometry.x + visible.x-target.x,
			view->toplevel->base->geometry.y + visible.y-target.y,
			visible.width,visible.height,
		};
		wlr_scene_subsurface_tree_set_clip(&view->tree->node,&clip);
	}
	bool legacy=!has_frame && bar>0;
	clip_chrome(view,view->bar,(struct wlr_box){r.x,r.y,r.width,bar},legacy,aperture);
	clip_chrome(view,view->grip,(struct wlr_box){
		r.x+r.width-FLOAT_GRIP,r.y+r.height-FLOAT_GRIP,FLOAT_GRIP,FLOAT_GRIP},legacy,aperture);
	if (view->chrome && has_frame && bar>0) {
		struct wlr_box crop;
		bool visible_frame=!aperture || wlr_box_intersection(&crop,&frame,aperture);
		window_chrome_show(view->chrome,visible_frame);
		if (visible_frame && aperture) {
			crop.x-=r.x;crop.y-=r.y;
			window_chrome_clip(view->chrome,&crop);
		} else if (visible_frame) window_chrome_clip(view->chrome,NULL);
	}
}

static void apply_view_clip(struct xdg_view *view) {
	if(!view || !view->tree || (!view->frame->node.enabled && view->wm->maximize.view!=view)) return;
	const struct rect r=view->placement;
	struct wlr_box opening;
	const struct wlr_box *aperture=NULL;
	if(view->wm->revealing) aperture=&view->wm->aperture;
	else if(view->opening.started) {
		opening=window_unfold_box((struct wlr_box){r.x,r.y,r.width,r.height},view->opening.progress);
		aperture=&opening;
	}
	clip_view(view,aperture,view_has_frame(view->wm));
}

// Holding Meta raises the window chords over the focused frame's lower edge.
static bool tab_can_join(struct xdg_view *);
static const char *frame_hints(struct nested *wm,struct xdg_view *view,bool movable,char *out,size_t size) {
	const char *close=nested_seat_close_key_name(wm->seat);
	if(wm->focused!=view || !close) return NULL;
	const char *pin=pin_ready(wm)?(wl_list_empty(&view->pin_link)?"|Meta + P Pin":"|Meta + P Unpin"):"";
	// A deck adds its keys before Move, which drops first on narrow frames.
	const char *media=!view->media.shown?"":
		view->media.state==MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_PLAYING?
		"|Meta + . Pause|Meta + [ ] Track":"|Meta + . Play|Meta + [ ] Track";
	struct xdg_view *stack[NODE_WINDOWS];
	const char *tabs=tab_members(view,stack)?"|Meta + ` Tab|Meta + T Separate":
		tab_can_join(view)?"|Meta + T Join":"";
	snprintf(out,size,"Meta + %s Close%s%s%s%s",close,pin,tabs,media,
		movable?"|Meta + Shift + Arrows Move":"");
	return out;
}

// The tab waits out a tap or a quick chord, then rises while Meta stays down.
enum { KEYS_HOLD_MS=350, KEYS_RISE_MS=140, KEYS_SINK_MS=90 };
static int keys_hold_done(void *data) {
	struct nested *wm=data;
	struct xdg_view *view=wm->focused;
	if(!view || !view->chrome || view->slot<0 || !nested_seat_peek_keys(wm->seat)) return 0;
	wm->keys.up=true;
	wlr_output_schedule_frame(wm->output);
	return 0;
}

static void meta_key(void *data,bool held) {
	struct nested *wm=data;
	if(!wm->keys.timer && held)
		wm->keys.timer=wl_event_loop_add_timer(wl_display_get_event_loop(wm->server),keys_hold_done,wm);
	if(wm->keys.timer) wl_event_source_timer_update(wm->keys.timer,held?KEYS_HOLD_MS:0);
	if(held || !wm->keys.up) return;
	wm->keys.up=false;
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

static void keys_frame(struct nested *wm,int64_t ms) {
	struct xdg_view *view=wm->focused,*shown=find_view(wm,wm->keys.id);
	if(!wm->keys.up && !shown) return;
	const bool ready=view && view->chrome && view->slot>=0 && view->frame->node.enabled &&
		view->frame_kind!=FRAME_NONE && view_has_frame(wm) && !wm->revealing;
	// The tab belongs to the focused window; it never slides between two.
	if(shown && (!ready || shown!=view)) {
		if(shown->chrome) window_chrome_keys(shown->chrome,NULL,0);
		wm->keys.id=0;wm->keys.risen=0;
	}
	if(!ready) return;
	const double target=wm->keys.up?1:0;
	const double step=wm->keys.id?fmax(0,(double)(ms-wm->keys.last))/(wm->keys.up?KEYS_RISE_MS:KEYS_SINK_MS):0;
	wm->keys.last=ms;
	wm->keys.id=view->id;
	if(!wm->strip_motion) wm->keys.risen=target;
	else if(target>wm->keys.risen) wm->keys.risen=fmin(target,wm->keys.risen+step);
	else wm->keys.risen=fmax(target,wm->keys.risen-step);
	char hints[224];
	const struct rect r=view->placement;
	window_chrome_keys(view->chrome,wm->keys.risen>0?frame_hints(wm,view,is_flow(wm) && !view_floats(view) &&
		!view_maximized(view) && r.width>0,hints,sizeof(hints)):NULL,strip_ease_out(wm->keys.risen));
	if(!wm->keys.up && wm->keys.risen<=0) wm->keys.id=0;
	if(wm->keys.risen!=target) wlr_output_schedule_frame(wm->output);
}

// Hand the view's player to its chrome; the deck paints on its own buffer.
static void apply_view_media(struct xdg_view *view) {
	if(!view->chrome) return;
	const struct window_media m={
		.shown=view->media.shown,.sunk=view->deck.sunk,.leaving=!view->media.shown && view->deck.start,
		.playing=view->media.state==MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_PLAYING,
		.caps=view->media.caps,.title=view->media.title,.artist=view->media.artist,
		.position_ms=view->media.position,.length_ms=view->media.length,.sampled_ms=view->media.sampled,
	};
	window_chrome_media(view->chrome,&m);
	if(m.leaving) return;
	if(view->media.art_dirty) {
		view->media.art_dirty=false;
		window_chrome_media_art(view->chrome,view->media.art,view->media.art_w,view->media.art_h);
	}
	if(view->media.levels_dirty) {
		view->media.levels_dirty=false;
		if(m.playing) window_chrome_media_levels(view->chrome,view->media.levels,view->media.level_count);
	}
}

static void place_view(struct xdg_view *view) {
	if (view == NULL || view->slot < 0 || view->tree == NULL || view->wm->output == NULL ||
			view->minimized || (!view->frame->node.enabled && view->wm->maximize.view!=view)) {
		return;
	}
	struct nested *wm = view->wm;
	int width = wm->parent_window.width;
	int height = wm->parent_window.height;
	if (width <= 0 || height <= FLOAT_BAR + FLOAT_GRIP) {
		return;
	}
	bool node=node_view(wm),flow=is_flow(wm),stage=is_stage(wm);
	bool floating=node && view_floats(view),standalone_maximized=view_maximized(view);
	struct xdg_view *layout_group[FLOW_GROUP_MAX];
	int count=group_members(wm,view,layout_group,true);
	bool grouped=count>=2;
	bool group_maximized=grouped && view->group_maximized;
	bool maximized=standalone_maximized || group_maximized;
	struct rect r,tile_hull={0};
	if (standalone_maximized || (node && wm->layout==STACK)) {
		// App frame ends against the fixed rail, never on top of its controls.
		int work=node_dock_top(wm);
		r = (struct rect){0, 0, width, work>0?work:height};
	} else if (!node) {
		int middle = width / 2;
		r = view->slot == 0 ? (struct rect){0, 0, middle, height} :
			(struct rect){middle, 0, width - middle, height};
	} else if (stage) {
		r=stage_bounds(wm);
		if(group_maximized) {
			r=group_bounds(wm,view);
		} else if(grouped) {
			struct rect tiles[FLOW_GROUP_MAX];
			tile_hull=r;
			group_window_tiles(r,count,view->group_sx,view->group_sy,tiles);
			for(int i=0;i<count;i++) if(layout_group[i]==view) {r=tiles[i];break;}
		} else r=stage_window_rect(r,view->stage_width,view->stage_height);
	} else if (floating) {
		if (view->floating.width == 0 && view->rule_w > 0 && view->rule_h > 0) {
			// A rule float opens at the size the app mapped with, centred
			// in the work area above the rail.
			int work = node_dock_top(wm);
			if (work <= 0 || work > height) work = height;
			enum frame_kind kind = view_frame_style(view);
			int fw = view->rule_w + 2*frame_edge(kind);
			int fh = view->rule_h + frame_top(kind) + frame_bottom(kind);
			if (fw > width) fw = width;
			if (fh > work) fh = work;
			view->floating = (struct rect){(width - fw)/2, (work - fh)/2, fw, fh};
		} else if (view->floating.width == 0) {
			view->floating = float_start(view->slot, width, height);
		}
		r = view->floating = float_rect(view->floating, width, height);
	} else if (flow) {
		r=view->flow_base;
		if(grouped) tile_hull=group_bounds(wm,view);
		if(group_maximized) r=tile_hull;
		else if(flow_vertical(wm->layout,width,height)) r.y+=wm->flow_offset;
		else r.x+=wm->flow_offset;
	} else {
		r = tile_rect(view->slot, wm->visible_count, width, height);
	}
	enum frame_kind kind=frame_kind_for(flow||stage,r.width,r.height,view_frame_client(view));
	bool framed=kind!=FRAME_NONE;
	int bar=framed?frame_top(kind):(!flow && floating)?FLOAT_BAR:0;
	int edge=frame_edge(kind),bottom=frame_bottom(kind);
	// A window that owns a player grows its lower edge by the deck row. The
	// outer frame stays put, so the client gets one smaller size.
	view->media.shown=framed && view->media.state!=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_NONE &&
		r.width>=200 && r.height-bar-bottom-WINDOW_MEDIA_DECK>=80;
	if(view->deck.up!=view->media.shown) view->deck.start=0;
	if(!view->deck.start) view->deck.sunk=view->media.shown?0:1;
	// The app gets one new size, while the edge covers the difference: before
	// the edge sinks, or once it has risen.
	const int kept=bottom+(view->media.shown && !view->deck.start?WINDOW_MEDIA_DECK:0);
	if(view->media.shown || view->deck.start) bottom+=window_media_rise(view->deck.sunk);
	struct rect moved=r;
	if(wm->mode_slide_view==view){r.x+=wm->mode_slide_x;r.y+=wm->mode_slide_y;}
	if(wm->reorder.active) {
		r.x+=(int)round(view->reorder_x*wm->reorder.remaining);
		r.y+=(int)round(view->reorder_y*wm->reorder.remaining);
	}
	tile_hull.x+=r.x-moved.x;tile_hull.y+=r.y-moved.y;
	view->placement=r;
	view->frame_kind=kind;
	view->content_top=bar;
	view->content_bottom=bottom;
	view->content_edge=edge;
	wlr_scene_node_set_position(&view->frame->node,r.x,r.y);
	wlr_scene_node_set_position(&view->content->node,edge,bar);
	wlr_scene_node_set_position(&view->popups->node,edge,bar);
	if (framed && !view->chrome) {
		view->chrome=window_chrome_create(view->frame);
		wlr_scene_node_raise_to_top(&view->popups->node);
	}
	if (view->chrome) {
		apply_view_media(view);
		if (framed) {
			struct xdg_view *stack[NODE_WINDOWS];
			const int tabs=tab_members(view,stack);
			const bool named=view->app_name && *view->app_name;
			const char *app=named?view->app_name:tabs?view->toplevel->app_id:view->toplevel->title;
			char title[256],hung[48],titles[NODE_WINDOWS][256];
			struct window_frame_tab row[NODE_WINDOWS];
			int open=0;
			// The plates need the room, so "Brave Web Browser" says just Brave.
			const char *brief;
			for(int i=0;i<tabs && named;i++)
				if(window_status_short_name(app,window_status_words(stack[i]->toplevel->title),&brief)) {app=brief;break;}
			for(int i=0;i<tabs;i++) {
				struct xdg_view *v=stack[i];
				const char *full=v->toplevel->title;
				// A window titled only with its app's name still needs a label.
				row[i]=(struct window_frame_tab){
					.title=window_status_title(app,full,titles[i],sizeof(titles[i]))?titles[i]:full && *full?full:app,
					.attention=v!=view && (v->attention || v->hung_since || (v->status.note && *v->status.note))};
				if(v==view) open=i;
			}
			struct window_frame look={.width=r.width,.height=r.height,
				.scale=(double)wm->parent_window.scale_120/120,.name=app,
				.title=!tabs && window_status_title(view->app_name,view->toplevel->title,title,sizeof(title))?title:NULL,
				.tabs=row,.tab_count=tabs,.tab_open=open,
				.note=view->status.note,
				.microphone=view->status.flags&MOTHERSHIP_MAP_POINTER_V1_WINDOW_FLAG_MICROPHONE,
				.camera=view->status.flags&MOTHERSHIP_MAP_POINTER_V1_WINDOW_FLAG_CAMERA,
				.focused=wm->focused==view,.lit=wm->focused==view,.pinned=!wl_list_empty(&view->pin_link),
				.float_action=flow && !grouped,.floating=floating,.maximized=maximized,
				.small_actions=stage || grouped,.minimize=!grouped,.resizable=!grouped && !maximized};
			if(view->hung_since) {
				window_status_hung(window_chrome_now_ms()-view->hung_since,hung,sizeof(hung));
				look.note=hung;
			}
			if(grouped) {
				// Members are cut from one sheet of metal. The last one, at its lower
				// right, carries the group's number and Minimize.
				struct rect g=view->group_maximized?r:tile_hull;
				look.hull_x=g.x-r.x;look.hull_y=g.y-r.y;look.hull_w=g.width;look.hull_h=g.height;
				for(int i=0;i<count;i++) look.lit|=wm->focused==layout_group[i];
				if(view->group_maximized || layout_group[count-1]==view) look.group=(unsigned)view->group_id;
			}
			frame_load(view,layout_group,grouped?count:0,&look);
			window_chrome_icon(view->chrome,view->icon.buffer,view->icon.serial);
			window_chrome_update(view->chrome,&look);
		}
		else window_chrome_show(view->chrome,false);
	}
	if (floating && !flow && view->bar == NULL) {
		const float title_color[4]=SHELL_RGBA_F(shell.header,1);
		const float grip_color[4]=SHELL_RGBA_F(shell.focus,1);
		view->bar = wlr_scene_rect_create(view->frame, r.width, FLOAT_BAR, title_color);
		view->grip = wlr_scene_rect_create(view->frame, FLOAT_GRIP, FLOAT_GRIP, grip_color);
		wlr_scene_node_raise_to_top(&view->popups->node);
	}
	set_view_decoration(view,frame_server_side(kind) && view->chrome);
	apply_view_clip(view);
	if (view->configured_maximized!=maximized) {
		view->configured_maximized=maximized;
		wlr_xdg_toplevel_set_maximized(view->toplevel,maximized);
	}
	// WM owns the pane bounds. Identify Stage windows as tiled so clients
	// do not apply their floating-window size clamp to the assigned size.
	bool tiled=!maximized && (stage || (flow && !floating && grouped));
	if(view->configured_stage!=tiled) {
		view->configured_stage=tiled;
		wlr_xdg_toplevel_set_tiled(view->toplevel,tiled?
			WLR_EDGE_TOP|WLR_EDGE_BOTTOM|WLR_EDGE_LEFT|WLR_EDGE_RIGHT:0);
	}
	int request_w=node?r.width-2*edge:0, request_h=node?r.height-bar-kept:0;
	if (!view->frozen && (request_w != view->configure_w || request_h != view->configure_h)) {
		view->configure_w = request_w;
		view->configure_h = request_h;
		wlr_xdg_toplevel_set_size(view->toplevel, request_w, request_h);
	}
}

static struct xdg_view *dialog_owner(struct xdg_view *view) {
	while (view && view->mapped && view->dialog) view=view->dialog_parent;
	return view && view->mapped ? view : NULL;
}

// --- Window attention ----------------------------------------------------
// One flag per live window, beside focus and mapping. A request never moves
// focus; keyboard focus by any path clears the flag, unmap removes it. Only
// the window ID and state reach the shell.
static void attention_send(struct nested *wm,const struct xdg_view *view) {
	if(attention_ready(wm))
		mothership_map_pointer_v1_send_window_attention(wm->map_pointer,view->id>>32,(uint32_t)view->id,view->attention!=0);
}

static struct xdg_view *find_view(struct nested *,uint64_t);
static void attention_mark(struct nested *wm,struct xdg_view *view) {
	view=dialog_owner(view);
	if(!view || view->attention || view==wm->focused || wm->cleaning) return;
	view->attention=++wm->attention_order;
	struct xdg_view *front=tab_front(view);
	bool in_lane=front->slot>=0 && picker_scope(wm) && node_strip_active(wm);
	enum attention_pulse pulse=attention_pulse_for(in_lane,preview_on_panel(wm,front),
		wm->strip_motion,wm->attention_quiet);
	view->attention_pulse=pulse==ATTENTION_PULSE_CARD?group_ms():0;
	if(pulse==ATTENTION_PULSE_OVERFLOW) wm->attention_overflow_pulse=true;
	attention_send(wm,view);
	if(front!=view) place_view(front);
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

static void attention_clear(struct nested *wm,struct xdg_view *view) {
	if(!view->attention) return;
	view->attention=0;
	view->attention_pulse=0;
	if(wm->cleaning) return;
	attention_send(wm,view);
	struct xdg_view *front=tab_front(view);
	if(front!=view) place_view(front);
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

// The seat gave this surface keyboard focus.
static void attention_focus(void *data,struct wlr_surface *surface) {
	struct nested *wm=data;
	struct xdg_view *view;
	wl_list_for_each(view,&wm->views,link) {
		if(view->toplevel->base->surface!=surface) continue;
		struct xdg_view *owner=dialog_owner(view);
		if(owner) attention_clear(wm,owner);
		return;
	}
}

// A watching shell receives the current marks oldest first.
static void attention_replay(struct nested *wm) {
	wm->last_overflow_attention=-1;
	if(!attention_ready(wm)) return;
	for(uint64_t after=0;;) {
		struct xdg_view *next=NULL,*view;
		wl_list_for_each(view,&wm->views,link)
			if(view->attention>after && (!next || view->attention<next->attention)) next=view;
		if(!next) return;
		attention_send(wm,next);
		after=next->attention;
	}
}

static bool place_dialogs(struct nested *wm) {
	if (wm->cleaning || wl_list_empty(&wm->dialogs)) return false;
	int width=wm->parent_window.width;
	int height=node_view(wm) ? node_dock_top(wm) : wm->parent_window.height;
	struct wlr_box output={0,0,width,height};
	bool changed=false, any_visible=false;
	struct xdg_view *view;
	wl_list_for_each_reverse(view,&wm->dialogs,dialog_link) {
		struct xdg_view *owner=dialog_owner(view);
		struct wlr_box bounds, visible;
		if (owner) bounds=(struct wlr_box){owner->placement.x,owner->placement.y,
			owner->placement.width,owner->placement.height};
		bool show=!wm->revealing && owner && owner->slot>=0 && owner->frame->node.enabled &&
			wlr_box_intersection(&visible,&bounds,&output);
		changed|=view->frame->node.enabled!=show;
		wlr_scene_node_set_enabled(&view->frame->node,show);
		if (!show) continue;
		any_visible=true;
		struct wlr_box geometry=view->toplevel->base->geometry;
		if (geometry.width>width || geometry.height>height) {
			int request_w=geometry.width>width ? width : geometry.width;
			int request_h=geometry.height>height ? height : geometry.height;
			if (request_w!=view->configure_w || request_h!=view->configure_h) {
				// GTK may keep its natural size if this configure looks
				// like a suggestion for an unconstrained floating window.
				wlr_xdg_toplevel_set_tiled(view->toplevel,
					WLR_EDGE_TOP|WLR_EDGE_BOTTOM|WLR_EDGE_LEFT|WLR_EDGE_RIGHT);
				view->configured_stage=true;
				wlr_xdg_toplevel_set_size(view->toplevel,request_w,request_h);
			}
			view->configure_w=request_w;
			view->configure_h=request_h;
		}
		int x=visible.x+(visible.width-geometry.width)/2;
		int y=visible.y+(visible.height-geometry.height)/2;
		x=fmax(0,fmin(x,width-geometry.width));
		y=fmax(0,fmin(y,height-geometry.height));
		wlr_scene_node_set_position(&view->frame->node,x,y);
	}
	if (any_visible && wm->app_tree->children.prev!=&wm->dialog_tree->node.link)
		wlr_scene_node_raise_to_top(&wm->dialog_tree->node);
	return changed;
}

static struct wlr_surface *dialog_keyboard_target(void *data,struct wlr_surface *parent) {
	struct nested *wm=data;
	struct xdg_view *view;
	wl_list_for_each(view,&wm->dialogs,dialog_link) {
		struct xdg_view *owner=dialog_owner(view);
		if (!wm->revealing && owner && owner->slot>=0 && owner->frame->node.enabled &&
				owner->toplevel->base->surface==parent && view->frame->node.enabled)
			return view->toplevel->base->surface;
	}
	return parent;
}

// A surface whose client owns a window held for Cryosleep.
static bool client_frozen(void *data,struct wlr_surface *surface) {
	struct nested *wm=data;
	if(!surface || !surface->resource) return false;
	struct wl_client *client=wl_resource_get_client(surface->resource);
	struct xdg_view *view;
	wl_list_for_each(view,&wm->views,link)
		if(view->frozen && wl_resource_get_client(view->toplevel->base->resource)==client) return true;
	return false;
}

// The metal between two members resizes their split.
static bool group_rib_hit(struct nested *wm,struct xdg_view *v,double x,double y,struct nested_hit *hit) {
	struct xdg_view *members[FLOW_GROUP_MAX];
	const int count=group_members(wm,v,members,true);
	if(count<2 || v->group_maximized || wm->flow_sliding || wm->reorder.active ||
			wm->stage_flight_count || wm->maximize.view) return false;
	struct rect tiles[FLOW_GROUP_MAX];
	group_window_tiles(group_bounds(wm,v),count,v->group_sx,v->group_sy,tiles);
	const enum group_divider divider=flow_group_divider_at(tiles,count,x,y);
	if(divider==GROUP_DIVIDER_NONE) return false;
	hit->handle=members[0];
	hit->frame_resize=hit->defer_move_focus=true;
	hit->chrome_action=divider==GROUP_DIVIDER_COLUMNS?WINDOW_CHROME_GROUP_COLUMNS:WINDOW_CHROME_GROUP_ROWS;
	return true;
}

static struct nested_hit hit_view(void *data, double x, double y) {
	struct nested *wm = data;
	struct nested_hit hit = {0};
	if (wm->cleaning || wm->output == NULL) {
		return hit;
	}
	// A candidate popup takes pointer input but never focus.
	hit.surface = input_method_relay_popup_at(wm->input_method, x, y, &hit.x, &hit.y);
	if (hit.surface) return hit;
	// Wallpaper, HUD and the Node switcher are paint-only. Never hit-test their trees, even
	// before a client can commit its empty Wayland input region.
	struct wlr_scene_node *node = wlr_scene_node_at(&wm->shell_tree->node,
		x, y, &hit.x, &hit.y);
	if (node == NULL) {
		enum pip_action action=PIP_NONE;
		if(pip_shell_hit(wm->pip,x,y,&hit.surface,&hit.x,&hit.y,&action)) {
			hit.pip=true;
			hit.chrome_action=action;
			if(action==PIP_MOVE || action==PIP_RESIZE) {
				hit.handle=wm->pip;
				hit.resize=action==PIP_RESIZE;
				hit.defer_move_focus=true;
			} else if(action!=PIP_NONE) hit.decoration=wm->pip;
			return hit;
		}
		if (wm->node_motion.active) return hit;
		if (pin_at(wm,x,y)) {
			// The pin never forwards input to its app and never takes focus.
			hit.handle=&wm->pin;
			hit.pin=hit.defer_move_focus=true;
			return hit;
		}
		struct xdg_view *moving=wm->maximize.view;
		const struct wlr_box box=wm->maximize.painted;
		if(moving && wlr_box_contains_point(&box,x,y)) {
			const struct wlr_box source=wm->maximize.sprite.full;
			double bx=(x-box.x)*source.width/box.width;
			double by=(y-box.y)*source.height/box.height;
			if(wlr_box_contains_point(&wm->maximize.button,bx,by)) {
				hit.decoration=moving;
				hit.toplevel=moving->toplevel->base->surface;
				hit.chrome_action=WINDOW_CHROME_MAXIMIZE;
			}
			return hit;
		}
		node = wlr_scene_node_at(&wm->app_tree->node, x, y, &hit.x, &hit.y);
	}
	if (node == NULL) {
		return hit;
	}
	for(int i=0;wm->return_previews_shown && i<wm->visible_count;i++) {
		struct xdg_view *view=wm->slots[i];
		if(!view || !window_return_preview_owns_node(view->return_preview,node)) continue;
		if(flow_return_available(view) && !wm->picker_count && !wm->picker_keyboard) {
			hit.decoration=view;
			hit.chrome_action=WINDOW_CHROME_RETURN_MAXIMIZED;
		}
		return hit;
	}
	if (view_has_frame(wm)) {
		for (int i=0;i<wm->visible_count;i++) {
			struct xdg_view *v=wm->slots[i];
			if (!v || !v->chrome || !window_chrome_owns_node(v->chrome,node)) continue;
			enum window_chrome_hit action=window_chrome_hit_at(v->chrome,x-v->placement.x,y-v->placement.y);
			if (action==WINDOW_CHROME_NONE) return hit;
			if (group_rib_hit(wm,v,x,y,&hit)) return hit;
			hit.toplevel=v->toplevel->base->surface;
			hit.decoration=v;
			hit.chrome_action=action;
			if(action==WINDOW_CHROME_TAB) {
				hit.handle=v;hit.defer_move_focus=true;
				return hit;
			}
			// The seek line is a scrub handle; it never moves focus.
			if(action==WINDOW_CHROME_MEDIA_SEEK) {
				hit.x=x-v->placement.x;hit.y=y-v->placement.y;
				hit.handle=v;hit.defer_move_focus=true;
				return hit;
			}
			if (action==WINDOW_CHROME_RESIZE && wm->mode_slide_view!=v &&
					view_resizes_in_layout(v)) {
				hit.handle=v;
				hit.frame_resize=true;
			} else if (view_floats(v) && !view_maximized(v) &&
					(action==WINDOW_CHROME_TITLE || action==WINDOW_CHROME_RESIZE)) {
				hit.handle=v;hit.resize=action==WINDOW_CHROME_RESIZE;
			} else if(action==WINDOW_CHROME_TITLE && is_flow(wm) && (group_large(wm) || tab_can_join(v)) &&
					!v->maximized && !v->group_maximized) {
				hit.handle=v;hit.defer_move_focus=true;
			}
			return hit;
		}
	}
	if (node->type == WLR_SCENE_NODE_RECT && named_view(wm) && wm->layout == FLOAT) {
		for (int i = 0; i < NODE_WINDOWS; ++i) {
			struct xdg_view *v = wm->slots[i];
			if (v != NULL && ((v->bar != NULL && node == &v->bar->node) ||
					(v->grip != NULL && node == &v->grip->node))) {
				hit.handle = v;
				hit.resize = v->grip != NULL && node == &v->grip->node;
				hit.toplevel = v->toplevel->base->surface;
				return hit;
			}
		}
	}
	if (node->type != WLR_SCENE_NODE_BUFFER) {
		return hit;
	}
	struct wlr_scene_surface *surface = wlr_scene_surface_try_from_buffer(
		wlr_scene_buffer_from_node(node));
	if (surface == NULL) {
		return hit;
	}
	for (struct wlr_scene_tree *tree = node->parent; tree != NULL; tree = tree->node.parent) {
		if (tree->node.parent==wm->dialog_tree) {
			struct xdg_view *dialog;
			wl_list_for_each(dialog,&wm->dialogs,dialog_link) {
				if (dialog->frame!=tree) continue;
				struct xdg_view *owner=dialog_owner(dialog);
				if (owner && owner->slot>=0 && owner->frame->node.enabled) {
					hit.surface=surface->surface;
					hit.toplevel=owner->toplevel->base->surface;
				}
				return hit;
			}
		}
		if (wm->panel != NULL && wm->panel->scene->tree == tree) {
			hit.surface = surface->surface;
			// Any Node tray card can be dragged: up out of the tray it becomes
			// a tractor beam; on wide outputs it can also join a group.
			if(!wm->panel->wants_keyboard && !wm->picker_count &&
					!wm->picker_keyboard && node_strip_active(wm) &&
					y>=wm->node_strip.y && y<wm->node_strip.y+wm->node_strip.height) {
				struct xdg_view *v=strip_hit(wm,x,y);
				if(v) {hit.handle=v;hit.tray=true;hit.defer_move_focus=true;}
			}
			if (wm->panel->wants_keyboard) {
				hit.panel_keyboard = wm->panel->layer->surface;
			}
			return hit;
		}
		for (int i = 0; i < NODE_WINDOWS; ++i) {
			struct xdg_view *view = wm->slots[i];
			if (view != NULL && (view->content == tree || view->popups == tree)) {
				hit.surface = surface->surface;
				hit.toplevel = view->toplevel->base->surface;
				return hit;
			}
		}
	}
	return hit;
}

static void update_return_hover(struct nested *wm) {
	uint64_t id=0;
	if(wm->return_previews_shown && wm->strip_cursor_y>=0) {
		struct nested_hit hit=hit_view(wm,wm->return_cursor_x,wm->strip_cursor_y);
		if(hit.chrome_action==WINDOW_CHROME_RETURN_MAXIMIZED)
			id=((struct xdg_view *)hit.decoration)->id;
	}
	if(wm->return_hover!=id) {
		wm->return_hover=id;
		if(wm->output) wlr_output_schedule_frame(wm->output);
	}
}

static void group_drag_update(struct nested *,enum nested_move_phase,double,double);
static void present_flow(struct nested *);
static void present_stage(struct nested *);

static void resize_cancel(struct nested *wm) {
	if (!wm->resize.view) return;
	wm->resize.view=NULL;
	wm->resize.divider=GROUP_DIVIDER_NONE;
	window_resize_preview_hide(wm->resize.preview);
	if (wm->output) wlr_output_schedule_frame(wm->output);
}

static void group_resize_update(struct nested *wm,enum nested_move_phase phase,double x,double y) {
	struct xdg_view *view=wm->resize.view;
	struct xdg_view *members[FLOW_GROUP_MAX];
	int count=group_members(wm,view,members,true);
	enum group_divider divider=wm->resize.divider;
	bool columns=divider==GROUP_DIVIDER_COLUMNS;
	if(phase==MOVE_CANCEL || count<(columns?2:3) || !view->frame->node.enabled) {
		resize_cancel(wm);
		return;
	}
	struct rect tiles[FLOW_GROUP_MAX];
	struct rect area=wm->resize.start;
	int sx=view->group_sx,sy=view->group_sy;
	group_window_tiles(area,count,sx,sy,tiles);
	struct rect before=flow_group_divider(tiles,count,divider);
	if(columns)
		sx=flow_group_drag_split(sx,tiles[0].width,tiles[1].width,(int)round(x-wm->resize.x));
	else
		sy=flow_group_drag_split(sy,tiles[1].height,tiles[count-1].height,(int)round(y-wm->resize.y));
	group_window_tiles(area,count,sx,sy,tiles);
	struct rect after=flow_group_divider(tiles,count,divider);
	int movement=columns?after.x-before.x:after.y-before.y;
	if(phase==MOVE_UPDATE) {
		struct wlr_box band={before.x,before.y,before.width,before.height};
		if(columns) {
			band.x+=(before.width/2)+(movement<0?movement:0);
			band.width=abs(movement);
		} else {
			band.y+=(before.height/2)+(movement<0?movement:0);
			band.height=abs(movement);
		}
		window_resize_preview_band(wm->resize.preview,band,wm->parent_window.width,wm->parent_window.height);
		wlr_output_schedule_frame(wm->output);
		return;
	}
	resize_cancel(wm);
	if(!movement)return;
	for(int i=0;i<count;i++) {
		members[i]->group_sx=sx;
		members[i]->group_sy=sy;
	}
	if(is_stage(wm)) present_stage(wm);
	else {
		arrange_flow(wm,NULL);
		present_flow(wm);
	}
}

static int resized_dimension(int start,int delta,int room,int minimum,int maximum,int chrome) {
	if (!delta) return start;
	if (room<=chrome+1) return room;
	int min=clamp_int(minimum,1,room-chrome)+chrome;
	int max=maximum>0 ? clamp_int(maximum,min-chrome,room-chrome)+chrome : room;
	return clamp_int(start+delta,min,max);
}

static void resize_update(struct nested *wm,enum nested_move_phase phase,double x,double y) {
	struct xdg_view *view=wm->resize.view;
	if (phase==MOVE_CANCEL || view->slot<0 || !view->frame->node.enabled ||
			!view_resizes_in_layout(view)) {
		resize_cancel(wm);
		return;
	}
	bool stage=is_stage(wm);
	struct rect limit=stage ? stage_bounds(wm) :
		(struct rect){0,0,wm->parent_window.width,wm->parent_window.height};
	struct rect start=wm->resize.start;
	struct rect proposed=start;
	if (!stage) {
		// A centered Flow window must keep its lower resize corner above the rail.
		int rail_safe_height=2*node_dock_top_at(wm,limit.height,wm->dock_gap)-limit.height;
		if (rail_safe_height>=100)
			limit.height=rail_safe_height>start.height ? rail_safe_height : start.height;
	}
	const struct wlr_xdg_toplevel_state *client=&view->toplevel->current;
	int min_width=client->min_width, min_height=client->min_height;
	enum frame_kind kind=view_frame_style(view);
	int frame_w=2*frame_edge(kind),frame_h=frame_top(kind)+frame_bottom(kind);
	if (min_width<180-frame_w) min_width=180-frame_w;
	if (min_height<100-frame_h) min_height=100-frame_h;
	proposed.width=resized_dimension(start.width,(int)round(x-wm->resize.x),limit.width,
		min_width,client->max_width,frame_w);
	proposed.height=resized_dimension(start.height,(int)round(y-wm->resize.y),limit.height,
		min_height,client->max_height,frame_h);
	bool width_changed=proposed.width!=start.width;
	bool height_changed=proposed.height!=start.height;
	if (stage) {
		// Grow from the current corner; give way inward at the work-area edge.
		proposed.x=clamp_int(start.x,limit.x,limit.x+limit.width-proposed.width);
		proposed.y=clamp_int(start.y,limit.y,limit.y+limit.height-proposed.height);
	}
	if (phase==MOVE_UPDATE) {
		if (width_changed || height_changed) {
			if (!stage) proposed=layout_flow(wm,NULL,view,proposed);
			window_resize_preview_place(wm->resize.preview,
				&(struct wlr_box){start.x,start.y,start.width,start.height},
				&(struct wlr_box){proposed.x,proposed.y,proposed.width,proposed.height},
				wm->parent_window.width,wm->parent_window.height);
		} else window_resize_preview_hide(wm->resize.preview);
		wlr_output_schedule_frame(wm->output);
		return;
	}
	resize_cancel(wm);
	if (!width_changed && !height_changed) return;
	if (stage) {
		if (width_changed) view->stage_width=proposed.width;
		if (height_changed) view->stage_height=proposed.height;
		// Apply the size, then glide from the released bounds to the center.
		mode_slide_finish(wm);
		place_view(view);
		mode_slide_begin(wm,view,proposed);
	} else {
		if (width_changed) view->flow_width=proposed.width;
		if (height_changed) view->flow_height=proposed.height;
		arrange_flow(wm,wm->focused);
		present_flow(wm);
	}
}

static void tab_drag_start(struct nested *,struct xdg_view *,double,double);
static void tab_drag_update(struct nested *,enum nested_move_phase,double,double);
static void start_view_move(void *data, struct nested_hit hit, double x, double y) {
	struct nested *wm = data;
	if(hit.pip) {pip_shell_start_drag(wm->pip,hit.resize,x,y);return;}
	if(hit.chrome_action==WINDOW_CHROME_MEDIA_SEEK && hit.decoration) {
		media_scrub_start(wm,hit.decoration,hit.x);
		return;
	}
	if(hit.pin) {
		wm->pin.grabbed_id=pin_at(wm,x,y);
		wm->pin.moved=false;
		wm->pin.grab_x=x;wm->pin.grab_y=y;
		return;
	}
	flow_reorder_finish(wm);
	if(hit.chrome_action==WINDOW_CHROME_TAB && hit.decoration) {
		tab_drag_start(wm,hit.decoration,x,y);
		return;
	}
	if (hit.frame_resize) {
		struct xdg_view *view=hit.handle;
		struct rect start=view->placement;
		enum group_divider divider=GROUP_DIVIDER_NONE;
		if(hit.chrome_action==WINDOW_CHROME_GROUP_COLUMNS || hit.chrome_action==WINDOW_CHROME_GROUP_ROWS) {
			divider=hit.chrome_action==WINDOW_CHROME_GROUP_COLUMNS?GROUP_DIVIDER_COLUMNS:GROUP_DIVIDER_ROWS;
			start=group_bounds(wm,view);
		}
		wm->flow_sliding=false;
		wm->resize.view=view;
		wm->resize.divider=divider;
		wm->resize.start=start;
		wm->resize.x=x;
		wm->resize.y=y;
		return;
	}
	wm->drag = hit.handle;
	if(hit.defer_move_focus) {
		struct xdg_view *v=hit.handle;
		wm->group_grab=(__typeof__(wm->group_grab)){.source=v->id,.x=x,.y=y,
			.from_x=x,.from_y=y,.tray=hit.tray};
		if(hit.tray) {
			struct wlr_scene_buffer *image=wm->preview[v->slot].image;
			int ix,iy;
			wm->group_grab.pickup=(struct rect){0,0,66,38};
			if(wlr_scene_node_coords(&image->node,&ix,&iy) &&
					image->dst_width>0 && image->dst_height>0) {
				wm->group_grab.pickup=(struct rect){ix-round(x),iy-round(y),
					image->dst_width,image->dst_height};
			}
		}
		return;
	}
	if(wm->drag && wm->mode_slide_view==wm->drag){
		wm->drag->floating=wm->drag->placement;
		wm->mode_slide_view=NULL;
	}
	wm->drag_rect = wm->drag->floating;
	wm->drag_x = (int)x;
	wm->drag_y = (int)y;
	wm->drag_resize = hit.resize;
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

static void update_view_move(void *data, enum nested_move_phase phase, double x, double y) {
	struct nested *wm = data;
	if(pip_shell_dragging(wm->pip)) {
		pip_shell_drag(wm->pip,phase!=MOVE_UPDATE,phase==MOVE_CANCEL,x,y);
		return;
	}
	if(wm->media_scrubbing) {media_scrub(wm,phase,x,y);return;}
	if (wm->resize.divider!=GROUP_DIVIDER_NONE) {group_resize_update(wm,phase,x,y);return;}
	if (wm->resize.view) {resize_update(wm,phase,x,y);return;}
	if(wm->pin.grabbed_id) {pin_grab(wm,phase,x,y);return;}
	if(wm->tab_grab.tab) {tab_drag_update(wm,phase,x,y);return;}
	if(wm->group_grab.source) {group_drag_update(wm,phase,x,y);return;}
	if (phase!=MOVE_UPDATE) {
		if(wm->drag && wm->output) wlr_output_schedule_frame(wm->output);
		wm->drag = NULL;
		return;
	}
	struct xdg_view *view = wm->drag;
	if (view == NULL || !node_view(wm) || !view_floats(view) || view_maximized(view)) {
		return;
	}
	struct rect r = wm->drag_rect;
	int dx = (int)x - wm->drag_x, dy = (int)y - wm->drag_y;
	if (wm->drag_resize) {
		int width = wm->parent_window.width;
		int height = wm->parent_window.height;
		r.width = clamp_int(r.width + dx, 180, width - r.x);
		r.height = clamp_int(r.height + dy, 100, height - r.y);
	} else {
		r.x += dx;
		r.y += dy;
	}
	view->floating=r;
	place_view(view);
}

static void map_pointer_destroy(struct wl_client *client, struct wl_resource *resource) {
	(void)client; wl_resource_destroy(resource);
}

static void display_query(struct wl_client *,struct wl_resource *);
static void display_apply(struct wl_client *,struct wl_resource *,int32_t,int32_t,int32_t,int32_t);

static bool authenticated_panel(struct nested *wm, struct wl_resource *resource) {
	if (!resource || resource != wm->map_pointer || wm->screenshot.panel_pid <= 0) return false;
	pid_t pid;
	uid_t uid;
	gid_t gid;
	wl_client_get_credentials(wl_resource_get_client(resource), &pid, &uid, &gid);
	return pid == wm->screenshot.panel_pid && uid == getuid();
}

static bool screenshot_allowed(struct nested *wm, struct wl_resource *resource) {
	return resource == wm->screenshot.resource && authenticated_panel(wm, resource);
}

static void screenshot_reset(struct nested *wm) {
	wm->screenshot.opening = false;
	wm->screenshot.pending = false;
	wm->screenshot.window = 0;
	wm->screenshot.target_count = 0;
	if (wm->screenshot.active) {
		wm->screenshot.active = false;
		wlr_scene_node_place_below(&wm->shell_tree->node, &wm->node_strip_tree->node);
		nested_seat_screenshot_modal(wm->seat, NULL);
	}
}

static void screenshot_problem(struct nested *wm, const char *message, bool terminal) {
	bool busy = wm->screenshot.opening || wm->screenshot.pending || wm->screenshot.active;
	if (busy && screenshot_allowed(wm, wm->screenshot.resource))
		mothership_map_pointer_v1_send_screenshot_problem(wm->screenshot.resource, message, terminal);
	if (terminal) screenshot_reset(wm);
}

static void screenshot_abort(void *data) {
	struct nested *wm = data;
	screenshot_problem(wm, "The session lost keyboard focus.", true);
}

static bool screenshot_key(void *data) {
	struct nested *wm = data;
	if (!screenshot_allowed(wm, wm->screenshot.resource) || !wm->panel ||
			!wm->panel->layer->surface->mapped || !wm->output || !wm->output->enabled)
		return false;
	if (!wm->screenshot.opening && !wm->screenshot.pending && !wm->screenshot.active) {
		wm->screenshot.opening = true;
		mothership_map_pointer_v1_send_screenshot_open(wm->screenshot.resource);
	}
	return true;
}

static void screenshot_auth_result(struct nested *wm) {
	struct wl_resource *resource = wm->screenshot.resource;
	if (resource)
		mothership_map_pointer_v1_send_screenshot_available(resource, screenshot_allowed(wm, resource));
	// A newly authenticated Panel learns the focused window at once.
	wm->media_focus_sent=UINT64_MAX;
	window_units_forget(wm);
	wm->media_focus_deck=-1;
	send_focused_window(wm);
}

static void screenshot_pid_cleanup(struct nested *wm) {
	if (wm->screenshot.pid_source) {
		wl_event_source_remove(wm->screenshot.pid_source);
		wm->screenshot.pid_source = NULL;
	}
	if (wm->screenshot.pid_fd >= 0) {
		close(wm->screenshot.pid_fd);
		wm->screenshot.pid_fd = -1;
	}
}

// The launcher keeps this pipe open and sends a new line when it replaces
// the Panel. Only the latest Panel passes authenticated_panel.
static int screenshot_read_pid(int fd, uint32_t mask, void *data) {
	(void)mask;
	struct nested *wm = data;
	char value[64];
	ssize_t n;
	do n = read(fd, value, sizeof(value)); while (n < 0 && errno == EINTR);
	if (n < 0 && errno == EAGAIN) return 0;
	if (n > 0) {
		pid_t pid = panel_identity_feed(&wm->screenshot.identity, value, (size_t)n);
		if (pid > 0) {
			wm->screenshot.panel_pid = pid;
			screenshot_auth_result(wm);
		}
		if (wm->screenshot.identity.input_method_changed) {
			wm->screenshot.identity.input_method_changed = false;
			input_method_relay_authorize(wm->input_method, wm->screenshot.identity.input_method);
		}
		if (wm->screenshot.identity.capture_changed) {
			wm->screenshot.identity.capture_changed = false;
			screencast_authorize(wm->screencast, wm->screenshot.identity.capture);
		}
		return 0;
	}
	// The launcher closed the pipe; keep the last Panel it named.
	screenshot_pid_cleanup(wm);
	screenshot_auth_result(wm);
	return 0;
}

static void screenshot_watch_pid(struct nested *wm, struct wl_event_loop *loop) {
	const char *value = getenv("MOTHERSHIP_SCREENSHOT_PANEL_FD");
	if (!value || !*value) return;
	char *end;
	long fd = strtol(value, &end, 10);
	if (*end || fd < 3 || fd > INT_MAX) return;
	wm->screenshot.pid_fd = fd;
	int flags = fcntl(fd, F_GETFL);
	if (flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) >= 0) {
		wm->screenshot.pid_source = wl_event_loop_add_fd(loop, fd,
			WL_EVENT_READABLE, screenshot_read_pid, wm);
	}
	if (!wm->screenshot.pid_source) screenshot_pid_cleanup(wm);
}

// Fcitx may bind its globals before the launcher's line is read.
static void input_method_refresh(void *data) {
	struct nested *wm = data;
	if (wm->screenshot.pid_source) screenshot_read_pid(wm->screenshot.pid_fd, 0, wm);
}

// A focused app window's or the Panel's surface origin in layout px. Live
// windows are never scaled, so the caret maps one to one.
static bool input_method_place_surface(void *data, struct wlr_surface *surface,
		int *x, int *y, struct wlr_box *output) {
	struct nested *wm = data;
	if (!wm->output || wm->cleaning) return false;
	*output = (struct wlr_box){0, 0, wm->parent_window.width, wm->parent_window.height};
	struct wlr_xdg_surface *xdg = wlr_xdg_surface_try_from_wlr_surface(surface);
	if (xdg && xdg->role == WLR_XDG_SURFACE_ROLE_TOPLEVEL && xdg->data) {
		// The popup tree starts at the window geometry.
		struct wlr_scene_tree *popups = xdg->data;
		if (!wlr_scene_node_coords(&popups->node, x, y)) return false;
		*x -= xdg->geometry.x;
		*y -= xdg->geometry.y;
		return true;
	}
	if (wm->panel && wm->panel->layer->surface == surface)
		return wlr_scene_node_coords(&wm->panel->scene->tree->node, x, y);
	return false;
}

static void screenshot_auth(struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	struct nested *wm = wl_resource_get_user_data(resource);
	if (resource != wm->map_pointer) {
		mothership_map_pointer_v1_send_screenshot_available(resource, 0);
		return;
	}
	wm->screenshot.resource = resource;
	// A replacement Panel may ask before its PID line has been read.
	if (!wm->screenshot.pid_source || screenshot_allowed(wm, resource)) screenshot_auth_result(wm);
}

static void screenshot_begin(struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	struct nested *wm = wl_resource_get_user_data(resource);
	if (!screenshot_allowed(wm, resource) || wm->screenshot.pending || wm->screenshot.active) return;
	nested_seat_cancel_node_switch(wm->seat);
	wm->screenshot.opening = false;
	wm->screenshot.pending = true;
	if (!wm->panel || !wm->panel->layer->surface->mapped || !wm->output || !wm->output->enabled ||
			(wm->hw_session && !wm->hw_session->active)) {
		screenshot_problem(wm, "The display is unavailable.", true);
		return;
	}
	wlr_output_schedule_frame(wm->output);
}

static void screenshot_cancel(struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	struct nested *wm = wl_resource_get_user_data(resource);
	if (screenshot_allowed(wm, resource)) screenshot_reset(wm);
}

static bool screenshot_has_target(struct nested *wm, uint64_t id) {
	if (!id) return false;
	for (size_t i = 0; i < wm->screenshot.target_count; ++i)
		if (wm->screenshot.targets[i] == id) return true;
	return false;
}

static void screenshot_window(struct wl_client *client, struct wl_resource *resource, uint32_t hi, uint32_t lo) {
	(void)client;
	struct nested *wm = wl_resource_get_user_data(resource);
	if (!screenshot_allowed(wm, resource) || !wm->screenshot.active || !wm->output || wm->screenshot.window) return;
	uint64_t id = ((uint64_t)hi << 32) | lo;
	if (!screenshot_has_target(wm, id)) {
		screenshot_problem(wm, "The selected window is unavailable.", false);
		return;
	}
	wm->screenshot.window = id;
	wlr_output_schedule_frame(wm->output);
}

static void screenshot_send_targets(struct nested *wm) {
	struct wlr_box output = {0, 0, wm->parent_window.width, wm->parent_window.height};
	struct wlr_scene_node *node;
	wl_list_for_each(node, &wm->app_tree->children, link) {
		struct xdg_view *view = NULL;
		for (int i = 0; i < NODE_WINDOWS; ++i) {
			if (wm->slots[i] && node == &wm->slots[i]->frame->node) {
				view = wm->slots[i];
				break;
			}
		}
		struct wlr_box box, visible;
		if (!view || !view->mapped || view->minimized || !screenshot_window_bounds(node, &box) ||
				!wlr_box_intersection(&visible, &box, &output)) continue;
		wm->screenshot.targets[wm->screenshot.target_count++] = view->id;
		const char *title = view->toplevel->title;
		if (!title || !*title) title = view->toplevel->app_id;
		mothership_map_pointer_v1_send_screenshot_target(wm->screenshot.resource, view->id >> 32, view->id,
			visible.x, visible.y, visible.width, visible.height, title && *title ? title : "Window");
	}
}

static void screenshot_remove_target(struct nested *wm, uint64_t id) {
	if (wm->cleaning || !wm->screenshot.active || !screenshot_allowed(wm, wm->screenshot.resource)) return;
	for (size_t i = 0; i < wm->screenshot.target_count; ++i) {
		if (wm->screenshot.targets[i] != id) continue;
		wm->screenshot.targets[i] = 0;
		mothership_map_pointer_v1_send_screenshot_target(wm->screenshot.resource, id >> 32, id,
			0, 0, 0, 0, "");
		return;
	}
}

static bool screenshot_frame(struct nested *wm, const struct wlr_scene_output_state_options *options) {
	// Use the same composition, damage and sync path as ordinary frames.
	if (!screenshot_allowed(wm, wm->screenshot.resource) || !wm->panel ||
			!wm->panel->layer->surface->mapped || wm->output->transform != WL_OUTPUT_TRANSFORM_NORMAL ||
			!screenshot_buffer_ready(&wm->scene->tree.node)) {
		screenshot_problem(wm, "The display frame is unavailable. Try again.", true);
		return false;
	}
	struct wlr_output *output = wm->output;
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_lock_attach_render(output, true);
	wlr_damage_ring_add_whole(&wm->scene_output->damage_ring);
	bool cursor_enabled = wm->cursor && wm->cursor->enabled;
	// A hardware cursor is separate; suppress the software cursor from the
	// sampled composition and repaint the cursor normally on the next frame.
	if (wm->cursor) wm->cursor->enabled = false;
	bool built = wlr_scene_output_build_state(wm->scene_output, &state, options);
	if (wm->cursor) wm->cursor->enabled = cursor_enabled;
	wlr_output_lock_attach_render(output, false);
	bool committed = built && state.buffer && wlr_output_commit_state(output, &state);
	struct screenshot_pixels pixels;
	bool captured = committed && screenshot_read_buffer(output->renderer, state.buffer, &pixels);
	wlr_output_state_finish(&state);
	if (cursor_enabled || !committed) {
		wlr_damage_ring_add_whole(&wm->scene_output->damage_ring);
		wlr_output_schedule_frame(output);
	}
	if (!captured) {
		screenshot_problem(wm, "The display frame could not be captured.", true);
		return committed;
	}

	wm->screenshot.pending = false;
	wm->screenshot.active = true;
	screenshot_send_targets(wm);
	mothership_map_pointer_v1_send_screenshot_frame(wm->screenshot.resource, pixels.fd,
		pixels.width, pixels.height, pixels.stride, wm->parent_window.width, wm->parent_window.height);
	close(pixels.fd);
	wlr_scene_node_raise_to_top(&wm->shell_tree->node);
	nested_seat_screenshot_modal(wm->seat, wm->panel->layer->surface);
	return true;
}

static void screenshot_window_frame(struct nested *wm) {
	uint64_t id = wm->screenshot.window;
	wm->screenshot.window = 0;
	if (!screenshot_allowed(wm, wm->screenshot.resource) || !wm->screenshot.active) return;
	struct xdg_view *view = find_view(wm, id);
	struct wlr_box box;
	if (!screenshot_has_target(wm, id) || !view || !view->mapped || view->minimized || !view->frame ||
			!screenshot_window_bounds(&view->frame->node, &box)) {
		screenshot_remove_target(wm, id);
		screenshot_problem(wm, "The selected window is unavailable.", false);
		return;
	}
	struct screenshot_pixels pixels;
	if (!screenshot_render_window(wm->output, &view->frame->node, &box,
			wl_display_get_event_loop(wm->server), &pixels)) {
		screenshot_problem(wm, "The selected window could not be captured. Try again.", false);
		return;
	}
	mothership_map_pointer_v1_send_screenshot_image(wm->screenshot.resource, pixels.fd,
		pixels.width, pixels.height, pixels.stride);
	close(pixels.fd);
}

static void update_dock_gap(struct nested *,int,bool);
static void update_preview_height(struct nested *,int);

static void map_pointer_watch(struct wl_client *client, struct wl_resource *resource, struct wl_resource *surface) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if (!wm->map_pointer && wm->panel && wm->panel->layer->surface->resource==surface) {
		wm->map_pointer=resource;
		if(wl_resource_get_version(resource)<MOTHERSHIP_MAP_POINTER_V1_DOCK_GAP_SINCE_VERSION)
			update_dock_gap(wm,SHELL_DOCK_GAP_DEFAULT,false);
		// An older Panel paints only the base rail.
		if(wl_resource_get_version(resource)<MOTHERSHIP_MAP_POINTER_V1_SET_PREVIEW_HEIGHT_SINCE_VERSION)
			update_preview_height(wm,SHELL_PREVIEW_HEIGHT_DEFAULT);
		wm->icon_round++;
		if(wm->output) wlr_output_schedule_frame(wm->output);
		pin_replay(wm);
		attention_replay(wm);
		pip_home_event(wm);
		wm->media_focus_sent=UINT64_MAX;
		window_units_forget(wm);
		wm->media_focus_deck=-1;
		send_focused_window(wm);
		if(wm->focused) place_view(wm->focused);
		wm->last_window_count=wm->last_window_overflow=-1;
		notify_window_count(wm);
		if(wl_resource_get_version(resource)>=MOTHERSHIP_MAP_POINTER_V1_DISPLAY_AVAILABLE_SINCE_VERSION)
			mothership_map_pointer_v1_send_display_available(resource,wm->native_output && wm->output);
		night_watch_send_available(wm);
		screencast_replay(wm->screencast);
		if(wl_resource_get_version(resource)>=MOTHERSHIP_MAP_POINTER_V1_SCENE_GLASS_AVAILABLE_SINCE_VERSION) {
			unsigned slots=0;
			for(unsigned i=0;i<SCENE_GLASS_COUNT;i++)
				if(wm->scene_glass[i].glass) slots|=1u<<i;
			mothership_map_pointer_v1_send_scene_glass_available(resource,slots);
		}
	}
}

static void map_pointer_set_zoom(struct wl_client *client,struct wl_resource *resource,uint32_t enabled,uint32_t margin) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if (wm->map_pointer!=resource || margin>96) return;
	if (!enabled) {
		nested_seat_cancel_map_pointer(wm->seat);
		pin_reset_layout(wm);
	}
	wm->fleet_input_enabled=enabled!=0;
	wm->fleet_margin=(int)margin;
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

static bool map_target(struct nested *wm,struct wlr_surface *panel,bool contact) {
	return wm->fleet_input_enabled && home_fleet(wm) && wm->map_pointer &&
		wm->panel && (!wm->panel->wants_keyboard || (contact && wm->comms_map)) &&
		panel==wm->panel->layer->surface && wm->map_hud && wm->map_hud->layer->surface->mapped;
}

static bool map_contact(void *data,struct wlr_surface *panel,double x,double y,uint32_t phase) {
	struct nested *wm=data;
	if (phase!=MOTHERSHIP_MAP_POINTER_V1_CONTACT_PHASE_CANCEL) {
		struct nested_hit hit=hit_view(wm,x,y);
		if(!map_target(wm,panel,true) || !map_frame_contains(wm->parent_window.width,
			wm->parent_window.height,wm->fleet_margin,wm->dock_gap,x,y) || hit.pin || hit.pip) return false;
	}
	if (!wm->map_pointer) return false;
	uint32_t version=wl_resource_get_version(wm->map_pointer);
	if (version>=MOTHERSHIP_MAP_POINTER_V1_CONTACT_SINCE_VERSION) {
		if (phase!=NESTED_MAP_LEGACY_CLICK)
			mothership_map_pointer_v1_send_contact(wm->map_pointer,phase,wl_fixed_from_double(x),wl_fixed_from_double(y));
	} else if (version>=MOTHERSHIP_MAP_POINTER_V1_CLICK_SINCE_VERSION) {
		if (phase==NESTED_MAP_LEGACY_CLICK)
			mothership_map_pointer_v1_send_click(wm->map_pointer,wl_fixed_from_double(x),wl_fixed_from_double(y));
	} else return false;
	return true;
}

static void map_aim(struct nested *wm,bool inside,double x,double y) {
	if(!wm->map_pointer || !wm->map_aim_enabled) return;
	struct wlr_surface *panel=inside?nested_seat_map_position(wm->seat,&x,&y):NULL;
	bool valid=inside && map_target(wm,panel,false) &&
		map_arcade_contains(wm->parent_window.width,wm->parent_window.height,wm->fleet_margin,wm->dock_gap,x,y) &&
		!hit_view(wm,x,y).surface;
	if(valid==wm->map_aim_valid && (!valid || (wm->map_aim_x==x && wm->map_aim_y==y))) return;
	wm->map_aim_valid=valid;wm->map_aim_x=x;wm->map_aim_y=y;
	mothership_map_pointer_v1_send_aim(wm->map_pointer,valid,wl_fixed_from_double(x),wl_fixed_from_double(y));
}

static bool map_weapon(void *data,uint32_t weapon,bool pressed) {
	struct nested *wm=data;
	if(!wm->map_pointer || !wm->map_aim_enabled ||
	   wl_resource_get_version(wm->map_pointer)<MOTHERSHIP_MAP_POINTER_V1_WEAPON_BUTTON_SINCE_VERSION)
		return false;
	if(pressed) {
		// Recheck real bounds and owner on the button, not a stale move
		// sample (for example immediately after a resize).
		map_aim(wm,true,0,0);
		if(!wm->map_aim_valid)return false;
	}
	mothership_map_pointer_v1_send_weapon_button(wm->map_pointer,weapon,pressed);
	return true;
}

static void map_pointer_set_aim(struct wl_client *client,struct wl_resource *resource,uint32_t enabled) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer!=resource) return;
	wm->map_aim_enabled=enabled!=0;
	wm->map_aim_valid=false;
	if(enabled) pin_hide_tiles(wm);
	if(enabled) map_aim(wm,true,0,0);
}

static void map_pointer_set_video_frost(struct wl_client *client,struct wl_resource *resource,uint32_t enabled,uint32_t margin) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if (wm->map_pointer!=resource || margin>96) return;
	if (wm->video_frost_requested==(enabled!=0) && wm->video_frost_margin==(int)margin) return;
	wm->video_frost_requested=enabled!=0;wm->video_frost_margin=(int)margin;
	if (wm->output) wlr_output_schedule_frame(wm->output);
}

static void map_pointer_set_video_frost_tray(struct wl_client *client,struct wl_resource *resource,int32_t corner) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer!=resource || corner<MAP_TRAY_HIDDEN || corner>MAP_TRAY_BOTTOM_LEFT ||
			wm->video_frost_tray==corner) return;
	wm->video_frost_tray=corner;
	if(wm->output && wm->video_frost_requested) wlr_output_schedule_frame(wm->output);
}

static void strip_focus_view(struct nested *wm,struct xdg_view *v);
static bool request_view_minimize(struct xdg_view *,bool);
static void map_pointer_set_node_strip(struct wl_client *client,struct wl_resource *resource,
		int32_t x,int32_t y,int32_t w,int32_t h,uint32_t motion) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer!=resource) return;
	wm->strip_motion=motion!=0;
	if(w<=0 || h<18 || h>shell_preview_lane(SHELL_PREVIEW_HEIGHT_MAX) || x<0 || y<0 ||
			w>wm->parent_window.width-x || h>wm->parent_window.height-y) {
		wm->node_strip=(struct wlr_box){0};
		strip_clear(wm);
	} else {
		wm->node_strip=(struct wlr_box){x,y,w,h};
	}
	if(!wm->strip_motion) {
		maximize_finish(wm);
		flow_reorder_finish(wm);
	}
	if(wm->output)wlr_output_schedule_frame(wm->output);
}
static void map_pointer_set_view_motion(struct wl_client *client,struct wl_resource *resource,uint32_t enabled) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer!=resource) return;
	wm->node_motion.enabled=enabled!=0;
	if(!enabled) node_motion_settle(wm);
}
static void node_motion_anchor(struct nested *,bool home,struct node_ship,int order);
static void map_pointer_set_view_anchor(struct wl_client *client,struct wl_resource *resource,
		uint32_t home,wl_fixed_t x,wl_fixed_t y,wl_fixed_t radius,uint32_t order) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer!=resource || order>NODE_ORDER_MAX) return;
	struct node_ship ship={wl_fixed_to_double(x),wl_fixed_to_double(y),wl_fixed_to_double(radius)};
	const double w=wm->parent_window.width,h=wm->parent_window.height;
	// A ship outside the output has no visible place to open from.
	if(ship.radius<0 || ship.radius>fmin(w,h) || ship.x<0 || ship.y<0 || ship.x>w || ship.y>h)
		ship=(struct node_ship){0};
	node_motion_anchor(wm,home!=0,ship,(int)order);
}
static void map_pointer_strip_hover(struct wl_client *client,struct wl_resource *resource,wl_fixed_t x) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer!=resource || wm->picker_count || wm->picker_keyboard) return;
	double px=wl_fixed_to_double(x);
	struct xdg_view *v=strip_has_group(wm) || wm->reorder.active?
		strip_hit(wm,px,wm->strip_cursor_y):strip_at(wm,px);
	uint64_t id=v?v->id:0;
	if(id!=wm->strip_hover_done) wm->strip_hover_done=0;
	if(id==wm->strip_hover) return;
	wm->strip_hover=id;
	if(wm->output)wlr_output_schedule_frame(wm->output);
}
static void map_pointer_strip_focus(struct wl_client *client,struct wl_resource *resource,wl_fixed_t x) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer==resource) {
		if(wm->picker_keyboard || !node_strip_active(wm)) return;
		// The panel reports the saved click X. A newer pointer Y can belong
		// to a different surface by the time this request arrives.
		struct xdg_view *v=strip_hit(wm,wl_fixed_to_double(x),NAN);
		if(v) wm->strip_hover_done=v->id;
		// Clicking an already selected thumbnail preserves a manual Flow pan.
		if(v && v!=wm->focused) strip_focus_view(wm,v);
	}
}

static void map_pointer_window_picker(struct wl_client *,struct wl_resource *);
static void map_pointer_window_pick(struct wl_client *,struct wl_resource *,uint32_t,uint32_t,uint32_t);

static void map_pointer_window_preview(struct wl_client *client,struct wl_resource *resource,
		uint32_t serial,uint32_t hi,uint32_t lo,int32_t x,int32_t y,int32_t w,int32_t h) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(resource!=wm->map_pointer || serial!=wm->picker_serial || !picker_scope(wm) ||
		x<0 || y<0 || w<1 || h<1 || w>wm->parent_window.width-x || h>wm->parent_window.height-y)
		return;
	uint64_t id=((uint64_t)hi<<32)|lo;
	for(int i=0;i<wm->picker_count;i++) if(wm->picker_ids[i]==id) {
		struct wlr_box box={x,y,w,h};
		struct wlr_box old=wm->picker_tiles[i];
		if(old.x!=box.x || old.y!=box.y || old.width!=box.width || old.height!=box.height) {
			wm->picker_tiles[i]=box;
			wlr_output_schedule_frame(wm->output);
		}
		return;
	}
}

static void map_pointer_set_picker_scale(struct wl_client *client,struct wl_resource *resource,uint32_t percent) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(resource!=wm->map_pointer || percent<100 || percent>300 || wm->picker_scale==(int)percent) return;
	wm->picker_scale=percent;
	if(wm->picker_keyboard) wlr_output_schedule_frame(wm->output);
}

// Older Panels still send a hover zoom. Cards no longer change size.
static void map_pointer_set_strip_hover_scale(struct wl_client *client,struct wl_resource *resource,uint32_t percent) {
	(void)client;(void)resource;(void)percent;
}

static void map_pointer_highlight_redraw(struct wl_client *client,struct wl_resource *resource,uint32_t enabled) {
	// Retired request: keep the wire opcode compatible with older panels.
	(void)client;(void)resource;(void)enabled;
}

// The Node work area follows the dock's painted top.
static void dock_top_changed(struct nested *wm) {
	if(is_flow(wm)) {
		arrange_flow(wm,NULL);
		present_flow(wm);
	} else if(is_stage(wm)) present_stage(wm);
	else if(wm->layout==STACK)
		for(int i=0;i<wm->visible_count;i++) place_view(wm->slots[i]);
}

static void update_preview_height(struct nested *wm,int height) {
	if(wm->preview_height==height) return;
	const int rise=node_dock_rise(wm);
	flow_reorder_finish(wm);
	wm->preview_height=height;
	wm->strip_offset=fmin(wm->strip_offset,strip_limit(wm));
	if(rise!=node_dock_rise(wm)) dock_top_changed(wm);
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

static void map_pointer_set_preview_height(struct wl_client *client,struct wl_resource *resource,uint32_t height) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(resource!=wm->map_pointer || height<SHELL_PREVIEW_HEIGHT_MIN || height>SHELL_PREVIEW_HEIGHT_MAX) return;
	update_preview_height(wm,(int)height);
}

static void update_dock_gap(struct nested *wm,int gap,bool control) {
	bool changed=wm->dock_gap!=gap || wm->dock_gap_control!=control;
	wm->dock_gap=gap;
	wm->dock_gap_control=control;
	wm->sent_dock_gap=-1;
	if(changed) dock_top_changed(wm);
	send_dock_gap(wm);
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

static void map_pointer_set_dock_gap(struct wl_client *client,struct wl_resource *resource,uint32_t gap) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(authenticated_panel(wm,resource) && gap<=SHELL_DOCK_GAP_MAX)
		update_dock_gap(wm,(int)gap,true);
}

static bool reload_cursor(struct nested *wm,int size);

static void map_pointer_cursor_size(struct wl_client *client,struct wl_resource *resource,uint32_t size) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer==resource && size>=16 && size<=64 && !reload_cursor(wm,(int)size))
		fputs("mothership-wm: could not load the selected cursor size\n",stderr);
}

static void map_pointer_scene_glass(struct wl_client *client,struct wl_resource *resource,
		uint32_t slot,int32_t x,int32_t y,int32_t w,int32_t h,uint32_t opacity) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer!=resource || slot>=SCENE_GLASS_COUNT ||
			!wm->scene_glass[slot].glass || !wm->output) return;
	if(opacity>1000 || x<0 || y<0 || w<24 || h<24 ||
			(int64_t)x+w>wm->parent_window.width || (int64_t)y+h>wm->parent_window.height)
		opacity=0;
	struct wlr_box box=opacity?(struct wlr_box){x,y,w,h}:(struct wlr_box){0};
	if(wm->scene_glass[slot].alpha==opacity && wlr_box_equal(&wm->scene_glass[slot].box,&box)) return;
	wm->scene_glass[slot].box=box;
	wm->scene_glass[slot].alpha=opacity;
	wlr_output_schedule_frame(wm->output);
}

static void map_pointer_group_query(struct wl_client *,struct wl_resource *,wl_fixed_t,wl_fixed_t);
static void map_pointer_window_list(struct wl_client *,struct wl_resource *,uint32_t);
static void map_pointer_layout_query(struct wl_client *,struct wl_resource *,uint32_t);
static void map_pointer_set_window_size(struct wl_client *,struct wl_resource *,uint32_t,uint32_t,uint32_t,uint32_t);
static void map_pointer_set_pin_layout(struct wl_client *,struct wl_resource *,struct wl_array *);
static void map_pointer_set_home_preview(struct wl_client *,struct wl_resource *,uint32_t,uint32_t,int32_t,int32_t,int32_t,int32_t);
static void map_pointer_close_home_window(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!authenticated_panel(wm,resource) || !wm->panel ||
			!map_target(wm,wm->panel->layer->surface,false)) return;
	uint64_t id=((uint64_t)hi<<32)|lo;
	struct xdg_view *view=id?find_view(wm,id):NULL;
	if(!view || !view->mapped || !view->catalogued || view->assigned || view->dialog) return;
	wm->home_close_id=id;
	request_window_close(view);
}

static void map_pointer_card_menu(struct wl_client *,struct wl_resource *,uint32_t,uint32_t);
static void map_pointer_close_node_window(struct wl_client *,struct wl_resource *,uint32_t,uint32_t);
static void map_pointer_set_window_pin(struct wl_client *,struct wl_resource *,uint32_t,uint32_t,uint32_t);
static void map_pointer_mark_window_attention(struct wl_client *,struct wl_resource *,uint32_t,uint32_t);
static void map_pointer_set_attention_quiet(struct wl_client *,struct wl_resource *,uint32_t);
static void map_pointer_window_action(struct wl_client *,struct wl_resource *,uint32_t,uint32_t,uint32_t,uint32_t);

static void map_pointer_group_action(struct wl_client *,struct wl_resource *,
	uint32_t,uint32_t,uint32_t,int32_t,int32_t,int32_t);
static void set_pip_home_cover(struct wl_client *client,struct wl_resource *res,uint32_t covered) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(res);
	if(wm->map_pointer!=res || wm->pip_home_covered==(covered!=0)) return;
	wm->pip_home_covered=covered!=0;
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

static void map_pointer_set_comms_map(struct wl_client *client,struct wl_resource *resource,uint32_t enabled) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!authenticated_panel(wm,resource) || wm->comms_map==(enabled!=0)) return;
	wm->comms_map=enabled!=0;
	nested_seat_cancel_map_pointer(wm->seat);
}

extern char *wmSetShellTheme(char *);

static void map_pointer_set_shell_theme(struct wl_client *client,struct wl_resource *resource,
		uint32_t serial,const char *selection) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!serial) return;
	if(!authenticated_panel(wm,resource) || !home_fleet(wm) || wm->node_motion.active) {
		mothership_map_pointer_v1_send_shell_theme_result(resource,serial,"Theme switching is available on Home.");
		return;
	}
	char *error=wmSetShellTheme((char *)selection);
	if(!error) {
		const float well[4]=SHELL_RGBA_F(shell.well,1);
		const float edge[4]=SHELL_RGBA_F(shell.member_edge,1);
		const float focus[4]=SHELL_RGBA_F(shell.focus,1);
		wlr_scene_rect_set_color(wm->background,well);
		for(int i=0;i<NODE_WINDOWS;i++) {
			wlr_scene_rect_set_color(wm->preview[i].background,well);
			wlr_scene_rect_set_color(wm->preview[i].placeholder,edge);
			for(int j=0;j<4;j++) wlr_scene_rect_set_color(wm->group_tray_ring[i][j],edge);
			for(int j=0;j<4;j++) wlr_scene_rect_set_color(wm->preview[i].pin_mark[j],focus);
		}
		if(wm->output) wlr_output_schedule_frame(wm->output);
	}
	mothership_map_pointer_v1_send_shell_theme_result(resource,serial,error?error:"");
	free(error);
}

static void map_pointer_float_rules_begin(struct wl_client *,struct wl_resource *);
static void map_pointer_float_rule(struct wl_client *,struct wl_resource *,const char *,uint32_t,const char *);
static void map_pointer_float_rules_commit(struct wl_client *,struct wl_resource *);
static void map_pointer_window_rule_pick(struct wl_client *,struct wl_resource *,uint32_t);
static void map_pointer_window_rule_pick_cancel(struct wl_client *,struct wl_resource *);
static void rule_pick_finish(struct nested *,uint32_t,struct xdg_view *);

// Media decks (window-frame.md#media-deck). The Panel owns the players and
// sends each window's deck; the compositor draws it and reports presses.
static bool media_events(struct nested *wm) {
	return wm->map_pointer && authenticated_panel(wm,wm->map_pointer) &&
		wl_resource_get_version(wm->map_pointer)>=MOTHERSHIP_MAP_POINTER_V1_FOCUSED_WINDOW_SINCE_VERSION;
}

static void send_focused_window(struct nested *wm) {
	if(!media_events(wm)) return;
	struct xdg_view *v=wm->focused;
	const uint64_t id=v && v->mapped?v->id:0;
	const int deck=v && v->media.shown && v->chrome && v->slot>=0 && !v->minimized &&
		node_view(wm) && view_has_frame(wm);
	if(id==wm->media_focus_sent && deck==wm->media_focus_deck) return;
	wm->media_focus_sent=id;
	wm->media_focus_deck=deck;
	mothership_map_pointer_v1_send_focused_window(wm->map_pointer,id>>32,(uint32_t)id,deck);
}

static int media_tick(void *data) {
	struct nested *wm=data;
	bool playing=false;
	struct xdg_view *v;
	wl_list_for_each(v,&wm->views,link) {
		if(v->media.lent && window_chrome_now_ms()-v->media.lent>=900) {
			// The Panel kept the player elsewhere.
			media_forget(v);
			media_place(v,true,false);
		}
		if(!v->chrome || !v->media.shown ||
				v->media.state!=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_PLAYING) continue;
		window_chrome_media_tick(v->chrome);
		playing=true;
	}
	if(playing) wl_event_source_timer_update(wm->media_timer,1000);
	return 0;
}

static void media_clock(struct nested *wm) {
	if(!wm->media_timer)
		wm->media_timer=wl_event_loop_add_timer(wl_display_get_event_loop(wm->server),media_tick,wm);
	if(wm->media_timer) wl_event_source_timer_update(wm->media_timer,1000);
}

static void media_text(char **slot,const char *value) {
	free(*slot);
	*slot=strndup(value?value:"",512);
}

static void media_forget(struct xdg_view *v) {
	v->media.state=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_NONE;
	free(v->media.art);
	v->media.art=NULL;
	v->media.art_w=v->media.art_h=0;
	v->media.art_dirty=true;
	v->media.level_count=0;
	v->media.levels_dirty=false;
	v->media.lent=0;
}

// An app has one player for all its windows, and the Panel moves it to the one
// focused last. Between tabs of one frame it moves with the switch, so the
// lower edge keeps its height and plates.
static void media_handoff(struct xdg_view *from,struct xdg_view *to) {
	const uint32_t none=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_NONE;
	struct nested *wm=from->wm;
	if(from->media.state==none || to->media.state!=none || (!to->focus_on_show && wm->focused!=from) ||
			from->toplevel->base->client->client!=to->toplevel->base->client->client) return;
	if(wm->media_aim==from->id) media_aim_at(wm,NULL,-1,false);
	const __typeof__(to->media) media=to->media;
	to->media=from->media;
	from->media=media;
	from->media.shown=false;
	from->media.art_dirty=to->media.art_dirty=to->media.levels_dirty=true;
	to->media.lent=window_chrome_now_ms();
	media_clock(wm);
}

// Only a frame on screen slides, and only for its own player: a tab switch or a
// layout change shows the resting edge at once.
enum { DECK_RISE_MS=180, DECK_SINK_MS=140, DECK_GROW_MS=160 };
static bool deck_can_slide(const struct xdg_view *v) {
	const struct nested *wm=v->wm;
	return wm->strip_motion && wm->output && v->chrome && v->mapped && v->slot>=0 && !v->minimized &&
		v->frame->node.enabled && v->frame_kind!=FRAME_NONE && !v->frozen && !v->opening.started &&
		!wm->revealing && !wm->node_motion.active && !wm->maximize.view && wm->resize.view!=v;
}

static void deck_slide_start(struct xdg_view *v,bool up) {
	v->deck.start=0;
	if(!deck_can_slide(v)) return;
	v->deck.from=v->deck.sunk;
	v->deck.up=up;
	v->deck.waits=!up;
	v->deck.start=window_chrome_now_ms();
	wlr_output_schedule_frame(v->wm->output);
}

static void deck_slides_frame(struct nested *wm,int64_t ms) {
	struct xdg_view *v;
	wl_list_for_each(v,&wm->views,link) {
		if(!v->deck.start) continue;
		if(!deck_can_slide(v)) {
			v->deck.start=0;
			place_view(v);
			continue;
		}
		const struct wlr_xdg_surface *base=v->toplevel->base;
		if(v->deck.waits && base->current.configure_serial!=base->scheduled_serial &&
				ms-v->deck.start<DECK_GROW_MS) {
			wlr_output_schedule_frame(wm->output);
			continue;
		}
		if(v->deck.waits) {v->deck.waits=false;v->deck.start=ms;}
		const double t=(double)(ms-v->deck.start)/(v->deck.up?DECK_RISE_MS:DECK_SINK_MS);
		// Gentler than the tray's ease-out, which covers 20 px in three frames.
		const double left=pow(1-fmax(0,fmin(1,t)),3);
		v->deck.sunk=(v->deck.up?0:1)*(1-left)+v->deck.from*left;
		if(t>=1) v->deck.start=0;
		else wlr_output_schedule_frame(wm->output);
		place_view(v);
	}
}

// Adding or removing the deck resizes the client once; a play state change
// only relabels the focused frame's keys. place_view sends no repeat size.
static void media_place(struct xdg_view *v,bool had,bool relabel) {
	const bool has=v->media.state!=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_NONE;
	if(had!=has) deck_slide_start(v,has);
	if(had!=has || relabel) place_view(v);
	else apply_view_media(v);
}

// A replaced or missing Panel leaves no deck behind.
static void media_clear_all(struct nested *wm) {
	struct xdg_view *v;
	wl_list_for_each(v,&wm->views,link) {
		if(v->media.state==MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_NONE && !v->media.art) continue;
		const bool had=v->media.state!=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_NONE;
		media_forget(v);
		media_place(v,had,false);
	}
	wm->media_focus_sent=UINT64_MAX;
	wm->media_focus_deck=-1;
}

static void map_pointer_set_window_media(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo,uint32_t state,uint32_t caps,const char *title,const char *artist,
		uint32_t position,uint32_t length) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!authenticated_panel(wm,resource)) return;
	struct xdg_view *v=find_view(wm,((uint64_t)hi<<32)|lo);
	if(!v) return;
	const bool had=v->media.state!=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_NONE;
	const uint32_t was=v->media.state;
	if(state>MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_PAUSED) state=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_NONE;
	if(state==MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_NONE) media_forget(v);
	v->media.lent=0;
	v->media.state=state;
	v->media.caps=caps&(WINDOW_MEDIA_CAN_TOGGLE|WINDOW_MEDIA_CAN_PREVIOUS|WINDOW_MEDIA_CAN_NEXT|WINDOW_MEDIA_CAN_SEEK|
		WINDOW_MEDIA_CAN_VOLUME);
	v->media.position=position;
	v->media.length=length;
	v->media.sampled=window_chrome_now_ms();
	media_text(&v->media.title,title);
	media_text(&v->media.artist,artist);
	media_place(v,had,wm->focused==v && was!=state);
	if(state==MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_PLAYING) media_clock(wm);
}

static void map_pointer_set_window_media_art(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo,int32_t fd,uint32_t width,uint32_t height) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	struct xdg_view *v=authenticated_panel(wm,resource)?find_view(wm,((uint64_t)hi<<32)|lo):NULL;
	unsigned char *pixels=NULL;
	if(v && width && height && width<=128 && height<=128) {
		const size_t size=(size_t)width*height*4;
		struct stat st;
		if(fstat(fd,&st)==0 && st.st_size>=(off_t)size) {
			void *map=mmap(NULL,size,PROT_READ,MAP_PRIVATE,fd,0);
			if(map!=MAP_FAILED) {
				pixels=malloc(size);
				if(pixels) memcpy(pixels,map,size);
				munmap(map,size);
			}
		}
	}
	close(fd);
	if(!v) return;
	free(v->media.art);
	v->media.art=pixels;
	v->media.art_w=pixels?(int)width:0;
	v->media.art_h=pixels?(int)height:0;
	v->media.art_dirty=true;
	apply_view_media(v);
}

static void map_pointer_set_window_icon(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo,int32_t fd,uint32_t size) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	struct xdg_view *v=authenticated_panel(wm,resource)?find_view(wm,((uint64_t)hi<<32)|lo):NULL;
	struct wlr_buffer *icon=v?window_icon_read(fd,size):NULL;
	close(fd);
	if(!v) return;
	if(v->icon.buffer) wlr_buffer_drop(v->icon.buffer);
	v->icon.buffer=icon;
	v->icon.serial=++wm->icon_serial;
	if(v->slot<0 || !wm->output) return;
	if(!v->dialog) place_view(v);
	wlr_output_schedule_frame(wm->output);
}

static void map_pointer_set_window_name(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo,const char *name) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	struct xdg_view *v=authenticated_panel(wm,resource)?find_view(wm,((uint64_t)hi<<32)|lo):NULL;
	if(!v || strlen(name)>256 || (v->app_name && strcmp(v->app_name,name)==0)) return;
	free(v->app_name);
	v->app_name=strdup(name);
	if(v->slot>=0 && wm->output && !v->dialog) place_view(v);
}

static void window_units_forget(struct nested *wm) {
	struct xdg_view *v;
	wl_list_for_each(v,&wm->views,link) v->unit_sent=UINT64_MAX;
}
// Tell the Panel which windows share a frame, so it can add up their load.
static void send_window_units(struct nested *wm) {
	if(!media_events(wm) || wl_resource_get_version(wm->map_pointer)<MOTHERSHIP_MAP_POINTER_V1_WINDOW_UNIT_SINCE_VERSION) return;
	const bool large=group_large(wm);
	struct xdg_view *v,*part;
	wl_list_for_each(v,&wm->views,link) {
		uint64_t unit=0;
		struct xdg_view *front=tab_front(v);
		if(v->mapped && (v->tab_id || (large && front->group_id))) {
			int n=0;
			wl_list_for_each(part,&wm->views,link) {
				if(!part->mapped || (part!=v && !(v->tab_id && part->tab_id==v->tab_id) &&
					!(large && front->group_id && tab_front(part)->group_id==front->group_id))) continue;
				if(!n++ || part->id<unit) unit=part->id;
			}
			if(n<2) unit=0;
		}
		if(unit==v->unit_sent) continue;
		v->unit_sent=unit;
		mothership_map_pointer_v1_send_window_unit(wm->map_pointer,v->id>>32,(uint32_t)v->id,unit>>32,(uint32_t)unit);
	}
}

static void look_load(struct window_frame *look,const struct view_load *load) {
	look->cpu=load->cpu;look->ram=load->ram;
	look->load=load->flags&MOTHERSHIP_MAP_POINTER_V1_WINDOW_FLAG_LOAD;
	look->cpu_high=load->flags&MOTHERSHIP_MAP_POINTER_V1_WINDOW_FLAG_CPU_HIGH;
	look->ram_high=load->flags&MOTHERSHIP_MAP_POINTER_V1_WINDOW_FLAG_RAM_HIGH;
	look->cpu_hot=load->flags&MOTHERSHIP_MAP_POINTER_V1_WINDOW_FLAG_CPU_HOT;
	look->ram_hot=load->flags&MOTHERSHIP_MAP_POINTER_V1_WINDOW_FLAG_RAM_HOT;
}
// What a frame's scales show. A group has one pair beside its plate; its other
// members keep only a high scale of their own. Without room for that pair and
// its switch, every member shows itself.
static void frame_load(struct xdg_view *view,struct xdg_view **group,int count,struct window_frame *look) {
	struct nested *wm=view->wm;
	const bool known=view->total.flags&MOTHERSHIP_MAP_POINTER_V1_WINDOW_FLAG_LOAD;
	look_load(look,&view->status);
	bool shared=false;
	if(count) {
		struct xdg_view *recent=view,*plate=view->group_maximized?view:group[count-1];
		for(int i=0;i<count;i++) if(recent_rank(wm,group[i])>recent_rank(wm,recent)) recent=group[i];
		if(plate!=view) {
			if(!plate->load_shared) return;
			look->load=false;
			// The shared pair shows the focused member already.
			if(recent==view && !wm->load_total) look->cpu_high=look->ram_high=false;
			return;
		}
		if(known) {
			struct window_frame pair=*look;
			look_load(&pair,wm->load_total?&view->total:&recent->status);
			pair.load_switch=wm->load_total?WINDOW_LOAD_TOTAL:WINDOW_LOAD_FOCUSED;
			if((shared=window_chrome_load_switch_fits(view->chrome,&pair))) *look=pair;
		}
	} else if(known && view->tab_id) {
		if(wm->load_total) look_load(look,&view->total);
		look->load_switch=wm->load_total?WINDOW_LOAD_TOTAL:WINDOW_LOAD_FOCUSED;
	}
	if(view->load_shared==shared) return;
	view->load_shared=shared;
	for(int i=0;i<count;i++) if(group[i]!=view) place_view(group[i]);
}
// Repaint a window's frame and the group whose scales may show its load.
static void place_shared(struct xdg_view *v) {
	struct xdg_view *group[FLOW_GROUP_MAX];
	struct nested *wm=v->wm;
	v=tab_front(v);
	const int count=group_members(wm,v,group,true);
	if(count<2) {place_view(v);return;}
	for(int i=0;i<count;i++) place_view(group[i]);
}
static void set_load_total(struct nested *wm,bool on) {
	if(wm->load_total==on) return;
	wm->load_total=on;
	for(int i=0;wm->output && i<wm->visible_count;i++)
		if(wm->slots[i] && !wm->slots[i]->minimized) place_view(wm->slots[i]);
}

static bool set_view_status(struct xdg_view *v,uint32_t cpu,uint32_t ram,uint32_t flags,const char *note) {
	if(!note) note="";
	if(v->status.cpu==cpu && v->status.ram==ram && v->status.flags==flags &&
		strcmp(v->status.note?v->status.note:"",note)==0) return false;
	free(v->status.note);
	v->status.cpu=cpu;v->status.ram=ram;v->status.flags=flags;
	v->status.note=*note?strdup(note):NULL;
	return true;
}

static void map_pointer_set_window_status(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo,uint32_t cpu,uint32_t ram,uint32_t flags,const char *note) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	struct xdg_view *v=authenticated_panel(wm,resource)?find_view(wm,((uint64_t)hi<<32)|lo):NULL;
	if(!v || strlen(note)>128) return;
	if(set_view_status(v,cpu>10?10:cpu,ram>10?10:ram,flags&127,note) && wm->output && !v->dialog)
		place_shared(v);
}
static bool set_view_total(struct xdg_view *v,uint32_t cpu,uint32_t ram,uint32_t flags) {
	if(v->total.cpu==cpu && v->total.ram==ram && v->total.flags==flags) return false;
	v->total=(struct view_load){.cpu=cpu,.ram=ram,.flags=flags};
	return true;
}
static void map_pointer_set_window_total(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo,uint32_t cpu,uint32_t ram,uint32_t flags) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	struct xdg_view *v=authenticated_panel(wm,resource)?find_view(wm,((uint64_t)hi<<32)|lo):NULL;
	// Every member gets the total, so each one repaints only itself.
	if(v && set_view_total(v,cpu>10?10:cpu,ram>10?10:ram,flags&127) && wm->output && !v->dialog && tab_front(v)==v)
		place_view(v);
}
static void map_pointer_set_frame_load_total(struct wl_client *client,struct wl_resource *resource,uint32_t enabled) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer==resource) set_load_total(wm,enabled!=0);
}

// A replaced or missing Panel leaves no stale status behind.
static void status_clear_all(struct nested *wm) {
	struct xdg_view *v;
	wl_list_for_each(v,&wm->views,link) {
		const bool total=set_view_total(v,0,0,0);
		if((set_view_status(v,0,0,0,"") || total) && wm->output && !v->dialog) place_shared(v);
	}
}

static void map_pointer_refresh_window_icons(struct wl_client *client,struct wl_resource *resource) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!authenticated_panel(wm,resource)) return;
	wm->icon_round++;
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

static void map_pointer_set_window_media_levels(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo,struct wl_array *levels) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!authenticated_panel(wm,resource)) return;
	struct xdg_view *v=find_view(wm,((uint64_t)hi<<32)|lo);
	if(!v || !v->chrome) return;
	const size_t count=levels->size<WINDOW_MEDIA_BANDS+2?levels->size:WINDOW_MEDIA_BANDS+2;
	if(count) memcpy(v->media.levels,levels->data,count);
	v->media.level_count=(int)count;
	window_chrome_media_levels(v->chrome,levels->data,(int)count);
}

static void media_action(struct nested *wm,struct xdg_view *v,struct nested_hit hit) {
	if(!media_events(wm) || v->media.state==MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_NONE) return;
	uint32_t action,position=0;
	switch(hit.chrome_action) {
	case WINDOW_CHROME_MEDIA_TOGGLE: action=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_ACTION_TOGGLE;break;
	case WINDOW_CHROME_MEDIA_PREVIOUS: action=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_ACTION_PREVIOUS;break;
	case WINDOW_CHROME_MEDIA_NEXT: action=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_ACTION_NEXT;break;
	default: {
		const double t=window_chrome_media_seek(v->chrome,hit.x);
		if(t<0) return;
		action=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_ACTION_SEEK;
		position=(uint32_t)(t*v->media.length);
		// Show the target at once; the Panel confirms with the player's position.
		v->media.position=position;
		v->media.sampled=window_chrome_now_ms();
		apply_view_media(v);
	}
	}
	mothership_map_pointer_v1_send_window_media_action(wm->map_pointer,v->id>>32,(uint32_t)v->id,action,position);
}

// Clears key lights and volume readouts once they expire.
static int media_readout_tick(void *data) {
	struct nested *wm=data;
	const long long now=window_chrome_now_ms();
	struct xdg_view *v;
	wl_list_for_each(v,&wm->views,link) if(v->chrome && v->media.shown) window_chrome_media_refresh(v->chrome);
	if(wm->media_readout_at>now) wl_event_source_timer_update(wm->media_readout,(int)(wm->media_readout_at-now)+10);
	else wm->media_readout_at=0;
	return 0;
}

static void media_readout_until(struct nested *wm,long long until) {
	if(!wm->media_readout)
		wm->media_readout=wl_event_loop_add_timer(wl_display_get_event_loop(wm->server),media_readout_tick,wm);
	if(!wm->media_readout) return;
	const long long now=window_chrome_now_ms();
	// One timer: keep the earliest pending wake, then tick on to the latest.
	if(!wm->media_readout_at || until<wm->media_readout_at || wm->media_readout_at<=now)
		wl_event_source_timer_update(wm->media_readout,(int)(until-now)+10);
	if(until>wm->media_readout_at) wm->media_readout_at=until;
}

// Moves the seek-line pointer to one deck and clears it from the last.
static void media_aim_at(struct nested *wm,struct xdg_view *v,double fraction,bool dragging) {
	struct xdg_view *old=wm->media_aim?find_view(wm,wm->media_aim):NULL;
	if(old && old!=v && old->chrome) window_chrome_media_pointer(old->chrome,-1,false);
	wm->media_aim=v && fraction>=0?v->id:0;
	if(v && v->chrome) window_chrome_media_pointer(v->chrome,fraction,dragging);
}

static void media_hover(struct nested *wm,bool inside,double x,double y) {
	if(wm->media_scrubbing || !media_events(wm)) return;
	struct xdg_view *v=NULL;
	double fraction=-1;
	if(inside && view_has_frame(wm)) {
		bool decks=false;
		for(int i=0;i<wm->visible_count && !decks;i++) decks=wm->slots[i] && wm->slots[i]->media.shown;
		if(!decks && !wm->media_aim) return;
		const struct nested_hit hit=decks?hit_view(wm,x,y):(struct nested_hit){0};
		if(hit.chrome_action==WINDOW_CHROME_MEDIA_SEEK && hit.decoration) {
			v=hit.decoration;
			fraction=window_chrome_media_seek(v->chrome,hit.x);
		}
	}
	if(!v && !wm->media_aim) return;
	media_aim_at(wm,v,fraction,false);
}

// A press on the seek line scrubs: the playhead follows the pointer and the
// release seeks once.
static void media_scrub_start(struct nested *wm,struct xdg_view *v,double x) {
	const double fraction=v->chrome?window_chrome_media_seek(v->chrome,x):-1;
	if(fraction<0 || !media_events(wm)) return;
	wm->media_scrubbing=true;
	media_aim_at(wm,v,fraction,true);
}

static void media_scrub(struct nested *wm,enum nested_move_phase phase,double x,double y) {
	struct xdg_view *v=wm->media_aim?find_view(wm,wm->media_aim):NULL;
	const double fraction=v && v->chrome?window_chrome_media_seek(v->chrome,x-v->placement.x):-1;
	if(phase==MOVE_UPDATE && fraction>=0) {media_aim_at(wm,v,fraction,true);return;}
	wm->media_scrubbing=false;
	if(phase==MOVE_DROP && fraction>=0)
		media_action(wm,v,(struct nested_hit){.chrome_action=WINDOW_CHROME_MEDIA_SEEK,.x=x-v->placement.x});
	media_aim_at(wm,NULL,-1,false);
	media_hover(wm,phase==MOVE_DROP,x,y);
}

// The wheel over a deck steps that player's volume; the Panel answers with
// the new level, shown in the time readout.
static bool media_wheel(struct nested *wm,double x,double y,unsigned axis,double delta) {
	if(axis!=WL_POINTER_AXIS_VERTICAL_SCROLL || !delta || !media_events(wm) || !view_has_frame(wm)) return false;
	const struct nested_hit hit=hit_view(wm,x,y);
	struct xdg_view *v=hit.decoration;
	if(!v || hit.pip || !v->chrome || !v->media.shown || !(v->media.caps&WINDOW_MEDIA_CAN_VOLUME) ||
			!window_chrome_media_contains(v->chrome,x-v->placement.x,y-v->placement.y)) return false;
	const long long now=window_chrome_now_ms();
	if(v->id!=wm->media_wheel_view || now-wm->media_wheel_at>500) wm->media_wheel=0;
	wm->media_wheel_view=v->id;
	wm->media_wheel+=delta;
	// One step per wheel notch (10-15 units), or per 8 units of finger scroll.
	if(fabs(wm->media_wheel)>=8) {
		const int steps=wm->media_wheel<0?1:-1;
		wm->media_wheel=0;
		wm->media_wheel_at=now;
		mothership_map_pointer_v1_send_window_media_volume(wm->map_pointer,v->id>>32,(uint32_t)v->id,steps);
	}
	return true;
}

static void map_pointer_set_window_media_volume(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo,uint32_t percent,uint32_t muted) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!authenticated_panel(wm,resource)) return;
	const uint64_t id=((uint64_t)hi<<32)|lo;
	struct xdg_view *v=find_view(wm,id);
	const long long now=window_chrome_now_ms();
	if(!v || !v->chrome || id!=wm->media_wheel_view || now-wm->media_wheel_at>2000) return;
	window_chrome_media_volume(v->chrome,percent>999?999:percent,muted!=0,now+1200);
	media_readout_until(wm,now+1200);
}

// Keyboard media keys act on the focused window's deck; without one, the
// plain keys go to the Panel's selected player and Meta chords reach the app.
static bool media_key(void *data,int key,bool chord) {
	struct nested *wm=data;
	if(!media_events(wm)) return false;
	static const struct { uint32_t action; int hit; unsigned cap; } keys[]={
		{MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_ACTION_TOGGLE,WINDOW_CHROME_MEDIA_TOGGLE,WINDOW_MEDIA_CAN_TOGGLE},
		{MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_ACTION_PREVIOUS,WINDOW_CHROME_MEDIA_PREVIOUS,WINDOW_MEDIA_CAN_PREVIOUS},
		{MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_ACTION_NEXT,WINDOW_CHROME_MEDIA_NEXT,WINDOW_MEDIA_CAN_NEXT},
	};
	if(key<1 || key>3) return false;
	struct xdg_view *v=wm->focused;
	if(v && v->chrome && v->media.shown && v->slot>=0 && view_has_frame(wm)) {
		if(!(v->media.caps&keys[key-1].cap)) return true;
		const long long until=window_chrome_now_ms()+220;
		window_chrome_media_flash(v->chrome,keys[key-1].hit,until);
		media_readout_until(wm,until);
		mothership_map_pointer_v1_send_window_media_action(wm->map_pointer,v->id>>32,(uint32_t)v->id,
			keys[key-1].action,0);
		return true;
	}
	if(chord) return false;
	mothership_map_pointer_v1_send_window_media_action(wm->map_pointer,0,0,keys[key-1].action,0);
	return true;
}

static void tabs_enable(struct nested *,bool);
static void map_pointer_set_group_by_app(struct wl_client *client,struct wl_resource *resource,uint32_t enabled) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer==resource) tabs_enable(wm,enabled!=0);
}

static const struct mothership_map_pointer_v1_interface map_pointer_requests={
	.destroy=map_pointer_destroy,
	.display_query=display_query,.display_apply=display_apply,
	.watch=map_pointer_watch,
	.set_zoom=map_pointer_set_zoom,
	.set_aim=map_pointer_set_aim,
	.set_video_frost=map_pointer_set_video_frost,
	.set_video_frost_tray=map_pointer_set_video_frost_tray,
	.set_node_strip=map_pointer_set_node_strip,
	.node_strip_hover=map_pointer_strip_hover,
	.node_strip_focus=map_pointer_strip_focus,
	.window_picker=map_pointer_window_picker,.window_pick=map_pointer_window_pick,
	.window_preview=map_pointer_window_preview,
	.set_picker_scale=map_pointer_set_picker_scale,
	.highlight_redraw=map_pointer_highlight_redraw,
	.set_cursor_size=map_pointer_cursor_size,.set_dock_gap=map_pointer_set_dock_gap,
	.set_scene_glass=map_pointer_scene_glass,
	.group_query=map_pointer_group_query,.group_action=map_pointer_group_action,
	.screenshot_auth=screenshot_auth,.screenshot_begin=screenshot_begin,
	.screenshot_cancel=screenshot_cancel,.screenshot_window=screenshot_window,
	.set_strip_hover_scale=map_pointer_set_strip_hover_scale,.set_preview_height=map_pointer_set_preview_height,
	.window_list=map_pointer_window_list,
	.set_pin_map_layout=map_pointer_set_pin_layout,.set_home_preview=map_pointer_set_home_preview,
	.close_home_window=map_pointer_close_home_window,.set_pip_home_cover=set_pip_home_cover,
	.card_menu=map_pointer_card_menu,.close_node_window=map_pointer_close_node_window,
	.set_window_pin=map_pointer_set_window_pin,
	.mark_window_attention=map_pointer_mark_window_attention,
	.set_attention_quiet=map_pointer_set_attention_quiet,
	.window_action=map_pointer_window_action,
	.set_comms_map=map_pointer_set_comms_map,
	.set_shell_theme=map_pointer_set_shell_theme,
	.set_night_watch=map_pointer_set_night_watch,
	.stop_transmit=map_pointer_stop_transmit,
	.layout_query=map_pointer_layout_query,.set_window_size=map_pointer_set_window_size,
	.float_rules_begin=map_pointer_float_rules_begin,.float_rule=map_pointer_float_rule,
	.float_rules_commit=map_pointer_float_rules_commit,
	.window_rule_pick=map_pointer_window_rule_pick,
	.window_rule_pick_cancel=map_pointer_window_rule_pick_cancel,
	.set_window_media=map_pointer_set_window_media,
	.set_window_media_art=map_pointer_set_window_media_art,
	.set_window_media_levels=map_pointer_set_window_media_levels,
	.set_window_media_volume=map_pointer_set_window_media_volume,
	.set_window_icon=map_pointer_set_window_icon,
	.refresh_window_icons=map_pointer_refresh_window_icons,
	.set_window_name=map_pointer_set_window_name,
	.set_window_status=map_pointer_set_window_status,
	.set_group_by_app=map_pointer_set_group_by_app,
	.set_window_total=map_pointer_set_window_total,
	.set_frame_load_total=map_pointer_set_frame_load_total,
	.set_view_motion=map_pointer_set_view_motion,.set_view_anchor=map_pointer_set_view_anchor,
};

// Reset the Panel-only state the map pointer carried. A replacement Panel
// gets pins, attention marks and counts again from map_pointer_watch.
static void map_pointer_detach(struct nested *wm) {
	rule_pick_finish(wm,MOTHERSHIP_MAP_POINTER_V1_WINDOW_RULE_PICK_STATUS_CANCELLED,NULL);
	media_clear_all(wm);
	status_clear_all(wm);
	wm->float_pending_open=false;
	wm->pip_home_covered=false;
	wm->node_motion.enabled=false;
	wm->node_motion.order=0;
	node_motion_settle(wm);
	wm->home_close_id=0;
	wm->card_menu_id=0;
	wm->card_menu_lit=false;
	wm->attention_quiet=wm->attention_overflow_pulse=false;
	pin_reset_layout(wm);
	nested_seat_cancel_node_switch(wm->seat);
	bool glass_was_active=false;
	for(unsigned i=0;i<SCENE_GLASS_COUNT;i++) {
		glass_was_active|=wm->scene_glass[i].alpha>0;
		wm->scene_glass[i].alpha=0;
	}
	if(glass_was_active && wm->output) wlr_output_schedule_frame(wm->output);
	wm->display_request.pending=false;
	wm->picker_count=wm->cycle_count=0;
	wm->picker_keyboard=false;
	picker_focus_clear(wm);
	picker_draw(wm);
	wm->video_frost_requested=false;
	wm->video_frost_tray=MAP_TRAY_HIDDEN;
	wm->node_strip=(struct wlr_box){0};
	strip_clear(wm);
	video_frost_hide(wm->video_frost);
	wm->map_aim_enabled=wm->map_aim_valid=false;
	wm->fleet_input_enabled=false;
	wm->comms_map=false;
	nested_seat_cancel_map_pointer(wm->seat);
}

static void map_pointer_gone(struct wl_resource *resource) {
	struct nested *wm=wl_resource_get_user_data(resource);
	if (wm->screenshot.resource == resource) {
		wm->screenshot.resource = NULL;
		screenshot_reset(wm);
	}
	if(wm->map_pointer==resource) {
		wm->map_pointer=NULL;
		map_pointer_detach(wm);
	}
}

static void map_pointer_bind(struct wl_client *client,void *data,uint32_t version,uint32_t id) {
	struct wl_resource *resource=wl_resource_create(client,&mothership_map_pointer_v1_interface,version<(uint32_t)mothership_map_pointer_v1_interface.version?version:mothership_map_pointer_v1_interface.version,id);
	if(!resource) {wl_client_post_no_memory(client);return;}
	wl_resource_set_implementation(resource,&map_pointer_requests,data,map_pointer_gone);
}

static void home_hover(struct nested *wm,bool inside,double x,double y) {
	if(!wm->map_pointer || wl_resource_get_version(wm->map_pointer)<MOTHERSHIP_MAP_POINTER_V1_HOME_HOVER_SINCE_VERSION)
		return;
	struct wlr_surface *panel=inside && !wm->map_aim_enabled && wm->fleet_input_enabled?
		nested_seat_map_position(wm->seat,&x,&y):NULL;
	bool valid=panel && map_target(wm,panel,true) &&
		map_frame_contains(wm->parent_window.width,wm->parent_window.height,wm->fleet_margin,wm->dock_gap,x,y);
	if(valid) {
		struct nested_hit hit=hit_view(wm,x,y);
		valid=!hit.surface && !hit.pin;
	}
	if(valid==wm->pin.hover_valid && (!valid || (x==wm->pin.hover_x && y==wm->pin.hover_y))) return;
	wm->pin.hover_valid=valid;
	wm->pin.hover_x=x;wm->pin.hover_y=y;
	mothership_map_pointer_v1_send_home_hover(wm->map_pointer,valid,wl_fixed_from_double(x),wl_fixed_from_double(y));
}

static void move_cursor(void *data, bool inside, double x, double y) {
	struct nested *wm = data;
	wm->strip_cursor_y=inside?y:-1;
	wm->return_cursor_x=x;
	if(!wm->cleaning) {
		map_aim(wm,inside,x,y);
		home_hover(wm,inside,x,y);
		update_return_hover(wm);
		media_hover(wm,inside,x,y);
	}
	if (wm->cursor == NULL || wm->cursor_image == NULL || wm->cleaning) {
		return;
	}
	if (inside != wm->cursor_visible) {
		struct wlr_xcursor_image *image = wm->cursor_image;
		struct wlr_buffer *buffer = inside ? wlr_xcursor_image_get_buffer(image) : NULL;
		wm->cursor_visible = inside && buffer != NULL;
		wlr_output_cursor_set_buffer(wm->cursor, buffer,
			wm->cursor_visible ? image->hotspot_x : 0, wm->cursor_visible ? image->hotspot_y : 0);
	}
	if (inside) {
		wlr_output_cursor_move(wm->cursor, x, y);
	}
}

extern int wmLoadCursorSize(void);

static bool reload_cursor(struct nested *wm,int size) {
	if(!wm->output || wm->cleaning)return false;
	int pixels=(int)lround(size*wm->output->scale);
	if(wm->cursor_image && wm->cursor_pixels==pixels) {
		wm->cursor_size=size;
		return true;
	}
	struct wlr_xcursor_theme *theme=wlr_xcursor_theme_load(NULL,pixels);
	if(!theme)return false;
	struct wlr_xcursor *arrow=wlr_xcursor_theme_get_cursor(theme,"left_ptr");
	if(!arrow || !arrow->image_count) {
		wlr_xcursor_theme_destroy(theme);
		return false;
	}
	if(!wm->cursor)wm->cursor=wlr_output_cursor_create(wm->output);
	struct wlr_xcursor_image *image=arrow->images[0];
	bool applied=wm->cursor!=NULL;
	if(applied && wm->cursor_visible) {
		struct wlr_buffer *buffer=wlr_xcursor_image_get_buffer(image);
		applied=buffer && wlr_output_cursor_set_buffer(wm->cursor,buffer,image->hotspot_x,image->hotspot_y);
		if(!applied && wm->cursor_image) {
			struct wlr_xcursor_image *old=wm->cursor_image;
			wlr_output_cursor_set_buffer(wm->cursor,wlr_xcursor_image_get_buffer(old),old->hotspot_x,old->hotspot_y);
		}
	}
	if(!applied){wlr_xcursor_theme_destroy(theme);return false;}
	if(wm->cursor_theme)wlr_xcursor_theme_destroy(wm->cursor_theme);
	wm->cursor_theme=theme;
	wm->cursor_image=image;
	wm->cursor_size=size;
	wm->cursor_pixels=pixels;
	return true;
}

static bool output_geometry(struct nested *wm, struct wlr_output_state *state) {
	struct nested_parent *p = &wm->parent_window;
	int width, height;
	if (!nested_parent_dimensions(p, &width, &height)) return false;
	wlr_output_state_set_custom_mode(state, width, height, 0);
	wlr_output_state_set_scale(state, (double)p->scale_120 / 120);
	nested_parent_viewport(p);
	wlr_scene_rect_set_size(wm->background, p->width, p->height);
	return true;
}

static void parent_geometry_changed(void *data) {
	struct nested *wm = data;
	if (wm->output == NULL || !wm->output->enabled || wm->stopping) return;
	resize_cancel(wm);
	screenshot_problem(wm, "The display size or scale changed.", true);
	bool resized = wm->background->width != wm->parent_window.width ||
		wm->background->height != wm->parent_window.height;
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	bool applied = output_geometry(wm, &state) && wlr_output_commit_state(wm->output, &state);
	wlr_output_state_finish(&state);
	if (!applied) {
		stop(wm, "parent size or scale could not be applied to the nested output");
		return;
	}
	window_motion_cancel(wm);
	maximize_finish(wm);
	if(wm->cursor_size)reload_cursor(wm,wm->cursor_size);
	if (resized) {mode_slide_finish(wm);arrange_flow(wm,wm->focused);}
	// A scale-only change refreshes cached chrome without resizing clients.
	if (is_stage(wm)) present_stage(wm);
	else for (int i=0;i<NODE_WINDOWS;i++) place_view(wm->slots[i]);
	if (resized) {
		position_panel(wm->panel);
		position_panel(wm->map_hud);
		position_panel(wm->wallpaper);
		position_panel(wm->node_telemetry);
		position_panel(wm->node_switcher);
		if (wm->seat != NULL) nested_seat_refresh(wm->seat);
	}
	wlr_output_schedule_frame(wm->output);
}

static void parent_closed(void *data) {
	struct nested *wm = data;
	stop(wm, wm->ready ? NULL : "parent closed the output during startup");
}

static void domain_disconnect(struct nested *wm) {
	if (wm->domain_source != NULL) {
		wl_event_source_remove(wm->domain_source);
		wm->domain_source = NULL;
	}
	if (wm->domain_fd >= 0) {
		shutdown(wm->domain_fd, SHUT_RDWR);
		wm->domain_fd = -1;
		nested_seat_cancel_node_switch(wm->seat);
	}
}

static bool domain_write(struct nested *wm, const char *packet, size_t n) {
	if (wm->domain_fd < 0) return false;
	ssize_t sent;
	do {
		sent = send(wm->domain_fd, packet, n, MSG_NOSIGNAL | MSG_DONTWAIT);
	} while (sent < 0 && errno == EINTR);
	if (sent < 0 || (size_t)sent != n) {
		domain_disconnect(wm);
		return false;
	}
	return true;
}

static bool domain_send(struct nested *wm, const char *event, uint64_t id) {
	char packet[64];
	int n = id == 0 ? snprintf(packet, sizeof(packet), "%s", event) :
		snprintf(packet, sizeof(packet), "%s %" PRIu64, event, id);
	return domain_write(wm, packet, n);
}

static bool valid_app_id(const char *s) {
	if (!s || !*s || strnlen(s, 129) > 128) return false;
	for (; *s; ++s) {
		unsigned char b = *s;
		if (!((b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') ||
				(b >= '0' && b <= '9') || b == '_' || b == '-' || b == '.')) return false;
	}
	return true;
}

static void publish_app_id(struct xdg_view *view) {
	const char *value = view->toplevel->app_id;
	char packet[160];
	if (!valid_app_id(value)) value = NULL;
	int n = value ? snprintf(packet, sizeof(packet), "app %" PRIu64 " %s", view->id, value) :
		snprintf(packet,sizeof(packet), "app %" PRIu64, view->id);
	domain_write(view->wm, packet, n);
}

static void tabs_app_changed(struct xdg_view *);
static void on_view_app_id(struct wl_listener *listener, void *data) {
	(void)data;
	struct xdg_view *view = wl_container_of(listener, view, app_id);
	screencast_window_update(view->cast,view->toplevel->title,view->toplevel->app_id);
	if (!view->wm->cleaning) {
		if (view->catalogued) publish_app_id(view);
		view->icon.pixels=0;
		tabs_app_changed(view);
		if((view->slot>=0 || flow_return_available(view)) && view->wm->output) wlr_output_schedule_frame(view->wm->output);
	}
}

static struct xdg_view *find_view(struct nested *wm, uint64_t id) {
	struct xdg_view *view;
	wl_list_for_each(view, &wm->views, link) {
		if (view->id == id) {
			return view;
		}
	}
	return NULL;
}

static void stage_send_frame(struct wlr_surface *surface,int sx,int sy,void *data) {
	(void)sx;(void)sy;
	wlr_surface_send_frame_done(surface,data);
}

static void stage_prime(struct xdg_view *view) {
	// A hidden client may still be waiting on a frame callback from before
	// the switch. Let the incoming client paint while the old one docks.
	struct timespec now;
	if(!view->frozen && clock_gettime(CLOCK_MONOTONIC,&now)==0)
		wlr_surface_for_each_surface(view->toplevel->base->surface,stage_send_frame,&now);
}

// --- Pinned windows on Home -------------------------------------------
// The panel places current pins using its live Node membership. Thumbnail
// buffers and pointer handling stay on this compositor scene branch.
static bool pin_ready(const struct nested *wm) {
	return wm->map_pointer && wl_resource_get_version(wm->map_pointer)>=
		MOTHERSHIP_MAP_POINTER_V1_PIN_MAP_WINDOW_SINCE_VERSION;
}

static void pin_send_membership(struct xdg_view *view,bool pinned) {
	if(!pin_ready(view->wm)) return;
	mothership_map_pointer_v1_send_pin_map_window(view->wm->map_pointer,
		view->id>>32,(uint32_t)view->id,pinned);
}

static void pin_replay(struct nested *wm) {
	struct xdg_view *view;
	wl_list_for_each_reverse(view,&wm->pin.windows,pin_link) pin_send_membership(view,true);
}

static bool pin_scene_available(const struct nested *wm) {
	return pin_ready(wm) && wm->output && home_fleet(wm) && wm->fleet_input_enabled &&
		wm->panel && wm->panel->layer->surface->mapped &&
		wm->map_hud && wm->map_hud->layer->surface->mapped &&
		!wm->map_aim_enabled && !wm->node_motion.active && !wm->screenshot.active &&
		!wm->screenshot.opening && !wm->screenshot.pending;
}

static bool pin_box_valid(const struct nested *wm,const struct wlr_box *box) {
	int w=wm->parent_window.width,h=wm->parent_window.height,margin=wm->fleet_margin;
	return box->x>=0 && box->y>=0 && box->width>=12 && box->height>=12 &&
		box->width<=128 && box->height<=128 && (int64_t)box->x+box->width<=w &&
		(int64_t)box->y+box->height<=h &&
		map_frame_contains(w,h,margin,wm->dock_gap,box->x,box->y) &&
		map_frame_contains(w,h,margin,wm->dock_gap,box->x+box->width,box->y) &&
		map_frame_contains(w,h,margin,wm->dock_gap,box->x,box->y+box->height) &&
		map_frame_contains(w,h,margin,wm->dock_gap,box->x+box->width,box->y+box->height);
}

static bool pin_view_available(const struct xdg_view *view) {
	return view && view->mapped && !view->dialog && view->tree && !wl_list_empty(&view->pin_link);
}

static void pin_clear_tile(struct pin_tile *tile) {
	if(!tile->id) return;
	wlr_scene_node_set_enabled(&tile->tree->node,false);
	wlr_scene_buffer_set_buffer(tile->image,NULL);
	tile->id=0;
}

static void pin_hide_tiles(struct nested *wm) {
	for(int i=0;i<wm->pin.painted_count;i++) pin_clear_tile(&wm->pin.tiles[i]);
	wm->pin.painted_count=0;
	wm->pin.grabbed_id=0;
}

static void pin_reset_layout(struct nested *wm) {
	wm->pin.count=0;
	wm->pin.peek_id=0;
	wm->pin.hover_valid=false;
	pin_clear_tile(&wm->pin.peek);
	pin_hide_tiles(wm);
}

static void map_pointer_set_pin_layout(struct wl_client *client,struct wl_resource *resource,struct wl_array *tiles) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	const size_t record_size=6*sizeof(uint32_t);
	if(resource!=wm->map_pointer || !wm->output ||
			tiles->size%record_size || tiles->size/record_size>PIN_MAP_MAX) return;

	const uint32_t *words=tiles->data;
	int count=0;
	for(size_t i=0;i<tiles->size/record_size;i++,words+=6) {
		uint64_t id=((uint64_t)words[0]<<32)|words[1];
		const struct wlr_box box={(int32_t)words[2],(int32_t)words[3],(int32_t)words[4],(int32_t)words[5]};
		struct xdg_view *view=id?find_view(wm,id):NULL;
		if(!view || wl_list_empty(&view->pin_link) || !pin_box_valid(wm,&box)) continue;
		bool duplicate=false;
		for(int j=0;j<count;j++) {
			struct wlr_box overlap;
			if(wm->pin.items[j].view==view ||
					wlr_box_intersection(&overlap,&wm->pin.items[j].box,&box)) {
				duplicate=true;
				break;
			}
		}
		if(!duplicate) wm->pin.items[count++]=(struct pin_item){view,box};
	}
	wm->pin.count=count;
	wm->pin.layout_width=wm->parent_window.width;
	wm->pin.layout_height=wm->parent_window.height;
	wm->pin.grabbed_id=0;
	wlr_output_schedule_frame(wm->output);
}

static void map_pointer_set_home_preview(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo,int32_t x,int32_t y,int32_t width,int32_t height) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(resource!=wm->map_pointer || !wm->output) return;
	uint64_t id=((uint64_t)hi<<32)|lo;
	struct wlr_box box={x,y,width,height};
	if(id && (!find_view(wm,id) || !pin_box_valid(wm,&box))) id=0;
	wm->pin.peek_id=id;
	wm->pin.peek_box=box;
	wm->pin.peek_width=wm->parent_window.width;
	wm->pin.peek_height=wm->parent_window.height;
	wlr_output_schedule_frame(wm->output);
}

static bool pin_tile_init(struct pin_tile *tile,struct wlr_scene_tree *parent) {
	tile->tree=wlr_scene_tree_create(parent);
	if(!tile->tree) return false;
	tile->face=wlr_scene_buffer_create(tile->tree,NULL);
	tile->image=wlr_scene_buffer_create(tile->tree,NULL);
	if(!tile->face || !tile->image) {
		wlr_scene_node_destroy(&tile->tree->node);
		*tile=(struct pin_tile){0};
		return false;
	}
	wlr_scene_node_set_enabled(&tile->tree->node,false);
	return true;
}

static void pin_draw_tile(struct nested *wm,struct pin_tile *tile,const struct pin_item *item,struct timespec *now,bool pinned) {
	struct xdg_view *view=item->view;
	struct wlr_box box=item->box;
	if(!view || !view->mapped || view->dialog || !view->tree ||
			(pinned && !pin_view_available(view)) || !pin_box_valid(wm,&box)) {
		pin_clear_tile(tile);
		return;
	}
	if(!tile->tree && !pin_tile_init(tile,wm->pin.tree)) return;
	float scale=wm->output->scale;
	bool resized=tile->width!=box.width || tile->height!=box.height || tile->scale!=scale ||
		tile->theme_generation!=shell_generation;
	if(resized) {
		if(!window_chrome_pin_tile(tile->face,box.width,box.height,scale,pinned)) {
			pin_clear_tile(tile);
			return;
		}
		tile->width=box.width;
		tile->height=box.height;
		tile->scale=scale;
		tile->theme_generation=shell_generation;
	}
	if(tile->id!=view->id || tile->generation!=view->preview_generation || resized) {
		struct wlr_surface *surface=view->toplevel->base->surface;
		double aspect=surface->current.width>0 && surface->current.height>0?
			(double)surface->current.width/surface->current.height:16./9.;
		const struct wlr_box lane=pinned?(struct wlr_box){2,7,box.width-5,box.height-10}:
			(struct wlr_box){3,3,box.width-6,box.height-6};
		int width=clamp_int((int)round(lane.height*aspect),1,lane.width);
		int height=clamp_int((int)round(lane.width/aspect),1,lane.height);
		strip_image(tile->image,view,&lane,lane.x+(lane.width-width)/2,lane.y+(lane.height-height)/2,width,height);
		tile->generation=view->preview_generation;
	}
	tile->id=view->id;
	tile->box=box;
	wlr_scene_node_set_position(&tile->tree->node,box.x,box.y);
	wlr_scene_node_set_enabled(&tile->tree->node,true);
	// Hidden clients only need frame callbacks while their tiles are visible.
	if(view->slot<0)
		wlr_surface_for_each_surface(view->toplevel->base->surface,stage_send_frame,now);
}

static void pin_draw(struct nested *wm,struct timespec now) {
	bool shown=pin_scene_available(wm);
	if(shown && wm->pin.peek_id && wm->pin.peek_width==wm->parent_window.width &&
			wm->pin.peek_height==wm->parent_window.height) {
		struct pin_item peek={find_view(wm,wm->pin.peek_id),wm->pin.peek_box};
		pin_draw_tile(wm,&wm->pin.peek,&peek,&now,false);
	} else pin_clear_tile(&wm->pin.peek);
	if(!shown || wm->pin.layout_width!=wm->parent_window.width ||
			wm->pin.layout_height!=wm->parent_window.height) {
		pin_hide_tiles(wm);
		return;
	}
	for(int i=0;i<wm->pin.count;i++) pin_draw_tile(wm,&wm->pin.tiles[i],&wm->pin.items[i],&now,true);
	for(int i=wm->pin.count;i<wm->pin.painted_count;i++) pin_clear_tile(&wm->pin.tiles[i]);
	wm->pin.painted_count=wm->pin.count;
}

static void pin_forget(struct nested *wm,struct xdg_view *view) {
	if(wl_list_empty(&view->pin_link)) return;
	wl_list_remove(&view->pin_link);
	wl_list_init(&view->pin_link);
	for(int i=0;i<wm->pin.count;i++)
		if(wm->pin.items[i].view==view) wm->pin.items[i].view=NULL;
	for(int i=0;i<wm->pin.painted_count;i++)
		if(wm->pin.tiles[i].id==view->id) pin_clear_tile(&wm->pin.tiles[i]);
	if(wm->pin.grabbed_id==view->id) wm->pin.grabbed_id=0;
	if(wm->cleaning) return;
	pin_send_membership(view,false);
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

// Meta+P and the card menu share these rules: membership, the one-time
// addition notice and the frame stripes follow the window, not focus.
static bool pin_set(struct nested *wm,struct xdg_view *view,bool pinned) {
	if(pinned==!wl_list_empty(&view->pin_link)) return false;
	if(!pinned) {
		pin_forget(wm,view);
	} else {
		wl_list_insert(&wm->pin.windows,&view->pin_link);
		pin_send_membership(view,true);
		mothership_map_pointer_v1_send_pin_stack_added(wm->map_pointer,view->id>>32,(uint32_t)view->id,
			view->toplevel->title?view->toplevel->title:"",
			view->toplevel->app_id?view->toplevel->app_id:"");
	}
	place_view(view);
	wlr_output_schedule_frame(wm->output);
	return true;
}

static bool pin_toggle(void *data,struct wlr_surface *surface) {
	struct nested *wm=data;
	struct xdg_view *view=wm->focused;
	if(!view || view->toplevel->base->surface!=surface || !node_view(wm) || !pin_ready(wm)) return false;
	pin_set(wm,view,wl_list_empty(&view->pin_link));
	return true;
}

// --- Card actions on the Node preview lane ----------------------------
// The WM resolves the card; the shell's menu names a window ID back.
static struct xdg_view *card_menu_view(struct nested *wm,uint32_t hi,uint32_t lo) {
	uint64_t id=((uint64_t)hi<<32)|lo;
	struct xdg_view *view=id?find_view(wm,id):NULL;
	if(!view || !view->mapped || view->dialog || view->slot<0 || !picker_scope(wm)) return NULL;
	return view;
}

static void map_pointer_card_menu(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer!=resource) return;
	if(!hi && !lo) {
		if(!wm->card_menu_id) return;
		wm->card_menu_id=0;
		wm->card_menu_lit=false;
		if(wm->output) wlr_output_schedule_frame(wm->output);
		return;
	}
	struct xdg_view *view=card_menu_view(wm,hi,lo);
	if(view && !wm->picker_keyboard && node_strip_active(wm)) card_menu_send(wm,view);
}

static void map_pointer_close_node_window(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!authenticated_panel(wm,resource)) return;
	struct xdg_view *view=card_menu_view(wm,hi,lo);
	if(view) request_window_close(view);
}

static void map_pointer_set_window_pin(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo,uint32_t pinned) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer!=resource || !pin_ready(wm) || !node_view(wm)) return;
	struct xdg_view *view=card_menu_view(wm,hi,lo);
	if(view) pin_set(wm,view,pinned!=0);
}

// The Panel resolved one app notification to exactly this window.
static void map_pointer_mark_window_attention(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!authenticated_panel(wm,resource)) return;
	uint64_t id=((uint64_t)hi<<32)|lo;
	struct xdg_view *view=id?find_view(wm,id):NULL;
	if(view && view->mapped) attention_mark(wm,view);
}

static void map_pointer_set_attention_quiet(struct wl_client *client,struct wl_resource *resource,uint32_t quiet) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer==resource) wm->attention_quiet=quiet!=0;
}

// Middle and secondary clicks on a lane card: the seat reports the press
// and release; only a still release over the same card acts.
static bool card_button(void *data,uint32_t button,bool pressed,struct nested_hit hit,double x,double y) {
	struct nested *wm=data;
	struct xdg_view *view=hit.tray?hit.handle:NULL;
	if(pressed) {
		if(!view || !view->mapped || (button==BTN_RIGHT && !card_menu_ready(wm))) return false;
		wm->card_press.id=view->id;
		wm->card_press.x=x;
		wm->card_press.y=y;
		return true;
	}
	uint64_t id=wm->card_press.id;
	bool still=fabs(x-wm->card_press.x)<6 && fabs(y-wm->card_press.y)<6;
	wm->card_press.id=0;
	if(!view || view->id!=id || !still || !view->mapped || view->slot<0) return true;
	if(button==BTN_MIDDLE) request_window_close(view);
	else card_menu_send(wm,view);
	return true;
}

static uint64_t pin_at(struct nested *wm,double x,double y) {
	double seat_x,seat_y;
	if(!wm->pin.painted_count || !pin_scene_available(wm) || wm->panel->wants_keyboard ||
			wm->pin.layout_width!=wm->parent_window.width || wm->pin.layout_height!=wm->parent_window.height ||
			nested_seat_map_position(wm->seat,&seat_x,&seat_y)!=wm->panel->layer->surface) return 0;
	for(int i=0;i<wm->pin.painted_count;i++) {
		struct pin_tile *tile=&wm->pin.tiles[i];
		struct wlr_box box=tile->box;
		if(!tile->id || !wlr_box_contains_point(&box,x,y)) continue;
		double diag=x-box.x+y-box.y;
		if(diag<WINDOW_PIN_TILE_CUT || diag>box.width+box.height-WINDOW_PIN_TILE_CUT) continue;
		return pin_view_available(find_view(wm,tile->id))?tile->id:0;
	}
	return 0;
}

static void pin_grab(struct nested *wm,enum nested_move_phase phase,double x,double y) {
	if(hypot(x-wm->pin.grab_x,y-wm->pin.grab_y)>=PIN_CLICK_SLOP) wm->pin.moved=true;
	if(phase==MOVE_UPDATE) return;
	uint64_t id=wm->pin.grabbed_id;
	wm->pin.grabbed_id=0;
	if(phase==MOVE_DROP && !wm->pin.moved && hit_view(wm,x,y).pin && pin_at(wm,x,y)==id)
		mothership_map_pointer_v1_send_pin_activate(wm->map_pointer,id>>32,(uint32_t)id);
}

static bool tray_closing(struct nested *wm) {
	for(int i=0;i<FLOW_GROUP_MAX;i++)
		if(wm->tray_flight[i].id && !wm->tray_flight[i].opening)return true;
	return false;
}

static bool window_stage_closing(struct nested *wm) {
	return is_stage(wm) && wm->window_close[0].id;
}

static void stage_show_unit(struct nested *wm,struct xdg_view *view) {
	struct xdg_view *members[FLOW_GROUP_MAX];
	int count=stage_members(wm,view,members);
	// The outgoing image has the work area until its motion finishes.
	bool closing=tray_closing(wm) || window_stage_closing(wm);
	if (closing || (wm->resize.view && wm->resize.view!=view)) resize_cancel(wm);
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *v=wm->slots[i];
		bool paint=false;
		for(int j=0;j<count;j++) paint|=v==members[j];
		wlr_scene_node_set_enabled(&v->frame->node,paint && !closing);
	}
	for(int i=0;i<count;i++) place_view(members[i]);
}

static void stage_flights_clear(struct nested *wm) {
	for(int i=0;i<wm->stage_flight_count;i++) stage_scale_clear(&wm->stage_flight[i].sprite);
	wm->stage_flight_count=0;
	wm->stage_tick=0;
}

static void present_stage(struct nested *wm) {
	stage_flights_clear(wm);
	wm->stage_painted=wm->focused;
	wm->stage_amount=1;
	if(!wm->picker_keyboard) strip_reveal_window(wm,wm->focused);
	stage_show_unit(wm,wm->focused);
}

static bool flight_capture(struct nested *wm,struct stage_scale *scale,struct xdg_view *view,struct wlr_scene_tree *overlay) {
	if(wm->tab_hold.id==view->id) tab_hold_clear(wm);
	struct rect r=view->placement;
	struct wlr_surface *surface=view->toplevel->base->surface;
	return stage_scale_capture(scale,overlay,view->frame,
		(struct wlr_box){r.x,r.y,r.width,r.height},surface,wm->output,wl_display_get_event_loop(wm->server));
}

static bool window_motion_allowed(struct nested *wm) {
	return wm->output && wm->strip_motion && !wm->cleaning && !wm->node_motion.active && view_has_frame(wm);
}

static void window_close_clear(struct nested *wm,int i) {
	stage_scale_clear(&wm->window_close[i].sprite);
	wm->window_close[i].id=0;
}

static void window_motion_cancel(struct nested *wm) {
	bool stage_closing=window_stage_closing(wm);
	for(int i=0;i<FLOW_GROUP_MAX;i++) window_close_clear(wm,i);
	struct xdg_view *view;
	wl_list_for_each(view,&wm->views,link) {
		view->opening_pending=false;
		if(!view->opening.started) continue;
		view->opening.started=0;
		apply_view_clip(view);
	}
	if(stage_closing) present_stage(wm);
}

static double window_unfold_advance(struct window_unfold *fold,int64_t now,bool opening) {
	if(fold->started<0) fold->started=now;
	double travel=(now-fold->started)/(opening?120000.:140000.);
	fold->progress=opening?fmin(1.,fold->from+travel):fmax(0.,fold->from-travel);
	return fold->progress;
}

static bool window_motion_frame(struct nested *wm,struct timespec now) {
	bool stage_closing=window_stage_closing(wm);
	bool allowed=window_motion_allowed(wm),active=false,changed=false;
	int64_t us=monotonic_us(now);
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *view=wm->slots[i];
		if(!view->opening.started) continue;
		if(!allowed || !view->frame->node.enabled ||
				window_unfold_advance(&view->opening,us,true)>=1.) view->opening.started=0;
		active|=view->opening.started!=0;
		apply_view_clip(view);
		changed=true;
	}
	for(int i=0;i<FLOW_GROUP_MAX;i++) {
		__typeof__(wm->window_close[0]) *closing=&wm->window_close[i];
		if(!closing->id) continue;
		if(!allowed || window_unfold_advance(&closing->fold,us,false)<=0.) {
			window_close_clear(wm,i);
			changed=true;
			continue;
		}
		struct wlr_box box=window_unfold_box(closing->sprite.full,closing->fold.progress);
		box.x-=closing->sprite.full.x;
		box.y=0;
		stage_scale_draw_clip(&closing->sprite,&box);
		active=true;
	}
	if(stage_closing && !window_stage_closing(wm)) present_stage(wm);
	if(changed) nested_seat_refresh(wm->seat);
	if(active) wlr_output_schedule_frame(wm->output);
	return active || changed;
}

static void on_view_capture_unmap(struct wl_listener *listener,void *data) {
	(void)data;
	struct xdg_view *view=wl_container_of(listener,view,capture_unmap);
	struct nested *wm=view->wm;
	struct xdg_view *stack[NODE_WINDOWS];
	if(view->slot>=0 && view->frame->node.enabled && tab_members(view,stack)) {
		// The next tab takes over a frame that stays. Its picture must be kept
		// before the client's pixels go.
		if(wm->tab_hold.id!=view->id && tab_hold_capture(view,wm->maximize_overlay)) wm->tab_hold.id=view->id;
		return;
	}
	if(!window_motion_allowed(wm) || view->slot<0 || !view->frame->node.enabled ||
			view->dialog || view->minimized || tray_closing(wm)) return;
	struct rect r=view->placement;
	const struct wlr_box output={0,0,wm->parent_window.width,wm->parent_window.height};
	struct wlr_box bounds={r.x,r.y,r.width,r.height},visible;
	if(!wlr_box_intersection(&visible,&output,&bounds)) return;
	if(is_stage(wm)) {
		struct xdg_view *members[FLOW_GROUP_MAX];
		// Removing a group member can retile its survivors immediately.
		// Retain only a standalone Stage presentation.
		if(window_stage_closing(wm) || group_members(wm,view,members,true)>1) return;
	}
	double from=view->opening.started?view->opening.progress:1.;
	if(from<=0.) return;
	for(int i=0;i<FLOW_GROUP_MAX;i++) {
		__typeof__(wm->window_close[0]) *closing=&wm->window_close[i];
		if(closing->id) continue;
		if(flight_capture(wm,&closing->sprite,view,wm->maximize_overlay)) {
			closing->fold=(struct window_unfold){.started=-1,.from=from,.progress=from};
			closing->id=view->id;
			wlr_output_schedule_frame(wm->output);
		}
		break;
	}
}

static bool tray_flight_enabled(struct nested *wm,struct xdg_view *view) {
	if(!view->mapped || view->minimized || view->slot<0 || !group_shows_view(view))return false;
	if(is_stage(wm))return stage_same_unit(wm,wm->focused,view);
	return is_flow(wm) && (wm->focused && wm->focused->maximized?
		wm->focused==view:!view->maximized);
}
static void tray_flights_clear(struct nested *wm) {
	bool stage_closing=is_stage(wm) && tray_closing(wm);
	for(int i=0;i<FLOW_GROUP_MAX;i++) {
		__typeof__(wm->tray_flight[0]) *f=&wm->tray_flight[i];
		if(f->opening && f->id) {
			struct xdg_view *v=find_view(wm,f->id);
			if(v && v->frame)wlr_scene_node_set_enabled(&v->frame->node,tray_flight_enabled(wm,v));
		}
		stage_scale_clear(&f->sprite);
		f->id=0;
	}
	if(stage_closing)present_stage(wm);
}
static struct wlr_box tray_flight_anchor(struct nested *wm,struct xdg_view *v) {
	struct wlr_box tile=strip_rest_tile(wm,v,fmin(wm->strip_offset,strip_limit(wm)));
	int remaining=wm->node_strip.width-tile.width;
	tile.x=clamp_int(tile.x,wm->node_strip.x,wm->node_strip.x+(remaining>0?remaining:0));
	return tile;
}
// Where a window's running flight is drawn, so a toggle reverses from there.
static double tray_flight_amount(struct nested *wm,struct xdg_view *v,double rest) {
	for(int i=0;i<FLOW_GROUP_MAX;i++)
		if(wm->tray_flight[i].id==v->id) return wm->tray_flight[i].amount;
	return rest;
}
static void tray_flight_start(struct nested *wm,struct xdg_view *v,int index,bool opening,struct wlr_box anchor,double from) {
	if(!wm->strip_motion || !node_strip_active(wm) || v->slot<0 || !v->frame->node.enabled)return;
	__typeof__(wm->tray_flight[0]) *f=&wm->tray_flight[index];
	if(!flight_capture(wm,&f->sprite,v,wm->stage_overlay))return;
	f->id=v->id;f->started=-1;f->opening=opening;f->anchor=anchor;
	f->from=f->amount=from;
	if(opening)wlr_scene_node_set_enabled(&v->frame->node,false);
	wlr_output_schedule_frame(wm->output);
}
static void tray_flights_frame(struct nested *wm,struct timespec now) {
	int64_t ms=now.tv_sec*1000LL+now.tv_nsec/1000000;
	bool changed=false;
	bool stage_closing=is_stage(wm) && tray_closing(wm);
	for(int i=0;i<FLOW_GROUP_MAX;i++) {
		__typeof__(wm->tray_flight[0]) *f=&wm->tray_flight[i];
		if(!f->id)continue;
		struct xdg_view *v=find_view(wm,f->id);
		if(f->started<0)f->started=ms;
		double t=strip_progress(ms,f->started,strip_flight_duration(f->opening,f->from));
		if(t>=1 || !v || v->slot<0 || !v->mapped || !wm->strip_motion ||
				!node_strip_active(wm) || (f->opening && !tray_flight_enabled(wm,v))) {
			if(v && f->opening)wlr_scene_node_set_enabled(&v->frame->node,tray_flight_enabled(wm,v));
			stage_scale_clear(&f->sprite);f->id=0;changed=true;
			continue;
		}
		if(!f->opening)f->anchor=tray_flight_anchor(wm,v);
		else wlr_scene_node_set_enabled(&v->frame->node,false);
		if(f->anchor.width>0 && f->anchor.height>0)
			stage_scale_draw(&f->sprite,f->anchor,f->amount=strip_flight_amount(f->opening,f->from,t));
		wlr_output_schedule_frame(wm->output);
	}
	if(stage_closing && !tray_closing(wm))present_stage(wm);
	if(changed)nested_seat_refresh(wm->seat);
}
static bool stage_capture_unit(struct nested *wm,struct xdg_view *view) {
	const struct wlr_box *lane=&wm->node_strip;
	if(!node_strip_active(wm))return false;
	struct xdg_view *members[FLOW_GROUP_MAX];
	int count=stage_members(wm,view,members);
	wm->stage_rail_from=wm->strip_offset;
	wm->stage_rail_to=strip_goal(wm,view,wm->strip_offset);
	for(int i=0;i<count;i++) {
		struct wlr_box anchor=strip_rest_tile(wm,members[i],wm->stage_rail_to);
		if(anchor.width<=0 || anchor.x<lane->x || anchor.x+anchor.width>lane->x+lane->width ||
				!members[i]->frame->node.enabled ||
				!flight_capture(wm,&wm->stage_flight[i].sprite,members[i],wm->stage_overlay))return false;
		wm->stage_flight[i].anchor=anchor;
		wm->stage_flight_count++;
	}
	for(int i=0;i<count;i++) wlr_scene_node_set_enabled(&members[i]->frame->node,false);
	return count>0;
}

static void stage_begin_switch(struct nested *wm) {
	if(tray_closing(wm) || window_stage_closing(wm))return;
	tray_flights_clear(wm);
	struct xdg_view *painted=wm->stage_painted;
	if(!wm->strip_motion || !painted) {present_stage(wm);return;}
	wm->strip_hover=0;
	if(!wm->stage_flight_count && !stage_capture_unit(wm,painted)) {
		present_stage(wm);
		return;
	}
	wlr_output_schedule_frame(wm->output);
}

static void stage_scale_frame(struct nested *wm,struct timespec now) {
	if(!wm->stage_flight_count) return;
	if(!wm->strip_motion || !node_strip_active(wm) || !wm->focused) {
		present_stage(wm);
		nested_seat_refresh(wm->seat);
		return;
	}
	int64_t ms=now.tv_sec*1000LL+now.tv_nsec/1000000;
	const bool incoming=stage_same_unit(wm,wm->stage_painted,wm->focused);
	if(!wm->stage_tick || incoming!=wm->stage_incoming) {
		wm->stage_incoming=incoming;
		wm->stage_from=wm->stage_amount;
		wm->stage_tick=ms;
	}
	const double t=strip_progress(ms,wm->stage_tick,stage_switch_duration(incoming,wm->stage_from));
	wm->stage_amount=stage_switch_amount(incoming,wm->stage_from,t);
	if(!incoming) {
		if(t>=1) {
			stage_flights_clear(wm);
			if(!wm->picker_keyboard) wm->strip_offset=wm->stage_rail_to;
			wm->stage_painted=wm->focused;
			stage_show_unit(wm,wm->focused);
			if(!stage_capture_unit(wm,wm->focused)) {
				present_stage(wm);
				nested_seat_refresh(wm->seat);
				return;
			}
			if(!wm->picker_keyboard) wm->strip_offset=wm->stage_rail_to;
			wm->stage_rail_from=wm->stage_rail_to;
			wm->stage_amount=wm->stage_from=0;
			wm->stage_incoming=true;
			wm->stage_tick=ms;
		}
	} else {
		if(t>=1) {
			present_stage(wm);
			nested_seat_refresh(wm->seat);
			return;
		}
	}
	const double eased=wm->stage_amount;
	if(!wm->picker_keyboard)
		wm->strip_offset=wm->stage_rail_to+(wm->stage_rail_from-wm->stage_rail_to)*eased;
	for(int i=0;i<wm->stage_flight_count;i++)
		stage_scale_draw(&wm->stage_flight[i].sprite,wm->stage_flight[i].anchor,eased);
	wlr_output_schedule_frame(wm->output);
}

static void present_flow(struct nested *wm) {
	// Recompose low-to-high: strip, independently raised floats, focused max.
	uint64_t float_order[NODE_WINDOWS]={0};
	// A maximized client may take time to commit its new buffer, or decline
	// the requested size. Do not expose other windows around its old buffer.
	bool exclusive=flow_maximized_exclusive(wm);
	for (int i=0;i<wm->visible_count;i++) {
		struct xdg_view *v=wm->slots[i];
		if(!flow_return_available(v)) window_return_preview_hide(v->return_preview);
		wlr_scene_node_set_enabled(&v->frame->node,!v->minimized &&
			(exclusive ? v==wm->focused : !v->maximized && group_shows_view(v)));
		if(v->minimized) continue;
		place_view(v);
		if(wm->maximize.view==v)wlr_scene_node_set_enabled(&v->frame->node,false);
		if (!v->maximized && !v->flowed_out) wlr_scene_node_raise_to_top(&v->frame->node);
		else if (!v->maximized) float_order[i]=v->focused_at+1;
	}
	for (int n=0;n<wm->visible_count;n++) {
		int first=-1;
		for (int i=0;i<wm->visible_count;i++)
			if (float_order[i] && (first<0 || float_order[i]<float_order[first])) first=i;
		if (first<0) break;
		wlr_scene_node_raise_to_top(&wm->slots[first]->frame->node);
		float_order[first]=0;
	}
	if (wm->focused && wm->focused->slot>=0 && wm->focused->maximized)
		wlr_scene_node_raise_to_top(&wm->focused->frame->node);
}

// Grips on the ribs of each shown group, and the icons its frames still need.
static void decorate_frames(struct nested *wm) {
	const struct wlr_box output={0,0,wm->parent_window.width,wm->parent_window.height};
	if(output.width<=0 || output.height<=0) return;
	const bool framed=view_has_frame(wm) && !wm->revealing;
	const bool moving=wm->drag || wm->flow_sliding || wm->reorder.active || wm->mode_slide_view ||
		wm->stage_flight_count || wm->maximize.view || wm->group_join.id;
	int g=0;
	for(int i=0;framed && i<wm->visible_count;i++) {
		struct xdg_view *view=wm->slots[i];
		if(!view->chrome || view->frame_kind==FRAME_NONE) continue;
		// A tray card may ask for another size first; the frame scales what it gets.
		if(!view->icon.pixels || view->icon.round!=wm->icon_round)
			strip_icon_ask(wm,view,icon_pixels(wm,STRIP_ICON_MAX));
		struct xdg_view *members[FLOW_GROUP_MAX];
		const int count=moving || g>=NODE_WINDOWS/2?0:group_members(wm,view,members,true);
		if(count<2 || members[0]!=view || view->group_maximized) continue;
		bool shown=true;
		for(int m=0;m<count;m++) shown&=members[m]->frame->node.enabled && !members[m]->group_maximized;
		const struct rect r=group_bounds(wm,view);
		const struct wlr_box box={r.x,r.y,r.width,r.height};
		if(!shown || !wlr_box_intersection(&(struct wlr_box){0},&box,&output)) continue;
		if(!wm->group_grips[g]) wm->group_grips[g]=group_chrome_create(wm->app_tree);
		struct wlr_scene_tree *tree=group_chrome_tree(wm->group_grips[g]);
		if(!tree) continue;
		struct wlr_scene_node *top=NULL,*node;
		wl_list_for_each(node,&wm->app_tree->children,link)
			for(int m=0;m<count;m++) if(node==&members[m]->frame->node) top=node;
		if(top && tree->node.link.prev!=&top->link) wlr_scene_node_place_above(&tree->node,top);
		struct rect tiles[FLOW_GROUP_MAX];
		group_window_tiles(r,count,view->group_sx,view->group_sy,tiles);
		group_chrome_place_dividers(wm->group_grips[g++],tiles,count,wm->output->scale);
	}
	for(;g<NODE_WINDOWS/2;g++) group_chrome_place_dividers(wm->group_grips[g],NULL,0,wm->output->scale);
}

static void flow_focus(struct nested *wm,struct xdg_view *view) {
	flow_reorder_finish(wm);
	if(!is_flow(wm) || wm->revealing || view->flowed_out || view->maximized) {
		wm->flow_sliding=false;
		return;
	}
	int to=clamp_int(flow_center(wm,view),wm->flow_low,wm->flow_high);
	if(wm->flow_sliding && wm->flow_slide_to==to)return;
	// A redirect keeps the strip moving instead of easing in from rest.
	bool redirect=wm->flow_sliding;
	wm->flow_sliding=false;
	if(to==wm->flow_offset)return;
	if(!wm->strip_motion) {wm->flow_offset=to;present_flow(wm);return;}
	wm->flow_slide_redirect=redirect;
	wm->flow_slide_from=wm->flow_offset;wm->flow_slide_to=to;
	// Long jumps with the short-hop timing skip too much distance
	// per frame, even when presentation keeps up with refresh.
	wm->flow_slide_duration=clamp_int(145+abs(to-wm->flow_offset)/6,180,335);
	wm->flow_slide_start=-1;wm->flow_sliding=true;
	wlr_output_schedule_frame(wm->output);
}

static void flow_slide_frame(struct nested *wm,struct timespec now) {
	if(!wm->flow_sliding)return;
	if(!is_flow(wm) || wm->revealing) {wm->flow_sliding=false;return;}
	int64_t ms=now.tv_sec*1000LL+now.tv_nsec/1000000;
	if(wm->flow_slide_start<0)wm->flow_slide_start=ms;
	double t=fmin(1,(ms-wm->flow_slide_start)/(double)wm->flow_slide_duration);
	double e=wm->flow_slide_redirect?t*(2-t):t*t*(3-2*t);
	int next=(int)round(wm->flow_slide_from+(wm->flow_slide_to-wm->flow_slide_from)*e);
	int delta=next-wm->flow_offset;
	wm->flow_offset=next;
	bool vertical=flow_vertical(wm->layout,wm->parent_window.width,wm->parent_window.height);
	// Change only scene positions. No configure, resize, chrome render or
	// recapture is necessary for the focus transition.
	if(delta)for(int i=0;i<wm->visible_count;i++){
		struct xdg_view *v=wm->slots[i];
		if(v->flowed_out || v->maximized || (!v->frame->node.enabled && wm->group_join.id!=v->id)) continue;
		if(vertical)v->placement.y+=delta;else v->placement.x+=delta;
		wlr_scene_node_set_position(&v->frame->node,v->placement.x,v->placement.y);
	}
	wm->flow_sliding=t<1;
	if(wm->flow_sliding)wlr_output_schedule_frame(wm->output);
	else nested_seat_refresh(wm->seat);
}

static void flow_reorder_position(struct nested *wm,double remaining) {
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *v=wm->slots[i];
		if(!v->reorder_x && !v->reorder_y) continue;
		v->placement.x+=(int)round(v->reorder_x*remaining)-(int)round(v->reorder_x*wm->reorder.remaining);
		v->placement.y+=(int)round(v->reorder_y*remaining)-(int)round(v->reorder_y*wm->reorder.remaining);
		wlr_scene_node_set_position(&v->frame->node,v->placement.x,v->placement.y);
	}
	wm->reorder.remaining=remaining;
}

static void flow_reorder_finish(struct nested *wm) {
	if(!wm->reorder.active) return;
	flow_reorder_position(wm,0);
	wm->reorder.active=false;
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

static void flow_reorder_frame(struct nested *wm,struct timespec now) {
	if(!wm->reorder.active) return;
	int64_t ms=monotonic_us(now)/1000;
	if(wm->reorder.start<0) wm->reorder.start=ms+wm->reorder.delay;
	double t=strip_progress(ms,wm->reorder.start,wm->reorder.duration?wm->reorder.duration:190);
	flow_reorder_position(wm,1-(wm->reorder.spring?strip_spring(t):stage_ease(t)));
	wm->reorder.active=t<1;
	if(wm->reorder.active) wlr_output_schedule_frame(wm->output);
	else nested_seat_refresh(wm->seat);
}

// Minimize and restore change the Flow layout. Record where each shown
// window is drawn first, then slide it from there to its new place.
struct flow_shift {
	struct xdg_view *views[NODE_WINDOWS];
	struct rect from[NODE_WINDOWS];
	int count;
	double flow_from;
	bool on;
};
static struct flow_shift flow_shift_begin(struct nested *wm) {
	struct flow_shift shift={0};
	if(!is_flow(wm) || !wm->output || !wm->strip_motion || !node_strip_active(wm)) return shift;
	shift.on=true;
	shift.flow_from=wm->flow_offset;
	if(wm->reorder.active && !wm->reorder.strip_only)
		shift.flow_from+=(wm->reorder.flow_from-shift.flow_from)*wm->reorder.remaining;
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *v=wm->slots[i];
		if(v->minimized || v->flowed_out || view_maximized(v) || !v->frame->node.enabled || !group_visible(v)) continue;
		shift.views[shift.count]=v;
		shift.from[shift.count++]=v->placement;
	}
	return shift;
}
// Call after the new layout is arranged; present the Flow afterwards.
static bool flow_shift_finish(struct nested *wm,const struct flow_shift *shift) {
	if(!shift->on || !is_flow(wm)) return false;
	bool vertical=flow_vertical(wm->layout,wm->parent_window.width,wm->parent_window.height);
	bool moved=false;
	for(int i=0;i<wm->visible_count;i++) wm->slots[i]->reorder_x=wm->slots[i]->reorder_y=0;
	for(int k=0;k<shift->count;k++) {
		struct xdg_view *v=shift->views[k];
		if(v->slot<0 || v->minimized || v->flowed_out || view_maximized(v) || !group_visible(v)) continue;
		struct rect to=v->flow_base,from=shift->from[k];
		if(vertical) to.y+=wm->flow_offset;
		else to.x+=wm->flow_offset;
		v->reorder_x=from.x-to.x+(from.width-to.width)/2;
		v->reorder_y=from.y-to.y+(from.height-to.height)/2;
		moved|=v->reorder_x || v->reorder_y;
	}
	if(!moved) return false;
	for(int i=0;i<NODE_WINDOWS;i++) wm->preview[i].reorder_from=(struct wlr_box){0};
	wm->reorder=(__typeof__(wm->reorder)){
		.active=true,.start=-1,.remaining=1,.flow_from=shift->flow_from,.strip_from=wm->strip_offset,
		.duration=FLOW_SHIFT_MS,.spring=true,
	};
	wlr_output_schedule_frame(wm->output);
	return true;
}

static void strip_reveal_window(struct nested *wm,struct xdg_view *view) {
	if(!view || view->slot<0 || wm->node_strip.width<=0) return;
	double offset=strip_goal(wm,view,wm->strip_offset);
	// Focus is not a press: keep the hovered card lifted unless the rail
	// scrolls and moves a different card under the cursor.
	if(offset!=wm->strip_offset) wm->strip_hover=0;
	wm->strip_offset=offset;
}

static void remember_focus(void *data, struct wlr_surface *surface) {
	struct nested *wm = data;
	if (!wm->domain_active) {
		return;
	}
	for (int i = 0; i < NODE_WINDOWS; ++i) {
		struct xdg_view *view = wm->slots[i];
		if (view != NULL && !view->minimized && view->toplevel->base->surface == surface) {
			if (wm->resize.view && wm->resize.view!=view) resize_cancel(wm);
			if(wm->focused!=view && !is_stage(wm)) strip_reveal_window(wm,view);
			if(wm->home_active) view->home_focused_at=++wm->focus_order;
			else view->focused_at=++wm->focus_order;
			bool restored=(is_flow(wm) || is_stage(wm)) && restore_group_for_focus(view);
			if(is_stage(wm)) {
				struct xdg_view *previous=wm->focused;
				wm->focused=view;
				if(restored && stage_same_unit(wm,previous,view)) {
					present_stage(wm);
				} else if(previous!=view) {
					if(view->opening.started) {
						present_stage(wm);
					} else if(wm->stage_painted && stage_same_unit(wm,previous,view)) {
						if(!wm->stage_flight_count) {
							strip_reveal_window(wm,view);
							place_view(previous);
							place_shared(view);
							wm->stage_painted=view;
						}
					} else {
						struct xdg_view *members[FLOW_GROUP_MAX];
						int count=stage_members(wm,view,members);
						for(int j=0;j<count;j++) stage_prime(members[j]);
						stage_begin_switch(wm);
					}
				}
			} else if(is_flow(wm)) {
				bool changed=wm->focused!=view;
				bool same_group=changed && view->group_id && wm->focused &&
					wm->focused->group_id==view->group_id && group_large(wm) &&
					group_visible(wm->focused) && group_visible(view);
				if(changed && wm->maximize.view!=view)maximize_finish(wm);
				wm->focused=view;
				present_flow(wm);
				if(changed && !same_group && wm->resize.view!=view)flow_focus(wm,view);
			} else if(wm->layout==FLOAT) {
				wlr_scene_node_raise_to_top(&view->frame->node);
			}
			return;
		}
	}
}

static struct xdg_view *best_view(struct nested *wm, bool visible_only) {
	if (wm->cleaning) {
		return NULL;
	}
	struct xdg_view *best = NULL;
	uint64_t best_at = 0;
	for (int i = 0; i < NODE_WINDOWS; ++i) {
		struct xdg_view *view = wm->slots[i];
		if (view == NULL || view->tree == NULL || view->minimized ||
				(visible_only && !view->frame->node.enabled)) {
			continue;
		}
		uint64_t at = wm->home_active ? view->home_focused_at : view->focused_at;
		if (at > best_at) {
			best = view;
			best_at = at;
		}
	}
	return best;
}

static struct wlr_surface *view_target(struct nested *wm) {
	struct xdg_view *best = is_stage(wm)?wm->focused:best_view(wm,true);
	return best == NULL ? NULL : best->toplevel->base->surface;
}

// --- Dock and slip -------------------------------------------------------
static void tree_opacity(struct wlr_scene_tree *tree,float opacity) {
	struct wlr_scene_node *node;
	// Disabled nodes too: a frame part can appear while its Node moves.
	wl_list_for_each(node,&tree->children,link) {
		if(node->type==WLR_SCENE_NODE_TREE) tree_opacity(wlr_scene_tree_from_node(node),opacity);
		else if(node->type==WLR_SCENE_NODE_BUFFER) wlr_scene_buffer_set_opacity(wlr_scene_buffer_from_node(node),opacity);
	}
}

static void node_leaving_drop(struct nested *wm,struct node_leaving *l) {
	if(!l->used) return;
	tree_opacity(l->tree,1);
	for(int i=0;i<l->count;i++) {
		struct xdg_view *view=l->views[i];
		wlr_scene_node_reparent(&view->frame->node,wm->app_tree);
		if(view->slot<0) wlr_scene_node_set_enabled(&view->frame->node,false);
	}
	node_contour_draw(&l->contour,(struct strip_box){0},0,1);
	l->count=0;
	l->used=false;
}

// A leaving Node that is shown again gets its frames back before they are
// placed, and the switch resumes from where it was drawn.
static void node_motion_reclaim(struct nested *wm) {
	for(int i=0;i<NODE_LEAVING;i++) {
		struct node_leaving *l=&wm->node_motion.leaving[i];
		bool shown=false;
		for(int j=0;l->used && j<l->count;j++) shown|=l->views[j]->slot>=0;
		if(!shown) continue;
		wm->node_motion.resume=l->layer;
		wm->node_motion.resumed=true;
		node_leaving_drop(wm,l);
	}
}

static void node_motion_forget(struct xdg_view *view) {
	for(int i=0;i<NODE_LEAVING;i++) {
		struct node_leaving *l=&view->wm->node_motion.leaving[i];
		for(int j=0;j<l->count;j++) {
			if(l->views[j]!=view) continue;
			tree_opacity(view->frame,1);
			wlr_scene_node_reparent(&view->frame->node,view->wm->app_tree);
			wlr_scene_node_set_enabled(&view->frame->node,false);
			memmove(l->views+j,l->views+j+1,sizeof(*l->views)*(size_t)(--l->count-j));
			return;
		}
	}
}

static void node_motion_settle(struct nested *wm) {
	__typeof__(wm->node_motion) *m=&wm->node_motion;
	if(!wm->hud_tree || !wm->app_tree) return;
	// The map surface can outlast the switch by a few frames; a Node covers it.
	wlr_scene_node_set_enabled(&wm->hud_tree->node,!node_view(wm));
	if(!m->active) return;
	m->active=m->waiting=false;
	for(int i=0;i<NODE_LEAVING;i++) node_leaving_drop(wm,&m->leaving[i]);
	const struct node_ship ship=m->in.ship;
	m->in=node_layer_rest();
	m->in.ship=ship;
	node_contour_draw(&m->contour,(struct strip_box){0},0,1);
	wlr_scene_node_set_position(&wm->app_tree->node,0,0);
	tree_opacity(wm->app_tree,1);
	tree_opacity(wm->hud_tree,1);
	wm->revealing=false;
	for(int i=0;i<wm->visible_count;i++) apply_view_clip(wm->slots[i]);
	if(wm->cleaning) return;
	nested_seat_refresh(wm->seat);
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

// Clip box for app pixels inside the contour, in the layer's own coordinates.
static struct wlr_box node_layer_clip(struct strip_box b,double open,int dx) {
	if(open<=0) return (struct wlr_box){0};
	const double inset=NODE_INSET*node_contour_ink(open);
	const int x=(int)round(b.x+inset),y=(int)round(b.y+inset);
	return (struct wlr_box){x-dx,y,(int)round(b.x+b.width-inset)-x,(int)round(b.y+b.height-inset)-y};
}

static void node_motion_draw(struct nested *wm,int64_t us) {
	__typeof__(wm->node_motion) *m=&wm->node_motion;
	const int w=wm->parent_window.width,h=wm->parent_window.height;
	const double scale=wm->output->scale;
	// Commits reset a surface's opacity, so set it for every frame.
	tree_opacity(wm->hud_tree,(float)node_tween_at(&m->hud,us));
	for(int i=0;i<NODE_LEAVING;i++) {
		struct node_leaving *l=&m->leaving[i];
		if(!l->used) continue;
		const double open=node_tween_at(&l->layer.open,us),alpha=node_tween_at(&l->layer.alpha,us);
		const int dx=(int)round(node_tween_at(&l->layer.x,us));
		const struct strip_box box=node_aperture(l->layer.ship,w,h,open);
		const struct wlr_box clip=node_layer_clip(box,open,dx);
		wlr_scene_node_set_position(&l->tree->node,dx,0);
		tree_opacity(l->tree,(float)alpha);
		for(int j=0;j<l->count;j++) {
			if(!l->views[j]->tree) continue;
			clip_view(l->views[j],open<1?&clip:NULL,l->framed);
			// Its menus belong to focus, which has already moved.
			wlr_scene_node_set_enabled(&l->views[j]->popups->node,false);
		}
		node_contour_draw(&l->contour,box,open>0 && open<1?alpha*node_contour_ink(open):0,scale);
	}
	if(m->home) return;
	const double open=node_tween_at(&m->in.open,us),alpha=node_tween_at(&m->in.alpha,us);
	const int dx=(int)round(node_tween_at(&m->in.x,us));
	const struct strip_box box=node_aperture(m->in.ship,w,h,open);
	wlr_scene_node_set_position(&wm->app_tree->node,dx,0);
	tree_opacity(wm->app_tree,(float)alpha);
	// A slip that has not started is only transparent, so the dock's cards stay.
	const bool clipped=open<1 && (!m->waiting || m->resumed || node_motion_deep(false,node_tween_at(&m->hud,us)));
	if(clipped || wm->revealing) {
		wm->revealing=clipped;
		wm->aperture=node_layer_clip(box,open,dx);
		for(int i=0;i<wm->visible_count;i++) apply_view_clip(wm->slots[i]);
	}
	node_contour_draw(&m->contour,box,open>0 && open<1?alpha*node_contour_ink(open):0,scale);
}

static struct node_leaving *node_leaving_newest(struct nested *wm) {
	struct node_leaving *newest=NULL;
	for(int i=0;i<NODE_LEAVING;i++) {
		struct node_leaving *l=&wm->node_motion.leaving[i];
		if(l->used && (!newest || l->serial>newest->serial)) newest=l;
	}
	return newest;
}

static void node_motion_launch(struct nested *wm,int64_t us,int direction) {
	__typeof__(wm->node_motion) *m=&wm->node_motion;
	struct node_leaving *out=node_leaving_newest(wm);
	m->waiting=false;
	node_motion_start(&m->hud,m->home?NULL:&m->in,out?&out->layer:NULL,us,direction,
		node_slip_reach(wm->parent_window.width));
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

// The Panel placed the ship for the switch that was just projected.
static void node_motion_anchor(struct nested *wm,bool home,struct node_ship ship,int order) {
	__typeof__(wm->node_motion) *m=&wm->node_motion;
	struct timespec now;
	const int direction=node_slip_direction(m->order,order);
	if(home==node_view(wm)) return; // An older switch; the current one follows.
	struct node_leaving *out=node_leaving_newest(wm);
	if(!home) m->order=order;
	// A late answer must not move an aperture that is already drawn.
	if(m->active && !m->waiting) return;
	if(!home) m->in.ship=ship;
	else if(m->active && out) out->layer.ship=ship;
	if(m->active && clock_gettime(CLOCK_MONOTONIC,&now)==0)
		node_motion_launch(wm,monotonic_us(now),direction);
}

static void node_motion_frame(struct nested *wm,struct timespec now) {
	__typeof__(wm->node_motion) *m=&wm->node_motion;
	if(!m->active) return;
	const int64_t us=monotonic_us(now);
	if(m->waiting) {
		if(!m->deadline) m->deadline=us+NODE_ANCHOR_WAIT_US;
		else if(us>=m->deadline) {
			// No answer. A depth move still has a sensible place to go; without
			// key order a slip has no side, so it only fades across.
			node_motion_launch(wm,us,0);
		}
	}
	bool done=!m->waiting && node_tween_done(&m->hud,us) && (m->home || node_layer_done(&m->in,us));
	for(int i=0;i<NODE_LEAVING;i++) {
		struct node_leaving *l=&m->leaving[i];
		if(!l->used || m->waiting || !node_layer_done(&l->layer,us)) {
			done&=!l->used;
			continue;
		}
		node_leaving_drop(wm,l);
	}
	if(done) {
		node_motion_settle(wm);
		return;
	}
	node_motion_draw(wm,us);
	wlr_output_schedule_frame(wm->output);
}

// What a view switch leaves behind, read before the next view is projected.
struct node_departure {
	struct xdg_view *views[NODE_WINDOWS];
	int count;
	bool moving, home, framed;
};
static struct node_departure node_departure_begin(struct nested *wm) {
	struct node_departure d={.home=!node_view(wm),.framed=view_has_frame(wm)};
	wm->node_motion.resumed=false;
	d.moving=wm->node_motion.enabled && wm->output && wm->domain_active && !wm->cleaning;
	if(!d.moving) {
		node_motion_settle(wm);
		return d;
	}
	// Finish window motion first: its images stand in for hidden frames.
	window_motion_cancel(wm);
	flow_reorder_finish(wm);
	maximize_finish(wm);
	tray_flights_clear(wm);
	if(wm->stage_flight_count) present_stage(wm);
	struct wlr_scene_node *node;
	// Scene order, so the leaving frames keep their stacking.
	wl_list_for_each(node,&wm->app_tree->children,link)
		for(int i=0;i<wm->visible_count;i++)
			if(node->enabled && node==&wm->slots[i]->frame->node) d.views[d.count++]=wm->slots[i];
	return d;
}

static void node_departure_finish(struct nested *wm,const struct node_departure *d) {
	__typeof__(wm->node_motion) *m=&wm->node_motion;
	const bool home=!node_view(wm);
	bool same=d->home && home;
	for(int i=0;i<d->count;i++) same|=d->views[i]->slot>=0;
	if(!d->moving || same) {
		// The shown view was projected again. A switch in progress goes on.
		if(!m->active) node_motion_settle(wm);
		return;
	}
	if(!m->active) {
		m->hud=node_tween_rest(d->home);
		for(int i=0;i<NODE_LEAVING;i++) node_leaving_drop(wm,&m->leaving[i]);
	}
	if(!d->home) {
		struct node_leaving *l=&m->leaving[0];
		for(int i=1;i<NODE_LEAVING && l->used;i++)
			if(!m->leaving[i].used || m->leaving[i].serial<l->serial) l=&m->leaving[i];
		node_leaving_drop(wm,l);
		l->used=true;
		l->serial=++m->serial;
		l->framed=d->framed;
		l->layer=m->in;
		if(!m->active) {
			l->layer=node_layer_rest();
			l->layer.ship=m->in.ship;
		}
		for(int i=0;i<d->count;i++) {
			struct xdg_view *view=d->views[i];
			if(!view->tree) continue;
			l->views[l->count++]=view;
			wlr_scene_node_reparent(&view->frame->node,l->tree);
			wlr_scene_node_set_enabled(&view->frame->node,true);
		}
		wlr_scene_node_place_below(&l->root->node,&wm->app_tree->node);
	}
	// Without an answer from the Panel, Home closes into the ship the Node
	// opened from, and a new Node opens from the center.
	const struct node_ship ship=m->in.ship;
	m->in=home?node_layer_rest():m->resumed?m->resume:node_layer_hidden();
	if(home) m->in.ship=ship;
	m->home=home;
	m->active=m->waiting=true;
	m->deadline=0;
	wm->revealing=false;
	wlr_scene_node_set_position(&wm->app_tree->node,0,0);
	wlr_scene_node_set_enabled(&wm->hud_tree->node,true);
	node_contour_draw(&m->contour,(struct strip_box){0},0,1);
	struct timespec now;
	if(clock_gettime(CLOCK_MONOTONIC,&now)==0) node_motion_draw(wm,monotonic_us(now));
	wlr_output_schedule_frame(wm->output);
}

static void clear_slots(struct nested *wm) {
	resize_cancel(wm);
	wm->reorder.active=false;
	maximize_finish(wm);
	tray_flights_clear(wm);
	wm->group_grab.source=wm->group_join.id=0;
	stage_flights_clear(wm);
	wm->stage_painted=NULL;
	wm->flow_sliding=false;
	wm->mode_slide_view=NULL;
	for (int i = 0; i < NODE_WINDOWS; ++i) {
		struct xdg_view *view = wm->slots[i];
		if (view != NULL) {
			wlr_scene_node_set_enabled(&view->frame->node, false);
			window_return_preview_hide(view->return_preview);
			view->slot = -1;
		}
		wm->slots[i] = NULL;
	}
	wm->visible_count = 0;
	wm->focused = NULL;
}

static void present_node(struct nested *wm,bool recenter,uint64_t preferred_group) {
	node_motion_reclaim(wm);
	struct xdg_view *selected = best_view(wm, false);
	struct xdg_view *top = selected;
	for(int i=0;!top && i<wm->visible_count;i++)
		if(!wm->slots[i]->minimized) top=wm->slots[i];
	wm->focused=selected;
	if (is_stage(wm)) {
		if(preferred_group) {
			struct xdg_view *survivor=NULL;
			uint64_t rank=0;
			for(int i=0;i<wm->visible_count;i++) {
				struct xdg_view *v=wm->slots[i];
				if(v->group_id!=preferred_group || v->minimized)continue;
				uint64_t at=wm->default_node_active?v->home_focused_at:v->focused_at;
				if(!survivor || at>rank) {survivor=v;rank=at;}
			}
			if(survivor) top=survivor;
		}
		wm->focused=top;
		if(top && top!=selected) {
			if(wm->default_node_active) top->home_focused_at=++wm->focus_order;
			else top->focused_at=++wm->focus_order;
		}
		present_stage(wm);
		return;
	}
	if (is_flow(wm)) {
		struct xdg_view *center=top;
		if(recenter && center && center->flowed_out) {
			center=NULL;
			for(int i=0;i<wm->visible_count;i++) if(!wm->slots[i]->minimized && !wm->slots[i]->flowed_out) {center=wm->slots[i];break;}
		}
		arrange_flow(wm,recenter?center:NULL);
		present_flow(wm);
		return;
	}
	for (int i = 0; i < wm->visible_count; ++i) {
		struct xdg_view *view = wm->slots[i];
		wlr_scene_node_set_enabled(&view->frame->node, !view->minimized && (wm->layout != STACK || view == top));
		place_view(view);
	}
	if (wm->layout == FLOAT && selected != NULL) {
		wlr_scene_node_raise_to_top(&selected->frame->node);
	}
}

static uint64_t *layout_order(struct xdg_view *view) {
	return view->wm->default_node_active?&view->home_order:&view->node_order;
}

static void project_ordered_view(struct xdg_view *slots[NODE_WINDOWS],int *count,struct xdg_view *view) {
	uint64_t *order=layout_order(view);
	if(!*order) *order=++view->wm->next_layout_order;
	int i=(*count)++;
	while(i>0 && *layout_order(slots[i-1])>*order) {
		slots[i]=slots[i-1];
		i--;
	}
	slots[i]=view;
}

// When windows leave or join the active Node, the tray keeps each card
// with its window. A closed window's card sinks and fades, then the gap
// closes; a new window's gap opens before its card fades in.
struct strip_departure { uint64_t ids[NODE_WINDOWS]; int count; };
static struct strip_departure strip_departure_begin(struct nested *wm) {
	struct strip_departure d={0};
	// A tray-only slide can restart from the drawn cards; a Flow reorder
	// that also moves desktop frames finishes first.
	if(!wm->strip_motion || !node_strip_active(wm) || (wm->reorder.active && !wm->reorder.strip_only)) return d;
	for(int i=0;i<wm->visible_count;i++) d.ids[i]=wm->preview[i].id;
	d.count=wm->visible_count;
	return d;
}
static int64_t strip_now_ms(void) {
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC,&now);
	return now.tv_sec*1000LL+now.tv_nsec/1000000;
}
static bool strip_id_listed(const uint64_t *ids,int count,uint64_t id) {
	for(int i=0;i<count;i++) if(ids[i]==id) return true;
	return false;
}
static void strip_departure_finish(struct nested *wm,const struct strip_departure *d) {
	if(!d->count || !node_strip_active(wm)) return;
	int count=wm->visible_count,from[NODE_WINDOWS];
	uint64_t ids[NODE_WINDOWS];
	for(int i=0;i<count;i++) ids[i]=wm->slots[i]->id;
	bool leaving=count==0 || flow_order_departure(d->ids,d->count,ids,count,from);
	bool arriving=!leaving && flow_order_arrival(d->ids,d->count,ids,count,from);
	if(!leaving && !arriving) return;
	const int64_t ms=strip_now_ms();
	__typeof__(wm->preview[0]) next[NODE_WINDOWS];
	bool used[NODE_WINDOWS]={0};
	for(int i=0;i<count;i++) if(from[i]>=0) {
		next[i]=wm->preview[from[i]];
		used[from[i]]=true;
	}
	// A new window takes a free tile, preferring one that is not fading out.
	for(int i=0;i<count;i++) if(arriving && from[i]<0) {
		int k=-1;
		for(int pass=0;pass<2 && k<0;pass++)
			for(int j=0;j<NODE_WINDOWS;j++)
				if(!used[j] && (pass || !wm->preview[j].leave_start_ms)) {k=j;break;}
		if(k<0) return;
		used[k]=true;
		__typeof__(wm->preview[0]) *p=&wm->preview[k];
		p->id=ids[i];
		p->reorder_from=(struct wlr_box){0};
		p->focus_ink=p->focus_from=p->focus_to=0;
		p->focus_start_ms=ms;
		p->attention_ink=p->attention_from=p->attention_to=tab_marked(wm->slots[i])!=NULL;
		p->attention_start_ms=ms;
		p->enter_start_ms=ms;
		p->leave_start_ms=0;
		p->park=p->park_from=p->park_to=strip_parked(wm->slots[i]);
		next[i]=*p;
	}
	for(int i=0,k=count;i<NODE_WINDOWS;i++) if(!used[i]) {
		next[k]=wm->preview[i];
		// Keep a departed window's last thumbnail until its card has left.
		if(leaving && next[k].id && strip_id_listed(d->ids,d->count,next[k].id) &&
				!strip_id_listed(ids,count,next[k].id) && next[k].painted.width>0) {
			next[k].leave_start_ms=ms;
			next[k].enter_start_ms=0;
			next[k].leave_image_y=next[k].image->node.y;
			next[k].leave_icon_y=next[k].icon->node.y;
		}
		k++;
	}
	memcpy(wm->preview,next,sizeof(next));
	for(int i=0;i<NODE_WINDOWS;i++)
		wlr_scene_node_raise_to_top(&wm->preview[i].ring->node.parent->node);
	wlr_scene_node_raise_to_top(&wm->strip_marker_tree->node);
	for(int i=0;i<count;i++) {
		if(!wm->preview[i].enter_start_ms || wm->preview[i].enter_start_ms!=ms)
			wm->preview[i].reorder_from=wm->preview[i].painted;
		wm->slots[i]->reorder_x=wm->slots[i]->reorder_y=0;
	}
	if(count>0) wm->reorder=(__typeof__(wm->reorder)){
		.active=true,.strip_only=true,.start=-1,.remaining=1,.flow_from=wm->flow_offset,.strip_from=wm->strip_offset,
		.delay=leaving?STRIP_LEAVE_MS:0,.duration=leaving?STRIP_CLOSE_MS:STRIP_ENTER_OPEN_MS,
	};
	if(wm->output) wlr_output_schedule_frame(wm->output);
}


// --- Same-app tabs -------------------------------------------------------
// Only a stack's open tab enters the layout, the tray and hit testing. It
// carries the frame's place and state, which move with the open tab.
static bool tab_show(struct nested *,struct xdg_view *);
static void tab_order(struct xdg_view *view) {
	*layout_order(view)=++view->wm->next_layout_order;
}

static void tab_hold_clear(struct nested *wm) {
	stage_scale_clear(&wm->tab_hold.sprite);
	wm->tab_hold.id=0;
}

static bool tab_hold_blocks(struct wlr_scene_buffer *buffer,double *x,double *y) {
	(void)buffer;(void)x;(void)y;
	return false;
}

// Only the app is held: the edge and the key guide belong to the frame, which
// shows the new tab at once.
static bool tab_hold_capture(struct xdg_view *from,struct wlr_scene_tree *parent) {
	struct nested *wm=from->wm;
	const bool framed=window_chrome_show(from->chrome,false);
	const bool held=flight_capture(wm,&wm->tab_hold.sprite,from,parent);
	if(framed) window_chrome_show(from->chrome,true);
	return held;
}

// Keep the app's picture while the tab that takes the frame over redraws.
static void tab_hold_start(struct xdg_view *from,struct xdg_view *to) {
	struct nested *wm=from->wm;
	if(from==to || !wm->output || wm->revealing || from->opening.started) return;
	struct stage_scale *sprite=&wm->tab_hold.sprite;
	if(sprite->tree && wm->tab_hold.id==from->id) {
		// A closing tab, or a quick second switch: its picture moves along.
		wlr_scene_node_reparent(&sprite->tree->node,to->frame);
	} else {
		tab_hold_clear(wm);
		int x,y;
		if(from->slot<0 || !from->mapped || !wlr_scene_node_coords(&from->frame->node,&x,&y) ||
				!tab_hold_capture(from,to->frame)) return;
	}
	for(int i=0;i<sprite->count;i++) sprite->layers[i].buffer->point_accepts_input=tab_hold_blocks;
	stage_scale_draw_box(sprite,(struct wlr_box){0,0,sprite->full.width,sprite->full.height});
	wm->tab_hold.id=to->id;
	wm->tab_hold.start=wm->tab_hold.redrawn=strip_now_ms();
	wm->tab_hold.redraws=0;
	wm->tab_hold.serial=to->toplevel->base->scheduled_serial;
}

static void tab_hold_redraw(struct xdg_view *view) {
	struct nested *wm=view->wm;
	if(wm->tab_hold.id!=view->id || !(view->toplevel->base->surface->current.committed&WLR_SURFACE_STATE_BUFFER)) return;
	wm->tab_hold.redraws++;
	wm->tab_hold.redrawn=strip_now_ms();
}

static void tab_hold_frame(struct nested *wm) {
	if(!wm->tab_hold.id) return;
	struct xdg_view *view=find_view(wm,wm->tab_hold.id);
	const struct wlr_box full=wm->tab_hold.sprite.full;
	const int64_t now=strip_now_ms();
	if(!view || view->slot<0 || !view->mapped || !view->frame->node.enabled ||
			view->placement.width!=full.width || view->placement.height!=full.height ||
			window_tab_settled(view->toplevel->base->current.configure_serial==view->toplevel->base->scheduled_serial,
				// A window that also got a new size needs one more redraw.
				wm->tab_hold.redraws-(view->toplevel->base->scheduled_serial!=wm->tab_hold.serial),now-wm->tab_hold.start,now-wm->tab_hold.redrawn)) {
		tab_hold_clear(wm);
		return;
	}
	if(view->chrome) window_chrome_cover(view->chrome,&wm->tab_hold.sprite.tree->node);
	else wlr_scene_node_raise_to_top(&wm->tab_hold.sprite.tree->node);
	// The covered window gets no frame callback from the scene.
	stage_prime(view);
	wlr_output_schedule_frame(wm->output);
}

static void tab_handoff(struct xdg_view *from,struct xdg_view *to) {
	struct nested *wm=from->wm;
	if(from==to) return;
	if(wm->resize.view==from) resize_cancel(wm);
	if(wm->maximize.view==from) maximize_finish(wm);
	if(wm->mode_slide_view==from) mode_slide_finish(wm);
	to->floating=from->floating;to->placement=from->placement;
	to->flow_base=from->flow_base;to->flow_unit=from->flow_unit;
	to->flow_width=from->flow_width;to->flow_height=from->flow_height;
	to->stage_width=from->stage_width;to->stage_height=from->stage_height;
	to->flowed_out=from->flowed_out;to->maximized=from->maximized;
	to->minimized=from->minimized && !to->focus_on_show;
	to->group_id=from->group_id;to->group_order=from->group_order;
	to->group_sx=from->group_sx;to->group_sy=from->group_sy;
	to->group_maximized=from->group_maximized;
	from->floating=(struct rect){0};
	from->flowed_out=from->maximized=from->minimized=from->group_maximized=false;
	from->group_id=from->group_order=0;
	from->deck.start=to->deck.start=0;
	media_handoff(from,to);
	uint64_t order=to->node_order;
	to->node_order=from->node_order;from->node_order=order;
	order=to->home_order;
	to->home_order=from->home_order;from->home_order=order;
	if(from->focused_at>to->focused_at) to->focused_at=from->focused_at;
	if(from->home_focused_at>to->home_focused_at) to->home_focused_at=from->home_focused_at;
	from->tab_open=false;to->tab_open=true;
	// The frame is already on screen: nothing unfolds and its card stays.
	to->opening_pending=false;
	to->opening.started=0;
	if(!to->icon.buffer) {
		__typeof__(to->icon) icon=to->icon;
		to->icon=from->icon;from->icon=icon;
	}
	if((!to->app_name || !*to->app_name) && from->app_name) {
		free(to->app_name);
		to->app_name=strdup(from->app_name);
	}
	for(int i=0;i<NODE_WINDOWS;i++) if(wm->preview[i].id==from->id) {
		// A window that joins by itself had a card, which leaves the tray.
		for(int j=0;j<NODE_WINDOWS;j++) if(wm->preview[j].id==to->id) wm->preview[j].id=UINT64_MAX;
		wm->preview[i].id=to->id;
		break;
	}
	if(wm->strip_focus.to==from->id) wm->strip_focus.to=to->id;
	if(wm->keys.id==from->id) {
		// The key tab belongs to the frame, so it stays up.
		if(from->chrome) window_chrome_keys(from->chrome,NULL,0);
		wm->keys.id=to->id;
	}
	if(wm->picker_focus_id==from->id) wm->picker_focus_id=to->id;
	if(wm->group_join.id==from->id) wm->group_join.id=to->id;
}

// Take a window out of its stack. The tab used last keeps the frame.
static void tab_leave(struct xdg_view *view) {
	if(!view->tab_id) return;
	if(view->tab_open) {
		struct xdg_view *best=NULL,*part;
		wl_list_for_each(part,&view->wm->views,link) {
			if(part==view || part->tab_id!=view->tab_id || !part->mapped) continue;
			if(!best || recent_rank(view->wm,part)>recent_rank(view->wm,best)) best=part;
		}
		if(best) {
			tab_hold_start(view,best);
			tab_handoff(view,best);
		}
	}
	view->tab_id=0;
	view->tab_open=false;
}

// Turn a Node's windows, in layout order, into its frames.
static int tabs_fold(struct nested *wm,struct xdg_view *list[NODE_WINDOWS],int n) {
	if(!wm->group_by_app || !view_has_frame(wm)) return n;
	struct xdg_view *view;
	// A tab that moved to another Node leaves its stack here.
	for(int i=0;i<n;i++) if(list[i]->tab_id) wl_list_for_each(view,&wm->views,link) {
		if(view->tab_id!=list[i]->tab_id) continue;
		bool here=false;
		for(int j=0;j<n;j++) here|=list[j]==view;
		if(!here) tab_leave(view);
	}
	struct window_tab t[NODE_WINDOWS];
	for(int i=0;i<n;i++) {
		struct xdg_view *v=list[i];
		const bool may=!v->tab_apart && !v->tab_rule;
		t[i]=(struct window_tab){.app=v->toplevel->app_id,.stack=v->tab_id,
			.rank=v->minimized?0:wm->home_active?v->home_focused_at:v->focused_at,
			.joins=may && !v->group_id,.hosts=may,.placed=v->group_id!=0,
			.open=v->tab_open,.wants=v->focus_on_show};
	}
	window_tabs_join(t,n,&wm->next_tab_id);
	bool hidden[NODE_WINDOWS]={0},done[NODE_WINDOWS]={0};
	for(int i=0;i<n;i++) {
		list[i]->tab_id=t[i].stack;
		if(!t[i].stack || done[i]) continue;
		int frame;
		const int open=window_tabs_open(t,n,t[i].stack,&frame);
		tab_hold_start(list[frame],list[open]);
		tab_handoff(list[frame],list[open]);
		for(int j=0;j<n;j++) if(t[j].stack==t[i].stack) {
			struct xdg_view *v=list[j],*front=list[open];
			done[j]=true;
			hidden[j]=j!=open;
			v->tab_open=j==open;
			if(!hidden[j]) continue;
			v->minimized=false;
			if(v->focused_at>front->focused_at) front->focused_at=v->focused_at;
			if(v->home_focused_at>front->home_focused_at) front->home_focused_at=v->home_focused_at;
		}
	}
	// The app's only window here starts afresh.
	for(int i=0;i<n;i++) if(list[i]->tab_apart) {
		bool other=false;
		for(int j=0;j<n;j++) other|=j!=i && window_tab_same_app(&t[i],&t[j]);
		if(!other) list[i]->tab_apart=false;
	}
	// The open tab may have taken over another window's place in the order.
	struct xdg_view *kept[NODE_WINDOWS]={0};
	int count=0;
	for(int i=0;i<n;i++) if(!hidden[i]) project_ordered_view(kept,&count,list[i]);
	memcpy(list,kept,sizeof(kept));
	return count;
}

static void tabs_paint(struct nested *wm) {
	for(int i=0;i<wm->visible_count;i++) if(wm->slots[i]->tab_id) place_view(wm->slots[i]);
}

static void project_home(struct nested *wm,bool recenter) {
	if(!wm->default_node_active) { clear_slots(wm); return; }
	struct xdg_view *next[NODE_WINDOWS]={0},*view,*previous=wm->focused;
	uint64_t group=previous?previous->group_id:0;
	int count=0;
	wl_list_for_each(view,&wm->views,link) {
		if(view->mapped && !view->dialog && !view->assigned && view->tree) {
			project_ordered_view(next,&count,view);
			if(count==NODE_WINDOWS)break;
		}
	}
	count=tabs_fold(wm,next,count);
	if(count==wm->visible_count && !memcmp(next,wm->slots,sizeof(next))) {
		if(recenter) present_node(wm,true,0);
		return;
	}
	struct strip_departure departure=strip_departure_begin(wm);
	clear_slots(wm);
	wm->visible_count=count;
	for(int i=0;i<count;++i) {
		wm->slots[i]=next[i];next[i]->slot=i;
	}
	// Preserve Inbox's initial focus when its first window appears.
	if(!best_view(wm,false))
		for(int i=0;i<count;i++) if(!next[i]->minimized) {
			next[i]->home_focused_at=++wm->focus_order;
			break;
		}
	present_node(wm,recenter,previous && previous->slot<0?group:0);
	strip_departure_finish(wm,&departure);
}

static void refresh_home(struct nested *wm) {
	struct xdg_view *old[NODE_WINDOWS],*previous=wm->focused;
	memcpy(old,wm->slots,sizeof(old));
	project_home(wm,false);
	struct wlr_surface *target=view_target(wm);
	for(int i=0;i<NODE_WINDOWS;++i)
		if(old[i] && old[i]->slot<0)
			nested_seat_forget(wm->seat,old[i]->toplevel->base->surface,target);
	if(!previous && target)nested_seat_switch(wm->seat,target);
	if(wm->drag && wm->drag->slot<0)wm->drag=NULL;
	refresh_blank_shell(wm);
	nested_seat_refresh(wm->seat);
	focus_shown_view(wm);
	tabs_paint(wm);
}

static uint64_t domain_number(char *token) {
	if (token == NULL || *token == '\0') {
		return 0;
	}
	for (char *p = token; *p != '\0'; ++p) {
		if (*p < '0' || *p > '9') {
			return 0;
		}
	}
	errno = 0;
	uintmax_t value = strtoumax(token, NULL, 10);
	return errno == 0 && value <= UINT64_MAX ? (uint64_t)value : 0;
}

static bool read_members(char **tail, struct domain_member members[NODE_WINDOWS]) {
	for (int i = 0; i < NODE_WINDOWS; ++i) {
		char *id = strtok_r(NULL, " ", tail);
		if (id == NULL) {
			return true;
		}
		members[i].id = domain_number(id);
		members[i].epoch = domain_number(strtok_r(NULL, " ", tail));
		if (members[i].id == 0 || members[i].epoch == 0) {
			return false;
		}
		for (int j = 0; j < i; ++j) {
			if (members[i].id == members[j].id) {
				return false;
			}
		}
	}
	return strtok_r(NULL, " ", tail) == NULL;
}

static bool read_layout(const char *value, enum node_layout *layout) {
	if (value == NULL) {
		return false;
	}
	if (strcmp(value,"flow")==0) {
		*layout=FLOW;
	} else if (strcmp(value,"flow-horizontal")==0) {
		*layout=FLOW_HORIZONTAL;
	} else if (strcmp(value,"flow-vertical")==0) {
		*layout=FLOW_VERTICAL;
	} else if (strcmp(value,"stage")==0) {
		*layout=STAGE;
	} else if (strcmp(value, "tiling") == 0) {
		*layout = TILING;
	} else if (strcmp(value, "stack") == 0) {
		*layout = STACK;
	} else if (strcmp(value, "float") == 0) {
		*layout = FLOAT;
	} else {
		return false;
	}
	return true;
}

// Group membership belongs to toplevels, even while minimized, temporarily
// unmapped, or outside the selected Node. Detach on close or reassignment.
static void group_detach(struct xdg_view *view) {
	uint64_t id=view->group_id;
	if(!id)return;
	struct nested *wm=view->wm;
	if(wm->resize.divider!=GROUP_DIVIDER_NONE && wm->resize.view->group_id==id) resize_cancel(wm);
	view->group_id=view->group_order=0;
	view->group_maximized=false;
	struct xdg_view *only=NULL,*part;
	wl_list_for_each(part,&view->wm->views,link) {
		if(part->group_id!=id)continue;
		if(only)return;
		only=part;
	}
	if(only) {
		only->group_id=only->group_order=0;
		only->group_maximized=false;
	}
}

static void tab_leave(struct xdg_view *);
static void reset_node_geometry(struct xdg_view *view) {
	tab_leave(view);
	view->tab_apart=false;
	group_detach(view);
	view->floating=(struct rect){0};
	view->flowed_out=view->maximized=false;
	// The first membership of a rule-matched window starts as a Float.
	view->flowed_out=view->rule_float;
	view->rule_float=false;
	view->flow_width=view->flow_height=0;
	view->stage_width=view->stage_height=0;
}

static void project_named(struct nested *wm, const struct domain_member members[NODE_WINDOWS],bool recenter) {
	struct xdg_view *previous=wm->focused;
	uint64_t group=previous?previous->group_id:0;
	struct xdg_view *next[NODE_WINDOWS]={0};
	int count=0;
	if (members != wm->members) {
		memcpy(wm->members, members, sizeof(wm->members));
	}
	for (int i = 0; i < NODE_WINDOWS && members[i].id != 0; ++i) {
		struct xdg_view *view = find_view(wm, members[i].id);
		if (view == NULL || view->dialog) {
			continue;
		}
		if (view->epoch != members[i].epoch) {
			view->epoch = members[i].epoch;
			view->focused_at = 0;
			view->node_order = 0;
			reset_node_geometry(view);
		}
		if(!view->node_order) view->node_order=++wm->next_layout_order;
		if(view->muster_width) {
			view->flow_width=view->muster_width;view->flow_height=view->muster_height;
			view->muster_width=view->muster_height=0;
		}
		if (view->mapped && view->tree != NULL) {
			project_ordered_view(next,&count,view);
		}
	}
	count=tabs_fold(wm,next,count);
	struct strip_departure departure=strip_departure_begin(wm);
	clear_slots(wm);
	wm->visible_count=count;
	for(int i=0;i<count;i++) {
		wm->slots[i]=next[i];
		next[i]->slot=i;
	}
	present_node(wm,recenter,previous && previous->slot<0?group:0);
	strip_departure_finish(wm,&departure);
}

// Rank one requested window first before a view is projected, so the
// projection centers and focuses it directly. A named target must be in the
// member list (desktopd resolved it); an Inbox target must be unassigned.
// Anything else keeps the normal focus restore.
static struct xdg_view *prefer_window(struct nested *wm,uint64_t target,
		const struct domain_member members[NODE_WINDOWS]) {
	struct xdg_view *view=find_view(wm,target);
	if(!view || !view->mapped || !view->tree) return NULL;
	if(!members) {
		if(view->assigned) return NULL;
		view->home_focused_at=++wm->focus_order;
		// The projection opens this tab; the view switch drops the claim.
		if(wm->group_by_app) view->focus_on_show=true;
		return view;
	}
	for(int i=0;i<NODE_WINDOWS && members[i].id;i++) {
		if(members[i].id!=target) continue;
		if(view->epoch!=members[i].epoch) {
			// Match project_named's reset for a new membership epoch.
			view->epoch=members[i].epoch;
			view->node_order=0;
			reset_node_geometry(view);
		}
		view->focused_at=++wm->focus_order;
		if(wm->group_by_app) view->focus_on_show=true;
		return view;
	}
	return NULL;
}

// A minimized target is not eligible for the projection's best view;
// restore it through the normal preview-focus path once it has a slot.
static void focus_preferred(struct nested *wm,struct xdg_view *view) {
	if(!view || view->slot<0 || view==wm->focused) return;
	strip_focus_view(wm,view);
	if(!wm->node_motion.active) return;
	// The Node itself is arriving; its window does not also fly from a card.
	tray_flights_clear(wm);
	if(wm->stage_flight_count) present_stage(wm);
}

static void refresh_named(struct nested *wm, const struct domain_member members[NODE_WINDOWS]) {
	struct xdg_view *old[NODE_WINDOWS],*previous=wm->focused;
	memcpy(old, wm->slots, sizeof(old));
	project_named(wm, members,false);
	struct wlr_surface *fallback = view_target(wm);
	if (fallback==NULL)
		for (int i=0;i<wm->visible_count;i++) if(wm->slots[i]->frame->node.enabled) {
			fallback=wm->slots[i]->toplevel->base->surface;
			break;
		}
	if (is_flow(wm) && previous && previous->slot<0 && fallback && !wm->focused)
		remember_focus(wm,fallback);
	for (int i = 0; i < NODE_WINDOWS; ++i) {
		if (old[i] != NULL && (old[i]->slot < 0 || !old[i]->frame->node.enabled)) {
			nested_seat_forget(wm->seat, old[i]->toplevel->base->surface, fallback);
		}
	}
	if (wm->drag != NULL && wm->drag->slot < 0) {
		wm->drag = NULL;
	}
	nested_seat_refresh(wm->seat);
	focus_shown_view(wm);
	tabs_paint(wm);
}

static void strip_focus_view(struct nested *wm,struct xdg_view *v) {
	if(!v || v->slot<0 || !v->mapped || wm->revealing) return;
	struct wlr_surface *surface=v->toplevel->base->surface;
	struct xdg_view *restoring[FLOW_GROUP_MAX]={0};
	struct wlr_box anchors[FLOW_GROUP_MAX]={0};
	double from[FLOW_GROUP_MAX]={0};
	bool expand_stage=false;
	int n=0;
	struct flow_shift shift={0};
	if(v->minimized) {
		shift=flow_shift_begin(wm);
		expand_stage=is_stage(wm) && stage_same_unit(wm,wm->focused,v);
		n=group_members(wm,v,restoring,false);
		if(n<2) {restoring[0]=v;n=1;}
		for(int j=0;j<n;j++) from[j]=tray_flight_amount(wm,restoring[j],0);
		tray_flights_clear(wm);
		for(int j=0;j<n;j++) {
			if(!restoring[j]->minimized)continue;
			anchors[j]=tray_flight_anchor(wm,restoring[j]);
			restoring[j]->minimized=false;
			if(restoring[j]!=v)stage_prime(restoring[j]);
		}
		v->minimized=false;
		if(!is_stage(wm)) {
			arrange_flow(wm,v);
			wlr_scene_node_set_enabled(&v->frame->node,true);
			place_view(v);
			stage_prime(v);
		}
	}
	remember_focus(wm,surface);
	if(named_view(wm) && wm->layout==STACK) project_named(wm,wm->members,false);
	else wm->focused=v;
	if(expand_stage) present_stage(wm);
	if(flow_shift_finish(wm,&shift)) present_flow(wm);
	nested_seat_switch(wm->seat,surface);
	if((is_flow(wm) || is_stage(wm)) && !wm->stage_flight_count)
		for(int j=0;j<n;j++) if(anchors[j].width>0)
			tray_flight_start(wm,restoring[j],j,true,anchors[j],from[j]);
	wlr_output_schedule_frame(wm->output);
}

// A newly mapped window takes keyboard focus the first time it appears in
// the live view. A view switch drops the claim: a window that landed in a
// hidden Inbox doesn't steal focus later.
static void focus_shown_view(struct nested *wm) {
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *v=wm->slots[i];
		if(!v->focus_on_show || !v->mapped || v->minimized) continue;
		v->focus_on_show=false;
		if(v->opening_pending && window_motion_allowed(wm) && !window_stage_closing(wm)) {
			v->opening.started=-1;
			v->opening.progress=v->opening.from;
		}
		v->opening_pending=false;
		strip_focus_view(wm,v);
		if(v->opening.started) {
			apply_view_clip(v);
			nested_seat_refresh(wm->seat);
		}
		return;
	}
}

static bool group_can_join(struct nested *wm,struct xdg_view *source,struct xdg_view *target) {
	if(!group_large(wm) || wm->revealing || !source || !target || source==target ||
		source->slot<0 || target->slot<0 || !group_visible(target) || target->maximized || target->flowed_out ||
		!source->mapped || source->minimized || source->maximized ||
		(source->group_id && source->group_id==target->group_id))return false;
	struct xdg_view *old[FLOW_GROUP_MAX];
	return group_members(wm,target,old,false)<FLOW_GROUP_MAX;
}

static void group_join_views(struct nested *wm,struct xdg_view *source,struct xdg_view *target,struct rect from) {
	if(is_stage(wm)) tray_flights_clear(wm);
	group_detach(source);
	struct xdg_view *old[FLOW_GROUP_MAX];
	int n=group_members(wm,target,old,false);
	if(n<1) {
		target->group_id=++wm->next_group_id;
		target->group_order=++wm->next_group_order;
		target->group_sx=60;target->group_sy=50;
	}
	source->group_id=target->group_id;
	source->group_order=++wm->next_group_order;
	source->group_sx=target->group_sx;source->group_sy=target->group_sy;
	source->flowed_out=false;
	if(is_stage(wm)) {
		stage_flights_clear(wm);
		wm->stage_painted=NULL;
		bool already_focused=wm->focused==source;
		strip_focus_view(wm,source);
		if(already_focused) present_stage(wm);
		nested_seat_refresh(wm->seat);
	} else {
		arrange_flow(wm,source);
		strip_focus_view(wm,source);
		if(wm->strip_motion) wm->group_join=(__typeof__(wm->group_join)){source->id,-1,from};
	}
	wlr_output_schedule_frame(wm->output);
}

enum { BEAM_BEGIN, BEAM_MOVE, BEAM_DROP, BEAM_CANCEL, BEAM_LIFT=8 };
static void beam_send(struct nested *wm,uint32_t phase,uint64_t id,double x,double y) {
	if(!wm->map_pointer ||
		wl_resource_get_version(wm->map_pointer)<MOTHERSHIP_MAP_POINTER_V1_BEAM_SINCE_VERSION) return;
	mothership_map_pointer_v1_send_beam(wm->map_pointer,phase,id>>32,(uint32_t)id,(int)round(x),(int)round(y));
}


static void tabs_refresh(struct nested *wm) {
	if(wm->cleaning) return;
	if(wm->home_active) refresh_home(wm);
	else if(named_view(wm)) refresh_named(wm,wm->members);
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

// Show a window of this Node, opening its tab when another one is open.
static bool tab_show(struct nested *wm,struct xdg_view *view) {
	struct xdg_view *front=tab_front(view);
	if(!view->mapped || front->slot<0 || wm->revealing) return false;
	if(front==view) {strip_focus_view(wm,view);return true;}
	view->focus_on_show=true;
	tabs_refresh(wm);
	return true;
}

// Another frame of the same app in this Node that may take this window: the
// one used last, or the one under a point.
static bool tab_accepts(struct xdg_view *source,struct xdg_view *target) {
	return source->wm->group_by_app && target && target->slot>=0 && target!=tab_front(source) &&
		!source->tab_rule && !target->tab_rule && source->toplevel->app_id && *source->toplevel->app_id &&
		target->toplevel->app_id && strcmp(source->toplevel->app_id,target->toplevel->app_id)==0;
}
static struct xdg_view *tab_target(struct xdg_view *source) {
	struct nested *wm=source->wm;
	struct xdg_view *best=NULL;
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *v=wm->slots[i];
		if(tab_accepts(source,v) && (!best || recent_rank(wm,v)>recent_rank(wm,best))) best=v;
	}
	return best;
}
static bool tab_can_join(struct xdg_view *view) {
	return view && view->slot>=0 && view_has_frame(view->wm) && tab_target(view);
}
static struct xdg_view *tab_row_at(struct nested *wm,struct xdg_view *source,double x,double y) {
	struct nested_hit hit=hit_view(wm,x,y);
	struct xdg_view *v=hit.pip?NULL:hit.decoration;
	if(!v || v->slot<0 || hit.chrome_action==WINDOW_CHROME_RETURN_MAXIMIZED ||
			y<v->placement.y+v->placement.height-v->content_bottom) return NULL;
	return v==tab_front(source) || tab_accepts(source,v)?v:NULL;
}

// Source, or the whole frame it shows, joins target's frame.
static void tab_join(struct nested *wm,struct xdg_view *source,struct xdg_view *target,bool whole) {
	struct xdg_view *stack[NODE_WINDOWS];
	int n=whole?tab_members(source,stack):0;
	if(!tab_accepts(source,target)) return;
	group_detach(source);
	if(!n) {tab_leave(source);stack[0]=source;n=1;}
	if(!target->tab_id) {target->tab_id=++wm->next_tab_id;target->tab_open=true;}
	target->tab_apart=false;
	for(int i=0;i<n;i++) {
		stack[i]->tab_id=target->tab_id;
		stack[i]->tab_open=stack[i]->tab_apart=false;
	}
	source->focus_on_show=true;
	tabs_refresh(wm);
}

// Give one tab its own frame, next to the one it leaves.
static void tab_separate(struct nested *wm,struct xdg_view *view) {
	struct xdg_view *stack[NODE_WINDOWS],*old=tab_front(view);
	if(old->slot<0 || !tab_members(view,stack)) return;
	tab_leave(view);
	struct xdg_view *front=NULL;
	for(int i=0;i<NODE_WINDOWS && !front;i++) if(stack[i]!=view) front=tab_front(stack[i]);
	view->tab_apart=true;
	view->minimized=false;
	view->focus_on_show=true;
	for(int i=0;i<wm->visible_count;i++) {
		if(wm->slots[i]!=old) {tab_order(wm->slots[i]);continue;}
		tab_order(front);
		tab_order(view);
	}
	tabs_refresh(wm);
}

static void tabs_enable(struct nested *wm,bool on) {
	if(wm->group_by_app==on) return;
	wm->group_by_app=on;
	if(!on) {
		// Released tabs follow the frame they shared.
		for(int i=0;i<wm->visible_count;i++) {
			struct xdg_view *stack[NODE_WINDOWS],*front=wm->slots[i];
			const int n=tab_members(front,stack);
			tab_order(front);
			for(int j=0;j<n;j++) if(stack[j]!=front) tab_order(stack[j]);
		}
		struct xdg_view *view;
		wl_list_for_each(view,&wm->views,link) {
			view->tab_id=0;
			view->tab_open=view->tab_apart=false;
		}
	}
	tabs_refresh(wm);
}

// A window that changed its app ID no longer belongs to its stack.
static void tabs_app_changed(struct xdg_view *view) {
	struct nested *wm=view->wm;
	if(!wm->group_by_app || !view->mapped || view->dialog) return;
	const bool here=tab_front(view)->slot>=0;
	tab_leave(view);
	if(here) tabs_refresh(wm);
}

static void tab_drag_start(struct nested *wm,struct xdg_view *frame,double x,double y) {
	struct xdg_view *stack[NODE_WINDOWS];
	const int n=tab_members(frame,stack);
	const int i=window_chrome_tab_at(frame->chrome,x-frame->placement.x,y-frame->placement.y);
	if(i<0 || i>=n) return;
	wm->tab_grab=(__typeof__(wm->tab_grab)){.tab=stack[i]->id,.over=frame->id,.x=x,.y=y,.from_x=x,.from_y=y,
		.close=window_chrome_tab_close_at(frame->chrome,x-frame->placement.x,y-frame->placement.y)};
}

static void tab_drag_update(struct nested *wm,enum nested_move_phase phase,double x,double y) {
	struct xdg_view *view=find_view(wm,wm->tab_grab.tab),*front=view?tab_front(view):NULL;
	if(phase==MOVE_CANCEL || !view || !view->mapped || front->slot<0) {
		wm->tab_grab.tab=0;
		if(wm->output) wlr_output_schedule_frame(wm->output);
		return;
	}
	wm->tab_grab.x=x;wm->tab_grab.y=y;
	wm->tab_grab.moved|=hypot(x-wm->tab_grab.from_x,y-wm->tab_grab.from_y)>=6.;
	struct xdg_view *over=wm->tab_grab.moved?tab_row_at(wm,view,x,y):front;
	wm->tab_grab.over=over?over->id:0;
	if(phase==MOVE_DROP) {
		wm->tab_grab.tab=0;
		if(!wm->tab_grab.moved && wm->tab_grab.close) request_window_close(view);
		else if(!wm->tab_grab.moved) tab_show(wm,view);
		else if(over && over!=front) tab_join(wm,view,over,false);
		else if(!over) tab_separate(wm,view);
	}
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

// Meta+` steps through the focused frame's tabs, Meta+T separates the open
// one or joins a separate window. Without tabs the keys reach the app.
static bool tab_key(void *data,int step) {
	struct nested *wm=data;
	struct xdg_view *stack[NODE_WINDOWS],*view=wm->focused;
	if(!view || view->slot<0 || !view_has_frame(wm) || wm->revealing) return false;
	const int n=tab_members(view,stack);
	if(!step) {
		if(n) tab_separate(wm,view);
		else {
			struct xdg_view *target=tab_target(view);
			if(!target) return false;
			tab_join(wm,view,target,true);
		}
		return true;
	}
	for(int i=0;i<n;i++) if(stack[i]==view) {
		tab_show(wm,stack[(i+step+n)%n]);
		return true;
	}
	return false;
}

static void group_drag_update(struct nested *wm,enum nested_move_phase phase,double x,double y) {
	struct xdg_view *source=find_view(wm,wm->group_grab.source);
	if(phase==MOVE_CANCEL || !source || source->slot<0 ||
			(!group_large(wm) && !wm->group_grab.tray && !tab_can_join(source))) {
		if(wm->group_grab.beam) beam_send(wm,BEAM_CANCEL,wm->group_grab.source,x,y);
		wm->group_grab.source=wm->group_grab.target=0;wm->group_grab.beam=false;wm->drag=NULL;
		if(wm->output)wlr_output_schedule_frame(wm->output);
		return;
	}
	wm->group_grab.x=x;wm->group_grab.y=y;
	wm->group_grab.moved|=hypot(x-wm->group_grab.from_x,y-wm->group_grab.from_y)>=6.;
	// Tractor beam: a tray card lifted above the rail targets another Node.
	bool beam=wm->group_grab.tray && wm->group_grab.moved && y<wm->node_strip.y-BEAM_LIFT;
	if(beam!=wm->group_grab.beam) {
		wm->group_grab.beam=beam;
		if(beam) {
			int i=source->slot;
			beam_send(wm,BEAM_BEGIN,source->id,(wm->preview[i].painted_left+wm->preview[i].painted_right)/2.,
				wm->preview[i].painted_top);
		} else beam_send(wm,BEAM_CANCEL,source->id,x,y);
	}
	if(beam) {
		if(phase==MOVE_DROP) {
			// The shell decides the destination and submits the assignment.
			beam_send(wm,BEAM_DROP,source->id,x,y);
			wm->group_grab.source=wm->group_grab.target=0;wm->group_grab.beam=false;wm->drag=NULL;
		} else beam_send(wm,BEAM_MOVE,source->id,x,y);
		wm->group_grab.target=0;
		wlr_output_schedule_frame(wm->output);
		return;
	}
	struct xdg_view *target=NULL;
	// The lower edge of a frame of the same app takes the window as a tab.
	struct xdg_view *tabs=wm->group_grab.moved && !wm->group_grab.tray?tab_row_at(wm,source,x,y):NULL;
	wm->group_grab.tabs=tabs?tabs->id:0;
	if(phase==MOVE_DROP && tabs) {
		wm->group_grab.source=wm->group_grab.target=wm->group_grab.tabs=0;
		wm->drag=NULL;
		tab_join(wm,source,tabs,true);
		return;
	}
	if(wm->group_grab.moved && group_large(wm) && !tabs) {
		if(wm->group_grab.tray) target=strip_hit(wm,x,y);
		else {
			struct nested_hit hit=hit_view(wm,x,y);
			for(int i=0;i<wm->visible_count;i++)
				if(wm->slots[i]->toplevel->base->surface==hit.toplevel) {target=wm->slots[i];break;}
		}
		if(!group_can_join(wm,source,target))target=NULL;
	}
	uint64_t id=target?target->id:0;
	int64_t now=group_ms();
	if(id!=wm->group_grab.target) {
		wm->group_grab.target=id;
		wm->group_grab.since=now;
	}
	if(phase==MOVE_DROP) {
		bool moved=wm->group_grab.moved;
		bool tray=wm->group_grab.tray;
		bool join=target && now-wm->group_grab.since>=300;
		struct rect from=source->placement;
		if(tray || from.width<=0 || from.height<=0) {
			int ow=wm->parent_window.width,oh=wm->parent_window.height;
			from.width=clamp_int(ow/5,120,380);from.height=clamp_int(oh/5,80,230);
			from.x=clamp_int(x-from.width/2,0,ow-from.width);
			from.y=clamp_int(y-from.height/2,0,oh-from.height);
		} else {
			from.x+=x-wm->group_grab.from_x;
			from.y+=y-wm->group_grab.from_y;
		}
		wm->group_grab.source=wm->group_grab.target=0;
		wm->drag=NULL;
		if(join)group_join_views(wm,source,target,from);
		else if(!moved && (wm->focused!=source || source->minimized)) strip_focus_view(wm,source);
		// Clicking the focused tray card minimizes it, or its group in Flow.
		else if(!moved && tray &&
				!request_view_minimize(source,false)) request_view_minimize(source,true);
	}
	wlr_output_schedule_frame(wm->output);
}

static void group_frame(struct nested *wm,struct timespec now) {
	if(!wm->group_grab.source && !wm->group_join.id && !wm->tab_grab.tab &&
		!wm->group_ghost->node.enabled && !wm->group_marks[0]->node.enabled) return;
	struct wlr_box lane={0,0,wm->parent_window.width,wm->parent_window.height};
	int64_t ms=now.tv_sec*1000LL+now.tv_nsec/1000000;
	bool ghost=false,outline=false,advance=false;
	struct xdg_view *drag=find_view(wm,wm->group_grab.source);
	struct xdg_view *joining=find_view(wm,wm->group_join.id);
	struct xdg_view *tab=find_view(wm,wm->tab_grab.tab);
	struct xdg_view *row=find_view(wm,wm->tab_grab.tab?wm->tab_grab.over:wm->group_grab.source?wm->group_grab.tabs:0);
	if(tab && wm->tab_grab.moved && !wm->revealing) {
		// Off its frame, the tab is a small picture of its window.
		if(row!=tab_front(tab)) {
			const struct wlr_surface *s=tab->toplevel->base->surface;
			const double ratio=s->current.width>0 && s->current.height>0?(double)s->current.width/s->current.height:1.6;
			const int w=clamp_int(lane.width/6,160,280),h=clamp_int((int)(w/ratio),60,w);
			ghost=strip_image(wm->group_ghost,tab,&lane,clamp_int((int)wm->tab_grab.x-w/2,0,lane.width-w),
				clamp_int((int)wm->tab_grab.y-h-12,0,lane.height-h),w,h);
			if(ghost) wlr_scene_buffer_set_opacity(wm->group_ghost,.86);
		} else row=NULL;
	}
	if(row && row->slot>=0) {
		const struct rect r=row->placement;
		outline=true;
		strip_focus_marks(wm->group_marks,&lane,r.x,r.y+r.height-row->content_bottom,r.width,row->content_bottom,1);
	} else if(tab) {
	} else if((group_large(wm) || wm->group_grab.beam) && !wm->revealing && drag && drag->slot>=0 && wm->group_grab.moved) {
		if(wm->group_grab.tray) {
			const struct rect *from=&wm->group_grab.pickup;
			if(!wm->group_grab.pickup_started)wm->group_grab.pickup_started=ms;
			double scale=fmin(66./from->width,38./from->height);
			int width=fmax(1,round(from->width*scale));
			int height=fmax(1,round(from->height*scale));
			double t=wm->strip_motion?fmin(1.,(ms-wm->group_grab.pickup_started)/120.):1.;
			double eased=stage_ease(t);
			int w=preview_mix(from->width,width,eased),h=preview_mix(from->height,height,eased);
			// Ease the grab offset while following the pointer on every frame.
			int x=clamp_int(round(wm->group_grab.x)+preview_mix(from->x,12,eased),0,lane.width-w);
			int y=clamp_int(round(wm->group_grab.y)+preview_mix(from->y,-height-12,eased),0,lane.height-h);
			ghost=strip_image(wm->group_ghost,drag,&lane,x,y,w,h);
			if(ghost)wlr_scene_buffer_set_opacity(wm->group_ghost,1-.18*eased);
			advance=t<1;
		}
		struct xdg_view *target=find_view(wm,wm->group_grab.target);
		if(group_can_join(wm,drag,target)) {
			bool ready=ms-wm->group_grab.since>=300;
			struct rect r=target->placement;
			if(wm->group_grab.tray) {
				int i=target->slot;
				r=(struct rect){wm->preview[i].painted_left,wm->preview[i].painted_top,
					wm->preview[i].painted_right-wm->preview[i].painted_left,wm->preview[i].painted_height};
			}
			outline=r.width>0 && r.height>0;
			if(outline) strip_focus_marks(wm->group_marks,&lane,r.x,r.y,r.width,r.height,ready?1.:.3);
			advance|=!ready;
		}
	} else if(group_large(wm) && !wm->revealing && joining && joining->slot>=0 && group_visible(joining)) {
		if(wm->group_join.started<0)wm->group_join.started=ms;
		double t=fmin(1.,(ms-wm->group_join.started)/235.);
		const double e=stage_ease(t);
		struct rect a=wm->group_join.from,b=joining->placement;
		struct rect r={preview_mix(a.x,b.x,e),preview_mix(a.y,b.y,e),
			preview_mix(a.width,b.width,e),preview_mix(a.height,b.height,e)};
		if(t<1 && r.y>=0 && r.y+r.height<=lane.height) {
			ghost=strip_image(wm->group_ghost,joining,&lane,r.x,r.y,r.width,r.height);
			if(ghost)wlr_scene_buffer_set_opacity(wm->group_ghost,.90);
		}
		wlr_scene_node_set_enabled(&joining->frame->node,!ghost);
		if(ghost)advance=true;
		else {
			wm->group_join.id=0;
			nested_seat_refresh(wm->seat);
		}
	} else {
		if(joining && joining->slot>=0 && is_flow(wm))present_flow(wm);
		wm->group_join.id=0;
	}
	if(!ghost) {
		wlr_scene_node_set_enabled(&wm->group_ghost->node,false);
		if(wm->group_ghost->buffer)wlr_scene_buffer_set_buffer(wm->group_ghost,NULL);
	}
	if(!outline)for(int i=0;i<9;i++)wlr_scene_node_set_enabled(&wm->group_marks[i]->node,false);
	if(advance)wlr_output_schedule_frame(wm->output);
}

static struct xdg_view *picker_view(struct nested *wm,uint64_t id) {
	if(picker_scope(wm) && id)
		for(int i=0;i<wm->visible_count;i++)
			if(wm->slots[i] && wm->slots[i]->id==id && wm->slots[i]->mapped) return wm->slots[i];
	return NULL;
}
// Any window the user can reach in this Node, hidden tabs included.
static struct xdg_view *cycle_view(struct nested *wm,uint64_t id) {
	struct xdg_view *v=picker_scope(wm) && id?find_view(wm,id):NULL;
	return v && v->mapped && tab_front(v)->slot>=0?v:NULL;
}
static int picker_snapshot(struct nested *wm,uint64_t ids[NODE_WINDOWS],bool tabs) {
	struct xdg_view *order[NODE_WINDOWS],*all[NODE_WINDOWS];
	int n=0,count=0;
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *stack[NODE_WINDOWS],*v=wm->slots[i];
		if(!v) continue;
		const int more=tabs?tab_members(v,stack):0;
		if(!more && count<NODE_WINDOWS) all[count++]=v;
		for(int j=0;j<more && count<NODE_WINDOWS;j++) all[count++]=stack[j];
	}
	for(int i=0;i<count;i++) {
		struct xdg_view *v=all[i];
		if(!v->mapped) continue;
		int j=n++;
		while(j>0 && recent_rank(wm,order[j-1])<recent_rank(wm,v)) {
			order[j]=order[j-1];j--;
		}
		order[j]=v;
	}
	for(int i=0;i<n;i++) ids[i]=order[i]->id;
	return n;
}
static void picker_hide(struct nested *wm) {
	if(wm->picker_count && picker_protocol(wm))
		mothership_map_pointer_v1_send_picker_end(wm->map_pointer,wm->picker_serial);
	bool had_picker=wm->picker_count || wm->picker_keyboard;
	wm->picker_count=0;
	memset(wm->picker_tiles,0,sizeof(wm->picker_tiles));
	picker_focus_clear(wm);
	picker_draw(wm);
	if(had_picker && wm->output) wlr_output_schedule_frame(wm->output);
	wm->picker_keyboard=wm->picker_rail_sliding=false;
	wm->picker_mark_id=wm->picker_tab_id=0;
}
static void picker_slide_to(struct nested *wm,uint64_t id) {
	struct xdg_view *tab=cycle_view(wm,id),*v=tab?tab_front(tab):NULL;
	if(!v) return;
	if(!wm->picker_keyboard) {
		picker_hide(wm);
		wm->picker_keyboard=true;
		wm->picker_rail_before=wm->strip_offset;
	}
	wm->picker_mark_id=v->id;
	wm->picker_tab_id=id;
	wm->strip_hover=0;
	wm->picker_rail_from=wm->strip_offset;
	wm->picker_rail_to=strip_goal(wm,v,wm->strip_offset);
	wm->picker_rail_started=-1;
	wm->picker_rail_sliding=wm->picker_rail_to!=wm->strip_offset;
	wlr_output_schedule_frame(wm->output);
}

// This popup belongs exclusively to the +N button. Alt+Tab never maps it.
static void picker_show(struct nested *wm,const uint64_t *ids,int count) {
	if(!picker_protocol(wm) || !count) return;
	picker_hide(wm);
	if(++wm->picker_serial==0) ++wm->picker_serial;
	mothership_map_pointer_v1_send_picker_begin(wm->map_pointer,wm->picker_serial,false);
	bool overflow_only=wl_resource_get_version(wm->map_pointer)>=12;
	for(int i=0;i<count;i++) {
		struct xdg_view *v=picker_view(wm,ids[i]);
		if(!v || (overflow_only && preview_on_panel(wm,v))) continue;
		wm->picker_ids[wm->picker_count++]=ids[i];
		// Ask before the tiles are placed, so a parked tile opens as an icon.
		if(v->minimized) strip_icon_ask(wm,v,icon_pixels(wm,STRIP_PARKED_MAX));
		char title[513],app[257];
		snprintf(title,sizeof(title),"%s",v->toplevel->title?v->toplevel->title:"");
		snprintf(app,sizeof(app),"%s",v->toplevel->app_id?v->toplevel->app_id:"");
		mothership_map_pointer_v1_send_picker_row(wm->map_pointer,ids[i]>>32,ids[i],title,app);
	}
	uint64_t selected=wm->picker_count?wm->picker_ids[0]:0;
	mothership_map_pointer_v1_send_picker_highlight(wm->map_pointer,wm->picker_serial,selected>>32,selected);
}
static bool cycle_window(void *data,enum cycle_phase phase,int steps) {
	struct nested *wm=data;
	if(phase==CYCLE_CANCEL) {
		wm->cycle_count=0;
		if(wm->picker_keyboard) {
			wm->strip_offset=fmin(wm->picker_rail_before,strip_limit(wm));
			picker_hide(wm);
		}
		return true;
	}
	if(phase==CYCLE_BEGIN) {
		if(!picker_scope(wm)) return false;
		wm->cycle_count=picker_snapshot(wm,wm->cycle_ids,true);
		wm->cycle_has_origin=wm->focused!=NULL;
		return wm->cycle_count>1 || (wm->cycle_count==1 && !wm->cycle_has_origin);
	}
	int n=wm->cycle_count;
	int index=steps;
	// With no focused app, the first forward step selects the first
	// recent entry, not the second. Reverse starts at the other end.
	if(!wm->cycle_has_origin && index>0) index--;
	uint64_t id=n?wm->cycle_ids[(index%n+n)%n]:0;
	if(phase==CYCLE_PREVIEW && n>1 && picker_protocol(wm)) {
		picker_slide_to(wm,id);
	} else if(phase==CYCLE_COMMIT) {
		wm->cycle_count=0;
		struct xdg_view *target=cycle_view(wm,id);
		if(wm->picker_keyboard) {
			wm->strip_offset=target?strip_goal(wm,tab_front(target),wm->strip_offset):
				fmin(wm->picker_rail_before,strip_limit(wm));
			picker_hide(wm);
		}
		if(target && target!=wm->focused) tab_show(wm,target);
	}
	return n>1;
}
static void map_pointer_window_picker(struct wl_client *client,struct wl_resource *resource) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer!=resource || wm->picker_keyboard || !picker_scope(wm)) return;
	if(wm->reorder.active) {
		// Snapshot overflow after the tray settles, so its membership cannot
		// change under the newly opened picker.
		flow_reorder_finish(wm);
		struct timespec now;
		if(clock_gettime(CLOCK_MONOTONIC,&now)==0) strip_draw(wm,now);
		if(wl_resource_get_version(resource)>=12 && wm->last_window_overflow==0) return;
	}
	uint64_t ids[NODE_WINDOWS];
	int n=picker_snapshot(wm,ids,false);
	if(n>1) {
		wm->cycle_count=0;
		picker_show(wm,ids,n);
	}
}
static void map_pointer_window_pick(struct wl_client *client,struct wl_resource *resource,
		uint32_t serial,uint32_t hi,uint32_t lo) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(wm->map_pointer!=resource || serial!=wm->picker_serial || (!wm->picker_count && !wm->picker_keyboard)) return;
	uint64_t id=((uint64_t)hi<<32)|lo;
	bool listed=false;
	for(int i=0;i<wm->picker_count;i++) listed|=wm->picker_ids[i]==id;
	struct xdg_view *target=listed?picker_view(wm,id):NULL;
	picker_hide(wm);
	wm->cycle_count=0;
	if(target && target!=wm->focused) strip_focus_view(wm,target);
}

// One wheel notch is 10-15 units; a light touchpad flick passes 24.
// A pause longer than the rest starts a new gesture.
#define FLOW_WHEEL_NOTCH 8.
#define FLOW_WHEEL_SWIPE 24.
#define FLOW_WHEEL_REST_MS 220

// Strip order as drawn: the unit along the axis, then the member's own tile.
static bool flow_wheel_before(struct xdg_view *a,struct xdg_view *b,bool vertical) {
	int ka[3]={vertical?a->flow_unit.y:a->flow_unit.x,vertical?a->flow_base.y:a->flow_base.x,
		vertical?a->flow_base.x:a->flow_base.y};
	int kb[3]={vertical?b->flow_unit.y:b->flow_unit.x,vertical?b->flow_base.y:b->flow_base.x,
		vertical?b->flow_base.x:b->flow_base.y};
	for(int i=0;i<3;i++) if(ka[i]!=kb[i]) return ka[i]<kb[i];
	return a->slot<b->slot;
}

// The next window along the strip from the focused one. Without a focused
// strip window, take the nearest window at or past the view's centre.
static struct xdg_view *flow_wheel_target(struct nested *wm,int direction) {
	bool vertical=flow_vertical(wm->layout,wm->parent_window.width,wm->parent_window.height);
	struct xdg_view *from=wm->focused;
	bool anchored=from && from->slot>=0 && from->mapped && group_visible(from);
	struct xdg_view *best=NULL;
	int best_distance=INT_MAX;
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *v=wm->slots[i];
		if(v==from || !v->mapped || !group_visible(v)) continue;
		if(anchored) {
			bool ahead=direction>0?flow_wheel_before(from,v,vertical):flow_wheel_before(v,from,vertical);
			if(!ahead) continue;
			if(!best || (direction>0?flow_wheel_before(v,best,vertical):flow_wheel_before(best,v,vertical))) best=v;
		} else {
			// A smaller offset brings later windows into view.
			int shift=(wm->flow_offset-clamp_int(flow_center(wm,v),wm->flow_low,wm->flow_high))*direction;
			if(shift<0 || shift>=best_distance) continue;
			best=v;best_distance=shift;
		}
	}
	return best;
}

// Wheel or touchpad on empty workspace or window chrome steps focus to the
// neighbouring window, which slides to the centre: one step per wheel notch,
// and one per touchpad swipe.
static bool scroll_flow(void *data,double x,double y,unsigned axis,double delta,bool wheel) {
	struct nested *wm=data;
	if(media_wheel(wm,x,y,axis,delta)) return true;
	if(!delta && !wheel) {wm->flow_wheel=0;wm->flow_wheel_spent=0;}
	if (!is_flow(wm) || wm->revealing || !delta || (wm->focused && wm->focused->maximized)) return false;
	if(wm->maximize.view) return true;
	bool vertical=flow_vertical(wm->layout,wm->parent_window.width,wm->parent_window.height);
	if (axis==WL_POINTER_AXIS_HORIZONTAL_SCROLL && vertical) return false;
	// A touchpad steps only along the strip, so a diagonal swipe cannot
	// mix two axes into one step. A plain wheel steps either way.
	if(!wheel && (axis==WL_POINTER_AXIS_VERTICAL_SCROLL)!=vertical) return true;
	flow_reorder_finish(wm);
	const long long now=window_chrome_now_ms();
	if(now-wm->flow_wheel_at>FLOW_WHEEL_REST_MS) {wm->flow_wheel=0;wm->flow_wheel_spent=0;}
	wm->flow_wheel_at=now;
	const int direction=delta>0?1:-1;
	// The rest of a swipe that already stepped is ignored; only a full
	// swipe's travel the other way steps back, so finger jitter cannot.
	if(wm->flow_wheel_spent==direction) {wm->flow_wheel=0;return true;}
	if(wm->flow_wheel*direction<0) wm->flow_wheel=0;
	wm->flow_wheel+=delta;
	if(fabs(wm->flow_wheel)<(wheel?FLOW_WHEEL_NOTCH:FLOW_WHEEL_SWIPE)) return true;
	wm->flow_wheel=0;
	wm->flow_wheel_spent=wheel?0:direction;
	struct xdg_view *target=flow_wheel_target(wm,direction);
	if(target) strip_focus_view(wm,target);
	else if(wm->focused && group_visible(wm->focused)) flow_focus(wm,wm->focused);
	return true;
}

static void mode_slide_position(struct nested *wm,int x,int y) {
	struct xdg_view *v=wm->mode_slide_view;
	if(!v)return;
	v->placement.x+=x-wm->mode_slide_x;
	v->placement.y+=y-wm->mode_slide_y;
	wm->mode_slide_x=x;wm->mode_slide_y=y;
	wlr_scene_node_set_position(&v->frame->node,v->placement.x,v->placement.y);
}
static void mode_slide_finish(struct nested *wm) {
	if(!wm->mode_slide_view)return;
	mode_slide_position(wm,0,0);
	wm->mode_slide_view=NULL;
}
static void mode_slide_begin(struct nested *wm,struct xdg_view *v,struct rect from) {
	if(!wm->strip_motion || !v->frame->node.enabled)return;
	int x=from.x-v->placement.x,y=from.y-v->placement.y;
	if(!x && !y)return;
	wm->mode_slide_view=v;
	wm->mode_slide_x=wm->mode_slide_y=0;
	wm->mode_slide_from_x=x;wm->mode_slide_from_y=y;
	wm->mode_slide_start=-1;
	wm->mode_slide_stage=is_stage(wm);
	mode_slide_position(wm,x,y);
	wlr_output_schedule_frame(wm->output);
}
static void mode_slide_frame(struct nested *wm,struct timespec now) {
	if(!wm->mode_slide_view)return;
	if(!(wm->mode_slide_stage?is_stage(wm):is_flow(wm)) || wm->revealing ||
			!wm->mode_slide_view->frame->node.enabled) {
		mode_slide_finish(wm);return;
	}
	int64_t ms=now.tv_sec*1000LL+now.tv_nsec/1000000;
	if(wm->mode_slide_start<0)wm->mode_slide_start=ms;
	double t,delay;
	if(wm->mode_slide_stage) {
		t=strip_progress(ms,wm->mode_slide_start,STAGE_RECENTER_MS);
		delay=1-strip_spring(t);
	} else {
		t=fmin(1,(ms-wm->mode_slide_start)/190.);
		delay=1-t*t*(3-2*t);
	}
	mode_slide_position(wm,(int)round(wm->mode_slide_from_x*delay),
		(int)round(wm->mode_slide_from_y*delay));
	if(t<1)wlr_output_schedule_frame(wm->output);
	else {wm->mode_slide_view=NULL;nested_seat_refresh(wm->seat);}
}

static void maximize_finish(struct nested *wm) {
	struct xdg_view *view=wm->maximize.view;
	if(!view)return;
	wm->maximize.view=NULL;
	stage_scale_clear(&wm->maximize.sprite);
	if(is_flow(wm) && view->slot>=0 && view->mapped && !view->minimized) {
		wlr_scene_node_set_enabled(&view->frame->node,true);
		apply_view_clip(view);
		nested_seat_refresh(wm->seat);
	}
}

static void maximize_frame(struct nested *wm,struct timespec now) {
	struct xdg_view *view=wm->maximize.view;
	if(!view)return;
	int64_t ms=now.tv_sec*1000LL+now.tv_nsec/1000000;
	if(wm->maximize.start<0)wm->maximize.start=ms;
	double t=(ms-wm->maximize.start)/200.;
	if(t>=1 || !wm->strip_motion || !is_flow(wm) || wm->revealing) {
		maximize_finish(wm);
		return;
	}
	struct wlr_box a=wm->maximize.from;
	struct rect b=view->placement;
	double e=stage_ease(t);
	wm->maximize.painted=(struct wlr_box){
		preview_mix(a.x,b.x,e),preview_mix(a.y,b.y,e),
		preview_mix(a.width,b.width,e),preview_mix(a.height,b.height,e),
	};
	stage_scale_draw_box(&wm->maximize.sprite,wm->maximize.painted);
	// The hidden live surface can still need a callback before it redraws.
	wlr_surface_for_each_surface(view->toplevel->base->surface,stage_send_frame,&now);
	wlr_output_schedule_frame(wm->output);
}

static void request_window_close(struct xdg_view *view) {
	wlr_xdg_toplevel_send_close(view->toplevel);
}

static bool close_active_dialog(struct nested *wm,struct wlr_surface *surface) {
	struct wlr_surface *target=dialog_keyboard_target(wm,surface);
	if(target==surface) return false;
	wlr_xdg_toplevel_send_close(wlr_xdg_toplevel_try_from_wlr_surface(target));
	return true;
}

static struct xdg_view *projected_view_for_surface(struct nested *wm,struct wlr_surface *surface) {
	if(!surface || !surface->mapped) return NULL;
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *view=wm->slots[i];
		if(view && view->toplevel->base->surface==surface) return view;
	}
	return NULL;
}

static bool close_focused_window(void *data,struct wlr_surface *surface) {
	struct nested *wm=data;
	if(wm->revealing || (wm->panel && wm->panel->wants_keyboard) || wm->picker_keyboard ||
		(!wm->default_node_active && (!wm->domain_active || wm->home_active))) return false;
	if(close_active_dialog(wm,surface)) return true;
	struct xdg_view *view=projected_view_for_surface(wm,surface);
	if(!view) return false;
	request_window_close(view);
	return true;
}

static struct xdg_view *reorder_neighbor(struct nested *wm,struct xdg_view *view,
		bool vertical,int direction) {
	struct xdg_view *group[FLOW_GROUP_MAX];
	int count=group_members(wm,view,group,true);
	if(count>=2) {
		if(group_maximized_member(group,count))return NULL;
		struct rect tiles[FLOW_GROUP_MAX];
		int focused=-1;
		for(int i=0;i<count;i++) {
			tiles[i]=group[i]->flow_base;
			if(group[i]==view) focused=i;
		}
		int neighbor=flow_group_neighbor(tiles,count,focused,vertical,direction);
		return neighbor>=0?group[neighbor]:NULL;
	}
	if(vertical!=flow_vertical(wm->layout,wm->parent_window.width,wm->parent_window.height)) return NULL;
	struct flow_order_entry entries[NODE_WINDOWS];
	for(int i=0;i<wm->visible_count;i++) {
		struct xdg_view *v=wm->slots[i];
		bool eligible=group_visible(v);
		// Only the first member in slot order represents a tiled group stop.
		if(eligible && v->group_id && group_large(wm))
			for(int j=0;j<i;j++)
				if(entries[j].eligible && entries[j].group==v->group_id) eligible=false;
		entries[i]=(struct flow_order_entry){.eligible=eligible,.group=v->group_id};
	}
	int neighbor=flow_order_neighbor(entries,wm->visible_count,view->slot,direction);
	return neighbor>=0?wm->slots[neighbor]:NULL;
}

static void reveal_reordered_view(struct nested *wm,struct xdg_view *view,bool vertical) {
	struct rect unit=view->flow_unit;
	int length=vertical?unit.height:unit.width;
	int extent=vertical?node_dock_top(wm):wm->parent_window.width;
	int start=(vertical?unit.y:unit.x)+wm->flow_offset;
	if(length<=extent) {
		if(start<0) wm->flow_offset-=start;
		else if(start+length>extent) wm->flow_offset-=start+length-extent;
	} else if(start>=extent || start+length<=0) {
		wm->flow_offset=flow_center(wm,view);
	}
	wm->flow_offset=clamp_int(wm->flow_offset,wm->flow_low,wm->flow_high);
}

static void swap_flow_views(struct nested *wm,struct xdg_view *view,struct xdg_view *neighbor) {
	struct rect from[NODE_WINDOWS];
	for(int i=0;i<wm->visible_count;i++) from[i]=wm->slots[i]->placement;
	double flow_from=wm->flow_offset, strip_from=wm->strip_offset;
	if(wm->reorder.active) {
		if(!wm->reorder.strip_only) flow_from+=(wm->reorder.flow_from-flow_from)*wm->reorder.remaining;
		strip_from+=(wm->reorder.strip_from-strip_from)*wm->reorder.remaining;
	}
	int a=view->slot,b=neighbor->slot;
	uint64_t order=*layout_order(view);
	*layout_order(view)=*layout_order(neighbor);
	*layout_order(neighbor)=order;
	if(view->group_id) {
		order=view->group_order;
		view->group_order=neighbor->group_order;
		neighbor->group_order=order;
	}
	wm->slots[a]=neighbor;neighbor->slot=a;
	wm->slots[b]=view;view->slot=b;
	struct rect old=from[a];from[a]=from[b];from[b]=old;
	// Keep each scene tile and its hover/focus state with its window.
	__typeof__(wm->preview[0]) tile=wm->preview[a];
	wm->preview[a]=wm->preview[b];wm->preview[b]=tile;
	for(int i=0;i<NODE_WINDOWS;i++)
		wlr_scene_node_raise_to_top(&wm->preview[i].ring->node.parent->node);

	bool vertical=flow_vertical(wm->layout,wm->parent_window.width,wm->parent_window.height);
	arrange_flow(wm,NULL);
	reveal_reordered_view(wm,view,vertical);
	wm->strip_offset=strip_goal(wm,view,wm->strip_offset);
	if(wm->strip_motion && node_strip_active(wm)) {
		wm->reorder=(__typeof__(wm->reorder)){
			.active=true,.start=-1,.remaining=1,.flow_from=flow_from,.strip_from=strip_from,
		};
		for(int i=0;i<wm->visible_count;i++) {
			struct xdg_view *v=wm->slots[i];
			v->reorder_x=v->reorder_y=0;
			if(group_visible(v)) {
				struct rect to=v->flow_base;
				if(vertical) to.y+=wm->flow_offset;
				else to.x+=wm->flow_offset;
				// A different-sized group tile uses its final size once and
				// slides from the center of the previous tile.
				v->reorder_x=from[i].x-to.x+(from[i].width-to.width)/2;
				v->reorder_y=from[i].y-to.y+(from[i].height-to.height)/2;
			}
			wm->preview[i].reorder_from=wm->preview[i].id==v->id?wm->preview[i].painted:(struct wlr_box){0};
		}
	}
	present_flow(wm);
	nested_seat_refresh(wm->seat);
	wlr_output_schedule_frame(wm->output);
}

static enum mothership_map_pointer_v1_window_action_status reorder_view(struct nested *wm,
		struct xdg_view *view,bool vertical,int direction) {
	if(!wm->output || !group_visible(view) || wm->drag || wm->group_grab.source ||
		wm->group_join.id || wm->maximize.view || wm->mode_slide_view)
		return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_UNAVAILABLE;
	for(int i=0;i<FLOW_GROUP_MAX;i++) if(wm->tray_flight[i].id)
		return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_UNAVAILABLE;
	struct xdg_view *neighbor=reorder_neighbor(wm,view,vertical,direction);
	if(!neighbor) return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_NO_CHANGE;
	swap_flow_views(wm,view,neighbor);
	return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_APPLIED;
}

static bool reorder_focused_window(void *data,struct wlr_surface *surface,uint32_t key) {
	struct nested *wm=data;
	struct xdg_view *view=wm->focused;
	if(!picker_scope(wm) || !is_flow(wm) || !view || view->toplevel->base->surface!=surface ||
		(wm->panel && wm->panel->wants_keyboard) || wm->picker_count || wm->picker_keyboard) return false;
	bool vertical=key==KEY_UP || key==KEY_DOWN;
	int direction=key==KEY_UP || key==KEY_LEFT?-1:1;
	reorder_view(wm,view,vertical,direction);
	return true;
}

// The shell owns Node numbers and the assignment request; the WM only
// reports which focused app window the chord addressed.
static bool move_focused_window(void *data,struct wlr_surface *surface,uint32_t slot) {
	struct nested *wm=data;
	struct xdg_view *view=wm->focused;
	if(!node_view(wm) || wm->revealing || !view || view->slot<0 ||
		view->toplevel->base->surface!=surface || !wm->map_pointer ||
		wl_resource_get_version(wm->map_pointer)<MOTHERSHIP_MAP_POINTER_V1_NODE_MOVE_SINCE_VERSION ||
		(wm->panel && wm->panel->wants_keyboard)) return false;
	mothership_map_pointer_v1_send_node_move(wm->map_pointer,slot,view->id>>32,(uint32_t)view->id);
	return true;
}

static void map_pointer_window_list(struct wl_client *client,struct wl_resource *resource,uint32_t serial) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(resource!=wm->map_pointer) return;
	struct xdg_view *v;
	wl_list_for_each(v,&wm->views,link) {
		if(!v->mapped || !v->tree) continue;
		const char *title=v->toplevel->title?v->toplevel->title:"";
		const char *app=v->toplevel->app_id?v->toplevel->app_id:"";
		mothership_map_pointer_v1_send_window_list_row(resource,serial,v->id>>32,(uint32_t)v->id,title,app);
	}
	mothership_map_pointer_v1_send_window_list_end(resource,serial);
}

// Muster: each window's place and Flow size, for the Panel to record.
static void map_pointer_layout_query(struct wl_client *client,struct wl_resource *resource,uint32_t serial) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!authenticated_panel(wm,resource)) return;
	struct xdg_view *v;
	wl_list_for_each(v,&wm->views,link) {
		if(!v->catalogued || v->dialog) continue;
		uint32_t order=v->node_order>UINT32_MAX?UINT32_MAX:(uint32_t)v->node_order;
		// A recorded size waiting for its Node's next layout still counts.
		int w=v->flow_width>0?v->flow_width:v->muster_width,h=v->flow_width>0?v->flow_height:v->muster_height;
		mothership_map_pointer_v1_send_layout_row(resource,serial,v->id>>32,(uint32_t)v->id,order,
			w>0?(uint32_t)w:0,h>0?(uint32_t)h:0);
	}
	mothership_map_pointer_v1_send_layout_end(resource,serial);
}

static void map_pointer_set_window_size(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo,uint32_t width,uint32_t height) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!authenticated_panel(wm,resource)) return;
	struct xdg_view *view=find_view(wm,((uint64_t)hi<<32)|lo);
	if(!view || view->dialog || width>16384 || height>16384) return;
	if(!width || !height) width=height=0;
	if(view->slot>=0 && !wm->home_active && !wm->default_node_active && is_flow(wm) && !view->group_id) {
		view->flow_width=(int)width;view->flow_height=(int)height;
		view->muster_width=view->muster_height=0;
		arrange_flow(wm,wm->focused);
		present_flow(wm);
		return;
	}
	view->muster_width=(int)width;view->muster_height=(int)height;
	if(!width) view->flow_width=view->flow_height=0;
}

static bool request_view_minimize(struct xdg_view *,bool);
static bool set_view_maximized(struct xdg_view *v,bool maximized) {
	struct nested *wm=v->wm;
	if(wm->cleaning || wm->revealing || (!is_flow(wm) && !is_stage(wm)) || v->slot<0 ||
			!v->mapped || v->minimized ||
			(!v->frame->node.enabled && wm->maximize.view!=v)) return false;
	struct xdg_view *group[FLOW_GROUP_MAX];
	if(group_members(wm,v,group,true)>=2) {
		if(v->group_maximized==maximized)return false;
		resize_cancel(wm);
		flow_reorder_finish(wm);
		tray_flights_clear(wm);
		wm->group_join.id=0;
		v->maximized=false;
		v->group_maximized=maximized;
		struct wlr_surface *surface=v->toplevel->base->surface;
		remember_focus(wm,surface);
		if(is_stage(wm))present_stage(wm);
		nested_seat_switch(wm->seat,surface);
		wlr_output_schedule_frame(wm->output);
		return true;
	}
	if(!is_flow(wm) || v->maximized==maximized)return false;
	v->group_maximized=false;

	if(wm->maximize.view!=v) {
		maximize_finish(wm);
		if(wm->strip_motion && flight_capture(wm,&wm->maximize.sprite,v,wm->maximize_overlay)) {
			wm->maximize.view=v;
			wm->maximize.button=window_chrome_maximize_box(v->chrome);
			wm->maximize.painted=wm->maximize.sprite.full;
		}
	}
	mode_slide_finish(wm);
	// Keep the existing strip offset when restoring a strip member.
	wm->flow_sliding=false;
	v->maximized=maximized;
	struct wlr_surface *surface=v->toplevel->base->surface;
	remember_focus(wm,surface);
	if(wm->maximize.view==v) {
		wm->maximize.from=wm->maximize.painted;
		wm->maximize.start=-1;
		stage_scale_draw_box(&wm->maximize.sprite,wm->maximize.painted);
	}
	wlr_output_schedule_frame(wm->output);
	nested_seat_switch(wm->seat,surface);
	return true;
}

static bool toggle_view_float(struct nested *wm,struct xdg_view *view) {
	if(!is_flow(wm) || view->maximized) return false;
	struct xdg_view *group[FLOW_GROUP_MAX];
	if(group_members(wm,view,group,true)>=2) return false;
	struct rect previous=view->placement;
	mode_slide_finish(wm);
	view->rule_float=false;
	view->flowed_out=!view->flowed_out;
	if(view->flowed_out && !view->floating.width)
		view->floating=float_rect(view->placement,wm->parent_window.width,wm->parent_window.height);
	arrange_flow(wm,view->flowed_out?NULL:view);
	struct wlr_surface *surface=view->toplevel->base->surface;
	remember_focus(wm,surface);
	wm->flow_sliding=false;
	mode_slide_begin(wm,view,previous);
	nested_seat_switch(wm->seat,surface);
	return true;
}

// Window Rules. Matching uses the exact app ID and a case-sensitive title
// condition. Rule text is never logged.
static bool float_rule_match(struct nested *wm,const char *app,const char *title) {
	if(!app || !*app) return false;
	for(int i=0;i<wm->float_rule_count;i++) {
		const struct float_rule *r=&wm->float_rules[i];
		if(strcmp(app,r->app)) continue;
		if(r->condition==MOTHERSHIP_MAP_POINTER_V1_FLOAT_RULE_CONDITION_ANY) return true;
		if(!title) continue;
		switch(r->condition) {
		case MOTHERSHIP_MAP_POINTER_V1_FLOAT_RULE_CONDITION_CONTAINS:
			if(strstr(title,r->text)) return true;
			break;
		case MOTHERSHIP_MAP_POINTER_V1_FLOAT_RULE_CONDITION_STARTS_WITH:
			if(!strncmp(title,r->text,strlen(r->text))) return true;
			break;
		case MOTHERSHIP_MAP_POINTER_V1_FLOAT_RULE_CONDITION_IS:
			if(!strcmp(title,r->text)) return true;
			break;
		}
	}
	return false;
}

static void map_pointer_float_rules_begin(struct wl_client *client,struct wl_resource *resource) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!authenticated_panel(wm,resource)) return;
	wm->float_pending_open=true;
	wm->float_pending_count=0;
}

static void map_pointer_float_rule(struct wl_client *client,struct wl_resource *resource,
		const char *app,uint32_t condition,const char *text) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!wm->float_pending_open || resource!=wm->map_pointer || wm->float_pending_count>=FLOAT_RULES_MAX ||
			condition>MOTHERSHIP_MAP_POINTER_V1_FLOAT_RULE_CONDITION_IS) return;
	bool any=condition==MOTHERSHIP_MAP_POINTER_V1_FLOAT_RULE_CONDITION_ANY;
	if(!app || !*app || strlen(app)>=FLOAT_RULE_APP_MAX) return;
	if(!any && (!text || !*text || strlen(text)>=FLOAT_RULE_TEXT_MAX)) return;
	struct float_rule *r=&wm->float_pending[wm->float_pending_count++];
	snprintf(r->app,sizeof(r->app),"%s",app);
	r->condition=condition;
	snprintf(r->text,sizeof(r->text),"%s",any?"":text);
}

static void map_pointer_float_rules_commit(struct wl_client *client,struct wl_resource *resource) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!wm->float_pending_open || resource!=wm->map_pointer) return;
	memcpy(wm->float_rules,wm->float_pending,sizeof(wm->float_rules[0])*wm->float_pending_count);
	wm->float_rule_count=wm->float_pending_count;
	wm->float_pending_open=false;
}

static bool rule_pick_eligible(const struct xdg_view *v) {
	return v && v->mapped && !v->dialog && v->slot>=0 && !v->minimized && v->tree &&
		v->frame && v->frame->node.enabled;
}

static struct xdg_view *rule_pick_view_at(struct nested *wm,double x,double y) {
	double sx,sy;
	struct wlr_scene_node *node=wlr_scene_node_at(&wm->app_tree->node,x,y,&sx,&sy);
	for(; node; node=node->parent?&node->parent->node:NULL) {
		if(node==&wm->app_tree->node || node==&wm->dialog_tree->node) return NULL;
		for(int i=0;i<wm->visible_count;i++) {
			struct xdg_view *v=wm->slots[i];
			if(rule_pick_eligible(v) && node==&v->frame->node) return v;
		}
	}
	return NULL;
}

static bool rule_pick_available(struct nested *wm) {
	if(wm->cleaning || !wm->output || !wm->rule_pick.overlay || !picker_scope(wm) || !node_view(wm) ||
			wm->screenshot.opening || wm->screenshot.pending || wm->screenshot.active ||
			wm->drag || wm->resize.view || wm->group_grab.source || wm->pin.grabbed_id)
		return false;
	for(int i=0;i<wm->visible_count;i++) if(rule_pick_eligible(wm->slots[i])) return true;
	return false;
}

static void rule_pick_cursor(struct nested *wm,bool cross) {
	if(!wm->cursor_theme || !wm->cursor) return;
	struct wlr_xcursor *cursor=wlr_xcursor_theme_get_cursor(wm->cursor_theme,cross?"crosshair":"left_ptr");
	if((!cursor || !cursor->image_count) && cross) cursor=wlr_xcursor_theme_get_cursor(wm->cursor_theme,"cross");
	if(!cursor || !cursor->image_count) return;
	struct wlr_xcursor_image *image=cursor->images[0];
	if(image==wm->cursor_image) return;
	wm->cursor_image=image;
	if(wm->cursor_visible) {
		struct wlr_buffer *buffer=wlr_xcursor_image_get_buffer(image);
		if(buffer) wlr_output_cursor_set_buffer(wm->cursor,buffer,image->hotspot_x,image->hotspot_y);
	}
}

static void rule_pick_draw(struct nested *wm) {
	if(!wm->rule_pick.active) return;
	struct xdg_view *v=wm->rule_pick.hover?find_view(wm,wm->rule_pick.hover):NULL;
	if(!rule_pick_eligible(v)) {v=NULL;wm->rule_pick.hover=0;}
	struct wlr_box box=v?(struct wlr_box){v->placement.x,v->placement.y,v->placement.width,v->placement.height}:
		(struct wlr_box){0};
	int w=wm->parent_window.width,h=wm->parent_window.height,scale=wm->parent_window.scale_120;
	if(wm->rule_pick.drawn_valid && wlr_box_equal(&box,&wm->rule_pick.drawn) && w==wm->rule_pick.drawn_w &&
			h==wm->rule_pick.drawn_h && scale==wm->rule_pick.drawn_scale) return;
	char label[FLOAT_RULE_APP_MAX+FLOAT_RULE_TEXT_MAX+8]="";
	if(v) snprintf(label,sizeof(label),"%s · %s",v->toplevel->app_id?v->toplevel->app_id:"",
		v->toplevel->title?v->toplevel->title:"");
	int dock=node_dock_top(wm);
	if(!window_chrome_pick_overlay(wm->rule_pick.overlay,w,h,(double)scale/120,box,label,
			(dock>0 && dock<=h?dock:h)-16)) return;
	wm->rule_pick.drawn=box;
	wm->rule_pick.drawn_w=w;wm->rule_pick.drawn_h=h;wm->rule_pick.drawn_scale=scale;
	wm->rule_pick.drawn_valid=true;
	wlr_scene_node_set_position(&wm->rule_pick.overlay->node,0,0);
	wlr_scene_node_raise_to_top(&wm->rule_pick.overlay->node);
	wlr_scene_node_set_enabled(&wm->rule_pick.overlay->node,true);
	wlr_output_schedule_frame(wm->output);
}

static void rule_pick_finish(struct nested *wm,uint32_t status,struct xdg_view *picked) {
	if(!wm->rule_pick.active) return;
	uint32_t serial=wm->rule_pick.serial;
	wm->rule_pick.active=wm->rule_pick.drawn_valid=false;
	wm->rule_pick.hover=0;
	if(wm->rule_pick.overlay) wlr_scene_node_set_enabled(&wm->rule_pick.overlay->node,false);
	rule_pick_cursor(wm,false);
	nested_seat_pick_modal(wm->seat,false);
	if(wm->map_pointer && wl_resource_get_version(wm->map_pointer)>=
			MOTHERSHIP_MAP_POINTER_V1_WINDOW_RULE_PICK_RESULT_SINCE_VERSION) {
		uint64_t id=picked?picked->id:0;
		mothership_map_pointer_v1_send_window_rule_pick_result(wm->map_pointer,serial,status,
			(uint32_t)(id>>32),(uint32_t)id,
			picked && picked->toplevel->app_id?picked->toplevel->app_id:"",
			picked && picked->toplevel->title?picked->toplevel->title:"");
	}
	if(wm->output) wlr_output_schedule_frame(wm->output);
}

static void rule_pick_step(struct nested *wm,int direction) {
	int n=wm->visible_count,current=-1;
	for(int i=0;i<n;i++) if(wm->slots[i] && wm->slots[i]->id==wm->rule_pick.hover) current=i;
	for(int step=1;step<=n;step++) {
		int i=current<0?(direction>0?step-1:n-step):((current+direction*step)%n+n)%n;
		if(rule_pick_eligible(wm->slots[i])) {
			wm->rule_pick.hover=wm->slots[i]->id;
			return;
		}
	}
}

static void rule_pick_event(void *data,enum nested_pick_event event,double x,double y) {
	struct nested *wm=data;
	if(!wm->rule_pick.active) return;
	struct xdg_view *v;
	switch(event) {
	case PICK_MOTION:
		v=rule_pick_view_at(wm,x,y);
		wm->rule_pick.hover=v?v->id:0;
		break;
	case PICK_LEAVE:
		wm->rule_pick.hover=0;
		break;
	case PICK_CLICK:
		v=rule_pick_view_at(wm,x,y);
		rule_pick_finish(wm,v?MOTHERSHIP_MAP_POINTER_V1_WINDOW_RULE_PICK_STATUS_PICKED:
			MOTHERSHIP_MAP_POINTER_V1_WINDOW_RULE_PICK_STATUS_CANCELLED,v);
		return;
	case PICK_NEXT:
	case PICK_PREVIOUS:
		rule_pick_step(wm,event==PICK_NEXT?1:-1);
		break;
	case PICK_COMMIT:
		v=wm->rule_pick.hover?find_view(wm,wm->rule_pick.hover):NULL;
		if(rule_pick_eligible(v))
			rule_pick_finish(wm,MOTHERSHIP_MAP_POINTER_V1_WINDOW_RULE_PICK_STATUS_PICKED,v);
		return;
	case PICK_CANCEL:
		rule_pick_finish(wm,MOTHERSHIP_MAP_POINTER_V1_WINDOW_RULE_PICK_STATUS_CANCELLED,NULL);
		return;
	}
	rule_pick_draw(wm);
}

// Leaving the Node, a screenshot or a reveal ends the pick; a moved or
// closed target redraws.
static void rule_pick_frame(struct nested *wm) {
	if(!wm->rule_pick.active) return;
	if(!picker_scope(wm) || !node_view(wm) || wm->screenshot.active || wm->screenshot.opening)
		rule_pick_finish(wm,MOTHERSHIP_MAP_POINTER_V1_WINDOW_RULE_PICK_STATUS_CANCELLED,NULL);
	else rule_pick_draw(wm);
}

static void map_pointer_window_rule_pick(struct wl_client *client,struct wl_resource *resource,uint32_t serial) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!serial) return;
	if(!authenticated_panel(wm,resource) || wm->rule_pick.active || !rule_pick_available(wm)) {
		mothership_map_pointer_v1_send_window_rule_pick_result(resource,serial,
			MOTHERSHIP_MAP_POINTER_V1_WINDOW_RULE_PICK_STATUS_UNAVAILABLE,0,0,"","");
		return;
	}
	wm->rule_pick.active=true;
	wm->rule_pick.drawn_valid=false;
	wm->rule_pick.serial=serial;
	wm->rule_pick.hover=0;
	rule_pick_cursor(wm,true);
	nested_seat_pick_modal(wm->seat,true);
	rule_pick_draw(wm);
}

static void map_pointer_window_rule_pick_cancel(struct wl_client *client,struct wl_resource *resource) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(resource==wm->map_pointer)
		rule_pick_finish(wm,MOTHERSHIP_MAP_POINTER_V1_WINDOW_RULE_PICK_STATUS_CANCELLED,NULL);
}

static void activate_chrome(void *data,struct nested_hit hit) {
	struct nested *wm=data;
	if(hit.pip) {
		pip_shell_action(wm->pip,hit.chrome_action);
		nested_seat_refresh(wm->seat);
		return;
	}
	struct xdg_view *v=hit.decoration;
	if (!v || v->slot<0 || !view_has_frame(wm) || wm->revealing) return;
	if(hit.chrome_action>=WINDOW_CHROME_MEDIA_TOGGLE && hit.chrome_action<=WINDOW_CHROME_MEDIA_SEEK) {
		media_action(wm,v,hit);
		return;
	}
	if(hit.chrome_action==WINDOW_CHROME_RETURN_MAXIMIZED) {
		if(flow_return_available(v)) strip_focus_view(wm,v);
		return;
	}
	if(hit.chrome_action==WINDOW_CHROME_LOAD_SWITCH) {
		set_load_total(wm,!wm->load_total);
		if(media_events(wm) && wl_resource_get_version(wm->map_pointer)>=MOTHERSHIP_MAP_POINTER_V1_FRAME_LOAD_TOTAL_SINCE_VERSION)
			mothership_map_pointer_v1_send_frame_load_total(wm->map_pointer,wm->load_total);
		return;
	}
	if(hit.chrome_action==WINDOW_CHROME_GROUP_MINIMIZE) {request_view_minimize(v,true);return;}
	if(hit.chrome_action==WINDOW_CHROME_CLOSE) {request_window_close(v);return;}
	if(hit.chrome_action==WINDOW_CHROME_MINIMIZE) {request_view_minimize(v,false);return;}
	if(hit.chrome_action==WINDOW_CHROME_MAXIMIZE) {set_view_maximized(v,!v->configured_maximized);return;}

	if(hit.chrome_action==WINDOW_CHROME_FLOAT && toggle_view_float(wm,v)) return;
	remember_focus(wm,hit.toplevel);
	nested_seat_switch(wm->seat,hit.toplevel);
}

static enum mothership_map_pointer_v1_window_action_status apply_window_action(
		struct nested *wm,uint64_t id,uint32_t action) {
	// The Panel may own keyboard focus while Slash or the card menu is
	// open. Resolve the app in the settled projection, independent of that grab.
	if(wm->cleaning || !wm->output || !picker_scope(wm) || wm->screenshot.opening ||
			wm->screenshot.pending || wm->screenshot.active || wm->drag || wm->resize.view ||
			wm->resize.divider!=GROUP_DIVIDER_NONE || wm->group_grab.source || wm->pin.grabbed_id)
		return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_UNAVAILABLE;
	struct xdg_view *view=id?find_view(wm,id):
		projected_view_for_surface(wm,nested_seat_selected_surface(wm->seat));
	if(!view || !view->mapped || view->dialog || view->slot<0)
		return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_STALE_TARGET;
	bool changed;
	switch(action) {
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_CLOSE:
		if(id || !close_active_dialog(wm,view->toplevel->base->surface))
			request_window_close(view);
		break;
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_MINIMIZE:
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_MINIMIZE_GROUP:
		if(view->minimized) return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_NO_CHANGE;
		if(!request_view_minimize(view,action==MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_MINIMIZE_GROUP))
			return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_UNAVAILABLE;
		break;
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_RESTORE:
		if(!view->minimized) return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_NO_CHANGE;
		strip_focus_view(wm,view);
		break;
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_TOGGLE_MAXIMIZE:
		if(!set_view_maximized(view,!view->configured_maximized))
			return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_UNAVAILABLE;
		break;
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_TOGGLE_FLOAT:
		if(view->minimized || !view->frame->node.enabled || !toggle_view_float(wm,view))
			return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_UNAVAILABLE;
		break;
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_FLOAT:
		if(view_floats(view)) return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_NO_CHANGE;
		if(view->minimized || !view->frame->node.enabled || !toggle_view_float(wm,view))
			return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_UNAVAILABLE;
		break;
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_PIN:
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_UNPIN:
		if(!pin_ready(wm)) return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_UNAVAILABLE;
		changed=pin_set(wm,view,action==MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_PIN);
		if(!changed) return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_NO_CHANGE;
		break;
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_REORDER_LEFT:
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_REORDER_RIGHT:
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_REORDER_UP:
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_REORDER_DOWN:
		if(!is_flow(wm) || wm->picker_count || wm->picker_keyboard)
			return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_UNAVAILABLE;
		return reorder_view(wm,view,
			action==MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_REORDER_UP ||
				action==MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_REORDER_DOWN,
			action==MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_REORDER_UP ||
				action==MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_KIND_REORDER_LEFT ? -1 : 1);
	default:
		return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_UNAVAILABLE;
	}
	return MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_APPLIED;
}

static void map_pointer_window_action(struct wl_client *client,struct wl_resource *resource,
		uint32_t serial,uint32_t hi,uint32_t lo,uint32_t action) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(!serial) return;
	uint64_t id=((uint64_t)hi<<32)|lo;
	enum mothership_map_pointer_v1_window_action_status status=authenticated_panel(wm,resource)?
		apply_window_action(wm,id,action):MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_UNAVAILABLE;
	mothership_map_pointer_v1_send_window_action_result(resource,serial,status);
}

static struct wlr_surface *node_panel_key(void *data,uint32_t key) {
	struct nested *wm=data;
	if(!wm->map_pointer || (!wm->default_node_active && (!wm->domain_active || wm->home_active)) ||
		!wm->panel || !wm->panel->layer->surface->mapped ||
		wl_resource_get_version(wm->map_pointer)<MOTHERSHIP_MAP_POINTER_V1_NODE_APPS_SINCE_VERSION) return NULL;
	if(key) {
		if(wm->panel->wants_keyboard)return NULL;
		if(key==KEY_S && !wm->default_node_active &&
			wl_resource_get_version(wm->map_pointer)>=MOTHERSHIP_MAP_POINTER_V1_NODE_SAVE_LOADOUT_SINCE_VERSION)
			mothership_map_pointer_v1_send_node_save_loadout(wm->map_pointer);
		else if(key==KEY_N &&
			wl_resource_get_version(wm->map_pointer)>=MOTHERSHIP_MAP_POINTER_V1_NODE_NOTIFICATIONS_SINCE_VERSION)
			mothership_map_pointer_v1_send_node_notifications(wm->map_pointer);
		else if(key==KEY_M) {
			struct xdg_view *view=wm->focused;
			if(!card_menu_ready(wm) || !view || !view->mapped || view->slot<0 ||
					wm->picker_count || wm->picker_keyboard || !node_strip_active(wm)) return NULL;
			card_menu_send(wm,view);
		}
		else if(key==KEY_SLASH &&
			wl_resource_get_version(wm->map_pointer)>=MOTHERSHIP_MAP_POINTER_V1_NODE_SLASH_SINCE_VERSION)
			mothership_map_pointer_v1_send_node_slash(wm->map_pointer);
		else if((key==KEY_C || key==KEY_HELP) &&
			wl_resource_get_version(wm->map_pointer)>=MOTHERSHIP_MAP_POINTER_V1_NODE_SHORTCUT_SINCE_VERSION)
			mothership_map_pointer_v1_send_node_shortcut(wm->map_pointer,key==KEY_C?
				MOTHERSHIP_MAP_POINTER_V1_NODE_SHORTCUT_COMMS:MOTHERSHIP_MAP_POINTER_V1_NODE_SHORTCUT_HELP);
		else if(key==KEY_COMMA &&
			wl_resource_get_version(wm->map_pointer)>=MOTHERSHIP_MAP_POINTER_V1_NODE_SETTINGS_SINCE_VERSION)
			mothership_map_pointer_v1_send_node_settings(wm->map_pointer);
		else return NULL;
	}
	return wm->panel->layer->surface;
}

static bool node_number(void *data,uint32_t number) {
	struct nested *wm=data;
	if(!wm->domain_active || !wm->map_pointer ||
		wl_resource_get_version(wm->map_pointer)<MOTHERSHIP_MAP_POINTER_V1_NODE_NUMBER_SINCE_VERSION) return false;
	mothership_map_pointer_v1_send_node_number(wm->map_pointer,number);
	return true;
}

static bool node_switch(void *data, enum node_switch_action action) {
	struct nested *wm = data;
	if (!wm->map_pointer ||
			wl_resource_get_version(wm->map_pointer) < MOTHERSHIP_MAP_POINTER_V1_NODE_SWITCH_STEP_SINCE_VERSION)
		return false;
	if (action == NODE_SWITCH_CANCEL) {
		mothership_map_pointer_v1_send_node_switch_finish(wm->map_pointer, 0);
		return true;
	}
	bool ready = !wm->cleaning && wm->domain_fd >= 0 &&
		!wm->screenshot.opening && !wm->screenshot.pending && !wm->screenshot.active &&
		!wm->picker_count && !wm->picker_keyboard && !wm->map_aim_enabled &&
		wm->panel && wm->panel->layer->surface->mapped &&
		!wm->panel->wants_keyboard;
	if (action == NODE_SWITCH_COMMIT)
		mothership_map_pointer_v1_send_node_switch_finish(wm->map_pointer, ready);
	else if (ready)
		mothership_map_pointer_v1_send_node_switch_step(wm->map_pointer, action == NODE_SWITCH_NEXT ? 1 : -1);
	return ready;
}

static void home_key_tap(void *data) {
	struct nested *wm=data;
	if(!wm->map_pointer ||
		(!wm->default_node_active && (!wm->domain_active || wm->home_active))) return;
	if (wl_resource_get_version(wm->map_pointer)>=MOTHERSHIP_MAP_POINTER_V1_HOME_TAP_SINCE_VERSION)
		mothership_map_pointer_v1_send_home_tap(wm->map_pointer);
}

static void select_projection(struct nested *wm) {
	wm->drag = NULL;
	window_motion_cancel(wm);
	struct xdg_view *v;
	wl_list_for_each(v,&wm->views,link) v->focus_on_show=false;
	position_panel(wm->panel);
	nested_seat_switch(wm->seat, view_target(wm));
	refresh_blank_shell(wm);
}

struct tracked_launch {
	uint64_t after;
	struct wl_listener destroy;
};

static void launch_token_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct tracked_launch *launch = wl_container_of(listener, launch, destroy);
	wl_list_remove(&listener->link);
	free(launch);
}

// A tracked launch token keeps its catalogue behavior. Any other valid
// request marks the window for attention; focus never moves.
static void on_launch_activation(struct wl_listener *listener, void *data) {
	struct nested *wm = wl_container_of(listener, wm, request_activate);
	struct wlr_xdg_activation_v1_request_activate_event *event = data;
	const struct tracked_launch *launch = event->token->data;
	struct wlr_xdg_toplevel *toplevel = wlr_xdg_toplevel_try_from_wlr_surface(event->surface);
	if (!launch) {
		struct xdg_view *view;
		if (toplevel) wl_list_for_each(view, &wm->views, link) {
			if (view->toplevel != toplevel) continue;
			if (view->mapped) attention_mark(wm, view);
			break;
		}
		return;
	}
	if (!toplevel || !toplevel->app_id ||
			(strcmp(toplevel->app_id, "brave-browser") && strcmp(toplevel->app_id, "brave") &&
			strcmp(toplevel->app_id, "com.brave.Browser"))) return;
	struct xdg_view *view;
	wl_list_for_each(view, &wm->views, link) {
		if (view->toplevel != toplevel || view->id <= launch->after || view->catalogued) continue;
		snprintf(view->launch_token, sizeof(view->launch_token), "%s",
			wlr_xdg_activation_token_v1_get_name(event->token));
		break;
	}
}

static int on_domain_fd(int fd, uint32_t mask, void *data) {
	struct nested *wm = data;
	if (!(mask & WL_EVENT_READABLE)) {
		domain_disconnect(wm);
		return 0;
	}
	char buf[WM_PACKET_MAX];
	ssize_t n = recv(fd, buf, sizeof(buf), MSG_DONTWAIT | MSG_TRUNC);
	if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
		return 0;
	}
	if (n <= 0 || n >= sizeof(buf) || memchr(buf, '\0', n) != NULL) {
		domain_disconnect(wm);
		return 0;
	}
	buf[n] = '\0';
	char *tail, *op = strtok_r(buf, " ", &tail);
	if (op == NULL) {
		domain_disconnect(wm);
		return 0;
	}
	uint64_t serial = domain_number(strtok_r(NULL, " ", &tail));
	if (serial == 0) {
		domain_disconnect(wm);
		return 0;
	}
	if (strcmp(op, "track_launch") == 0 && wm->activation) {
		const char *name = strtok_r(NULL, " ", &tail);
		if (!name || strlen(name) != 32 || strspn(name, "0123456789abcdefABCDEF") != 32 ||
				strtok_r(NULL, " ", &tail)) {
			domain_disconnect(wm);
			return 0;
		}
		struct tracked_launch *launch = calloc(1, sizeof(*launch));
		struct wlr_xdg_activation_token_v1 *token = launch ?
			wlr_xdg_activation_v1_add_token(wm->activation, name) : NULL;
		if (!token) {
			free(launch);
			domain_disconnect(wm);
			return 0;
		}
		launch->after = wm->next_window_id;
		launch->destroy.notify = launch_token_destroyed;
		wl_signal_add(&token->events.destroy, &launch->destroy);
		token->data = launch;
		domain_send(wm, "applied", serial);
		return 0;
	}
	if(strcmp(op,"shortcuts")==0) {
		uint64_t close=domain_number(strtok_r(NULL," ",&tail));
		uint64_t apps=domain_number(strtok_r(NULL," ",&tail));
		uint64_t settings=domain_number(strtok_r(NULL," ",&tail));
		uint64_t node=domain_number(strtok_r(NULL," ",&tail));
		if(strtok_r(NULL," ",&tail) || !nested_seat_set_shortcuts(wm->seat,close,apps,settings,node)) {
			domain_disconnect(wm);
			return 0;
		}
		domain_send(wm,"applied",serial);
		return 0;
	}
	if (strcmp(op,"cryo")==0) {
		// desktopd holds a Node's windows before it freezes their processes
		// and releases them after it thaws them.
		char *mode=strtok_r(NULL," ",&tail);
		bool hold=mode && strcmp(mode,"hold")==0;
		if (!mode || (!hold && strcmp(mode,"release")!=0)) {
			domain_disconnect(wm);
			return 0;
		}
		for(char *token;(token=strtok_r(NULL," ",&tail))!=NULL;) {
			uint64_t id=domain_number(token);
			if(!id) { domain_disconnect(wm); return 0; }
			struct xdg_view *view=find_view(wm,id);
			if(!view || view->frozen==hold) continue;
			view->frozen=hold;
			if(hold) nested_seat_clear_selection_from(wm->seat,wl_resource_get_client(view->toplevel->base->resource));
		}
		nested_seat_refocus(wm->seat);
		domain_send(wm,"applied",serial);
		return 0;
	}
	if (strcmp(op,"prepare") == 0 && home_fleet(wm) && strtok_r(NULL," ",&tail)==NULL) {
		// Prepare confirms a live Home without changing projection, app
		// layout or input. Desktopd resolves live members again at reveal.
		domain_send(wm,"applied",serial);
		return 0;
	}
	if (strcmp(op,"reveal")==0) {
		struct domain_member members[NODE_WINDOWS]={0};
		enum node_layout mode;
		if(!home_fleet(wm) || !read_layout(strtok_r(NULL," ",&tail),&mode) ||
				!read_members(&tail,members)) {
			domain_disconnect(wm);
			return 0;
		}
		const struct node_departure departure=node_departure_begin(wm);
		wm->strip_offset=0;
		wm->cycle_count=0;picker_hide(wm);
		wm->default_node_active=wm->home_active=false;
		pin_reset_layout(wm);
		wm->domain_active=true;
		wm->layout=mode;
		project_named(wm,members,true);
		node_departure_finish(wm,&departure);
		select_projection(wm);
		// Desktopd hears of the switch once its first frame is on screen.
		wm->reveal_ack=serial;
		wlr_output_schedule_frame(wm->output);
		return 0;
	}
	struct xdg_view *preferred=NULL;
	uint64_t preferred_id=0;
	if(strcmp(op,"layout")==0 || strcmp(op,"next")==0) node_motion_settle(wm);
	if (strcmp(op, "home") == 0 || strcmp(op, "overview") == 0 || strcmp(op, "home_node") == 0 || strcmp(op, "home_node_window") == 0) {
		wm->strip_offset=0;
		wm->cycle_count=0;picker_hide(wm);
		bool with_target=strcmp(op,"home_node_window")==0;
		bool default_node=with_target || strcmp(op,"home_node")==0;
		enum node_layout mode=FLOW;
		char *layout=strtok_r(NULL," ",&tail);
		uint64_t target=with_target?domain_number(strtok_r(NULL," ",&tail)):0;
		// An earlier desktopd sends only the Home projection ID.
		if ((layout && (!default_node || !read_layout(layout,&mode) ||
				(!flow_layout(mode) && mode!=STAGE))) || (with_target && (!layout || !target)) ||
				strtok_r(NULL," ",&tail)) {
			domain_disconnect(wm);
			return 0;
		}
		const struct node_departure departure=node_departure_begin(wm);
		preferred=target?prefer_window(wm,target,NULL):NULL;
		clear_slots(wm);
		wm->default_node_active=default_node;
		wm->home_active = true;
		if(default_node) pin_reset_layout(wm);
		wm->layout=mode;
		project_home(wm,true);
		node_departure_finish(wm,&departure);
		select_projection(wm);
		focus_preferred(wm,preferred);
		domain_send(wm, "applied", serial);
		return 0;
	}
	if (strcmp(op, "inbox") == 0) {
		struct xdg_view *views[NODE_WINDOWS];
		struct domain_member members[NODE_WINDOWS]={0};
		bool project=false;
		int count=0;
		for(char *token; (token=strtok_r(NULL," ",&tail))!=NULL;) {
			// A single move out of the shown Node carries its remaining members.
			if(strcmp(token,"project")==0) {
				if(count!=1 || !named_view(wm) || !read_members(&tail,members)) { domain_disconnect(wm); return 0; }
				project=true;
				break;
			}
			uint64_t id=domain_number(token);
			if(!id || count==NODE_WINDOWS) { domain_disconnect(wm); return 0; }
			views[count++]=find_view(wm,id);
		}
		if(!count) { domain_disconnect(wm); return 0; }
		// A view that closed while the request was in flight needs no move.
		for(int i=0;i<count;i++) if(views[i] && views[i]->assigned) {
			views[i]->assigned=false;
			reset_node_geometry(views[i]);
		}
		if(project) refresh_named(wm,members);
		if(wm->home_active) refresh_home(wm);
		domain_send(wm,"applied",serial);
		return 0;
	}
	if (strcmp(op, "assigned") == 0 || strcmp(op, "docked") == 0) {
		uint64_t id = domain_number(strtok_r(NULL, " ", &tail));
		char *operation = strtok_r(NULL, " ", &tail);
		struct domain_member members[NODE_WINDOWS] = {0};
		if (id == 0 || (operation != NULL &&
				(strcmp(operation, "project") != 0 || !named_view(wm) ||
				!read_members(&tail, members)))) {
			domain_disconnect(wm);
			return 0;
		}
		struct xdg_view *view = find_view(wm, id);
		if (view != NULL) {
			view->assigned = true;
			if(strcmp(op,"docked")==0) view->home_marker=true;
			view->home_order = 0;
			if (wm->home_active) {
				refresh_home(wm);
			}
		}
		if (operation != NULL) {
			refresh_named(wm, members);
		}
		domain_send(wm, "applied", serial);
		return 0;
	}
	if (strcmp(op, "layout") == 0 && node_view(wm)) {
		if (!read_layout(strtok_r(NULL, " ", &tail), &wm->layout) ||
				strtok_r(NULL, " ", &tail) != NULL) {
			domain_disconnect(wm);
			return 0;
		}
		if(wm->default_node_active)project_home(wm,true);
		else project_named(wm,wm->members,true);
	} else if (strcmp(op, "next") == 0 && node_view(wm) && (wm->layout == STACK || is_flow(wm) || is_stage(wm)) &&
			strtok_r(NULL, " ", &tail) == NULL) {
		if (is_flow(wm) || is_stage(wm)) {
			for(int step=1;step<=wm->visible_count;step++) {
				int slot=(wm->focused?wm->focused->slot:-1)+step;
				struct xdg_view *target=wm->slots[slot%wm->visible_count];
				if(target) {
					if(target!=wm->focused) strip_focus_view(wm,target);
					break;
				}
			}
			domain_send(wm,"applied",serial);
			return 0;
		}
		if (wm->visible_count > 0) {
			struct xdg_view *top = best_view(wm, true);
			int next = top != NULL ? (top->slot + 1) % wm->visible_count : 1 % wm->visible_count;
			strip_focus_view(wm,wm->slots[next]);
		}
	} else if (strcmp(op, "node") == 0 || strcmp(op, "focus") == 0 || strcmp(op, "node_window") == 0) {
		struct domain_member members[NODE_WINDOWS] = {0};
		enum node_layout mode = TILING;
		bool with_target=strcmp(op,"node_window")==0;
		if ((strcmp(op, "focus") != 0 && !read_layout(strtok_r(NULL, " ", &tail), &mode)) ||
				(with_target && !(preferred_id=domain_number(strtok_r(NULL," ",&tail)))) ||
				!read_members(&tail, members)) {
			domain_disconnect(wm);
			return 0;
		}
		const struct node_departure departure=node_departure_begin(wm);
		preferred=preferred_id?prefer_window(wm,preferred_id,members):NULL;
		wm->strip_offset=0;
		wm->cycle_count=0;picker_hide(wm);
		wm->default_node_active=wm->home_active = false;
		pin_reset_layout(wm);
		wm->domain_active = true;
		wm->layout = mode;
		project_named(wm, members,true);
		node_departure_finish(wm,&departure);
		select_projection(wm);
		focus_preferred(wm,preferred);
		domain_send(wm, "applied", serial);
		return 0;
	} else {
		domain_disconnect(wm);
		return 0;
	}
	select_projection(wm);
	domain_send(wm, "applied", serial);
	return 0;
}

static bool request_view_minimize(struct xdg_view *view,bool whole_group) {
	struct nested *wm=view->wm;
	if(!view->mapped || (!whole_group && view->minimized) || !wm->domain_active ||
			wm->cleaning || tab_front(view)!=view) return false;
	// Minimize is local visibility, not an unmap, Domain change, or
	// process suspension. Keep the slot and the saved client geometry.
	struct xdg_view *group[FLOW_GROUP_MAX];
	int n=view->slot>=0?group_members(wm,view,group,is_stage(wm) && !whole_group):0;
	if((n>=2)!=whole_group)return false;
	if(wm->maximize.view==view)maximize_finish(wm);
	if(n<2) {group[0]=view;n=1;}
	struct flow_shift shift=view->slot>=0?flow_shift_begin(wm):(struct flow_shift){0};
	struct xdg_view *previous=wm->focused;
	double from[FLOW_GROUP_MAX];
	for(int i=0;i<n;i++) from[i]=tray_flight_amount(wm,group[i],1);
	tray_flights_clear(wm);
	if(view->slot>=0 && (is_flow(wm) || is_stage(wm))) {
		wm->strip_offset=strip_goal(wm,view,wm->strip_offset);
		wm->strip_hover=0;
		for(int i=0;i<n;i++)tray_flight_start(wm,group[i],i,false,(struct wlr_box){0},from[i]);
	}
	for(int i=0;i<n;i++) {
		struct xdg_view *part=group[i];
		part->minimized=true;
		if (wm->resize.view==part) resize_cancel(wm);
		if(wm->drag==part) {wm->drag=NULL;wm->group_grab.source=0;}
		if(wm->group_join.id==part->id)wm->group_join.id=0;
		if(wm->mode_slide_view==part) mode_slide_finish(wm);
	}
	if(view->slot<0) return true;
	bool had_focus=previous && previous->minimized;
	if(had_focus || (is_stage(wm) && stage_same_unit(wm,wm->stage_painted,view)) || !is_stage(wm))
		present_node(wm,had_focus,0);
	if(flow_shift_finish(wm,&shift)) present_flow(wm);
	if(had_focus && wm->focused && is_stage(wm)) stage_prime(wm->focused);
	struct wlr_surface *fallback=view_target(wm);
	// A newly mapped neighbour may not have a focus rank yet.
	for(int i=0;had_focus && !fallback && i<wm->visible_count;i++) {
		struct xdg_view *next=wm->slots[i];
		if(!next->frame->node.enabled) continue;
		fallback=next->toplevel->base->surface;
		remember_focus(wm,fallback);
	}
	for(int i=0;i<n;i++)nested_seat_forget(wm->seat,group[i]->toplevel->base->surface,fallback);
	nested_seat_refresh(wm->seat);
	wlr_output_schedule_frame(wm->output);
	if(view->home_marker && !whole_group && wm->map_pointer &&
			wl_resource_get_version(wm->map_pointer)>=MOTHERSHIP_MAP_POINTER_V1_HOME_TAP_SINCE_VERSION)
		mothership_map_pointer_v1_send_home_tap(wm->map_pointer);
	return true;
}

// The former group settings requests retain their wire positions.
static void map_pointer_group_query(struct wl_client *client,struct wl_resource *resource,wl_fixed_t x,wl_fixed_t y) {
	(void)client;(void)resource;(void)x;(void)y;
}

static void map_pointer_group_action(struct wl_client *client,struct wl_resource *resource,
		uint32_t hi,uint32_t lo,uint32_t action,int32_t sx,int32_t sy,int32_t gap) {
	(void)client;(void)resource;(void)hi;(void)lo;(void)action;(void)sx;(void)sy;(void)gap;
}

static void on_view_request_maximize(struct wl_listener *listener,void *data) {
	(void)data;
	struct xdg_view *view=wl_container_of(listener,view,request_maximize);
	set_view_maximized(view,view->toplevel->requested.maximized);
	// XDG Shell requires a configure even when policy keeps the current state.
	if(view->toplevel->base->initialized)
		wlr_xdg_surface_schedule_configure(view->toplevel->base);
}

static void on_view_request_minimize(struct wl_listener *listener,void *data) {
	(void)data;
	struct xdg_view *view=wl_container_of(listener,view,request_minimize);
	request_view_minimize(view,false);
}

// A client header drag follows the gesture the WM already offers for this
// window. Layout owns every other placement, so those requests are ignored.
static void view_client_grab(struct xdg_view *view,struct wlr_seat_client *client,
		uint32_t serial,bool resize) {
	struct nested *wm=view->wm;
	if(view->slot<0 || !view->mapped || view->dialog || !node_view(wm)) return;
	struct xdg_view *members[FLOW_GROUP_MAX];
	bool grouped=group_members(wm,view,members,true)>=2;
	if(!frame_honors_client_grab(view_floats(view),view_maximized(view),grouped,true,resize)) return;
	struct wlr_surface *surface=view->toplevel->base->surface;
	nested_seat_client_grab(wm->seat,surface,client,serial,
		(struct nested_hit){.toplevel=surface,.handle=view,.resize=resize});
}

static void on_view_request_move(struct wl_listener *listener,void *data) {
	struct xdg_view *view=wl_container_of(listener,view,request_move);
	const struct wlr_xdg_toplevel_move_event *event=data;
	view_client_grab(view,event->seat,event->serial,false);
}

static void on_view_request_resize(struct wl_listener *listener,void *data) {
	struct xdg_view *view=wl_container_of(listener,view,request_resize);
	const struct wlr_xdg_toplevel_resize_event *event=data;
	// The Float resize grows from the lower-right corner only.
	if(!event->edges || (event->edges&~(WLR_EDGE_BOTTOM|WLR_EDGE_RIGHT))) return;
	view_client_grab(view,event->seat,event->serial,true);
}

static void remove_view(struct xdg_view *);
static void project_new_view(struct xdg_view *);

static struct xdg_view *view_dialog_parent(struct xdg_view *view) {
	struct wlr_xdg_toplevel *toplevel=view->toplevel;
	struct wl_client *client=wl_resource_get_client(toplevel->resource);
	bool cosmic_chooser=!toplevel->parent && toplevel->app_id &&
		strcmp(toplevel->app_id,"com.system76.CosmicFiles")==0;
	struct xdg_view *candidate, *owner=NULL;
	int matches=0;
	wl_list_for_each(candidate,&view->wm->views,link) {
		if (candidate->toplevel==toplevel->parent) return candidate;
		// COSMIC Terminal embeds the COSMIC Files chooser. It creates a
		// separate toplevel on the same connection without a parent handle.
		if (cosmic_chooser && candidate->mapped && !candidate->dialog &&
				wl_resource_get_client(candidate->toplevel->resource)==client &&
				candidate->toplevel->app_id &&
				strcmp(candidate->toplevel->app_id,"com.system76.CosmicTerm")==0) {
			if (candidate==view->wm->focused) return candidate;
			owner=candidate;
			++matches;
		}
	}
	return matches==1 ? owner : NULL;
}

static void catalogue_view(struct xdg_view *view) {
	if (view->catalogued || view->dialog || view->wm->domain_fd<0) return;
	pid_t pid=0;
	wl_client_get_credentials(wl_resource_get_client(view->toplevel->resource),&pid,NULL,NULL);
	char packet[80];
	int n=pid>0 && view->launch_token[0] ?
		snprintf(packet,sizeof(packet),"new %" PRIu64 " %ld %s",view->id,(long)pid,view->launch_token) :
		pid>0 ? snprintf(packet,sizeof(packet),"new %" PRIu64 " %ld",view->id,(long)pid) :
		snprintf(packet,sizeof(packet),"new %" PRIu64,view->id);
	view->catalogued=domain_write(view->wm,packet,n);
	if (view->catalogued && valid_app_id(view->toplevel->app_id)) publish_app_id(view);
}

static void attach_dialog(struct xdg_view *view,struct xdg_view *parent) {
	struct nested *wm=view->wm;
	for (struct xdg_view *ancestor=parent; ancestor; ancestor=ancestor->dialog_parent)
		if (ancestor==view) return;
	view->dialog_parent=parent;
	if (!view->dialog) {
		view->dialog=true;
		if (view->slot>=0) remove_view(view);
		node_motion_forget(view);
		if (view->catalogued) {
			domain_send(wm,"close",view->id);
			view->catalogued=view->assigned=false;
		}
		wlr_scene_node_reparent(&view->frame->node,wm->dialog_tree);
		wlr_scene_node_set_position(&view->content->node,0,0);
		wlr_scene_node_set_position(&view->popups->node,0,0);
		wlr_scene_node_set_enabled(&view->content->node,true);
		wlr_scene_node_set_enabled(&view->popups->node,true);
		wlr_scene_subsurface_tree_set_clip(&view->tree->node,NULL);
		if (view->chrome) window_chrome_show(view->chrome,false);
		if (view->bar) wlr_scene_node_set_enabled(&view->bar->node,false);
		if (view->grip) wlr_scene_node_set_enabled(&view->grip->node,false);
		set_view_decoration(view,false);
		if (view->configured_maximized) wlr_xdg_toplevel_set_maximized(view->toplevel,false);
		if (view->configured_stage) wlr_xdg_toplevel_set_tiled(view->toplevel,0);
		view->configured_maximized=view->configured_stage=false;
		view->configure_w=view->configure_h=0;
		wlr_xdg_toplevel_set_size(view->toplevel,0,0);
	}
	wl_list_remove(&view->dialog_link);
	wl_list_insert(&wm->dialogs,&view->dialog_link);
	wlr_scene_node_raise_to_top(&view->frame->node);
	place_dialogs(wm);
	nested_seat_refresh_dialog(wm->seat);
	nested_seat_refresh(wm->seat);
}

static void on_view_parent(struct wl_listener *listener,void *data) {
	(void)data;
	struct xdg_view *view=wl_container_of(listener,view,set_parent);
	if (!view->mapped || view->wm->cleaning) return;
	struct xdg_view *parent=view_dialog_parent(view);
	if (parent) {
		attach_dialog(view,parent);
	} else if (view->dialog && view->dialog_parent && view->dialog_parent->mapped &&
			view->dialog_parent->toplevel->base->surface->mapped) {
		// An explicit unparent request from a live owner makes the
		// surface independent. When the owner disappears, keep the
		// chooser hidden until its client reparents or remaps it.
		project_new_view(view);
		nested_seat_refresh_dialog(view->wm->seat);
	}
}

static void project_new_view(struct xdg_view *view) {
	struct nested *wm = view->wm;
	if (view->dialog) {
		view->dialog=false;
		view->dialog_parent=NULL;
		wl_list_remove(&view->dialog_link);
		wl_list_init(&view->dialog_link);
		wlr_scene_node_set_enabled(&view->frame->node,false);
		wlr_scene_node_reparent(&view->frame->node,wm->app_tree);
		if (view->configured_stage) wlr_xdg_toplevel_set_tiled(view->toplevel,0);
		view->configured_stage=false;
		view->configure_w=view->configure_h=0;
		wlr_xdg_toplevel_set_size(view->toplevel,0,0);
	}
	catalogue_view(view);
	if (!wl_list_empty(&view->pin_link) && wm->output) wlr_output_schedule_frame(wm->output);
	view->focus_on_show = wm->domain_active;
	if (wm->home_active) {
		refresh_home(wm);
	} else if (named_view(wm)) {
		refresh_named(wm, wm->members);
	} else if (!wm->domain_active) {
		for (int i = 0; i < HOME_WINDOWS; ++i) {
			if (wm->slots[i] == NULL) {
				view->slot = i;
				wm->slots[i] = view;
				wlr_scene_node_set_enabled(&view->frame->node, true);
				place_view(view);
				nested_seat_refresh(wm->seat);
				fprintf(stderr, "WINDOW_MAPPED=%" PRIu64 " SLOT=%d\n", view->id, i);
				break;
			}
		}
	}
	if (view->catalogued) domain_send(wm, "map", view->id);
}

static void on_view_map(struct wl_listener *listener, void *data) {
	struct xdg_view *view = wl_container_of(listener, view, map);
	struct nested *wm=view->wm;
	view->mapped=true;
	if(!view->cast) view->cast=screencast_window_add(wm->screencast,view->toplevel,view->id,
		view->toplevel->title,view->toplevel->app_id);
	view->opening=(struct window_unfold){0};
	for(int i=0;i<FLOW_GROUP_MAX;i++) {
		if(wm->window_close[i].id!=view->id) continue;
		view->opening.from=wm->window_close[i].fold.progress;
		bool stage_closing=window_stage_closing(wm);
		window_close_clear(wm,i);
		if(stage_closing) present_stage(wm);
		break;
	}
	struct xdg_view *parent=view_dialog_parent(view);
	if (parent) attach_dialog(view,parent);
	else {
		view->tab_rule=false;
		if (float_rule_match(wm,view->toplevel->app_id,view->toplevel->title)) {
			struct wlr_box geometry=view->toplevel->base->geometry;
			view->rule_float=view->flowed_out=view->tab_rule=true;
			view->rule_w=geometry.width;
			view->rule_h=geometry.height;
		}
		view->opening_pending=window_motion_allowed(wm);
		project_new_view(view);
	}
}

static void remove_view(struct xdg_view *view) {
	struct nested *wm = view->wm;
	node_motion_forget(view);
	window_return_preview_hide(view->return_preview);
	if (wm->resize.view==view) resize_cancel(wm);
	if(wm->maximize.view==view)maximize_finish(wm);
	if (wm->drag == view) {
		wm->drag = NULL;
	}
	if (wm->home_active) {
		refresh_home(wm);
		return;
	}
	if (named_view(wm)) {
		refresh_named(wm, wm->members);
		return;
	}
	if (view->slot < 0) {
		return;
	}
	struct xdg_view *other = wm->slots[1 - view->slot];
	wm->slots[view->slot] = NULL;
	view->slot = -1;
	wlr_scene_node_set_enabled(&view->frame->node, false);
	struct wlr_surface *fallback = other != NULL && !wm->cleaning &&
		other->tree != NULL && other->frame->node.enabled ?
		other->toplevel->base->surface : NULL;
	nested_seat_forget(wm->seat, view->toplevel->base->surface, fallback);
}

static void on_view_unmap(struct wl_listener *listener, void *data) {
	struct xdg_view *view = wl_container_of(listener, view, unmap);
	struct nested *wm=view->wm;
	tab_leave(view);
	if(view->wm->tab_hold.id==view->id) tab_hold_clear(view->wm);
	view->tab_apart=false;
	screencast_window_remove(view->cast);
	view->cast=NULL;
	screenshot_remove_target(view->wm, view->id);
	owned_preview_clear(&view->preview_copy);
	attention_clear(wm,view);
	view->minimized=false;
	view->mapped = false;
	view->focus_on_show = false;
	view->opening_pending=false;
	view->opening.started=0;
	if(wm->home_close_id==view->id) {
		wm->home_close_id=0;
		if(!wm->cleaning && wm->map_pointer &&
				wl_resource_get_version(wm->map_pointer)>=MOTHERSHIP_MAP_POINTER_V1_HOME_WINDOW_CLOSED_SINCE_VERSION)
			mothership_map_pointer_v1_send_home_window_closed(wm->map_pointer,view->id>>32,(uint32_t)view->id);
	}
	if (view->dialog) {
		wlr_scene_node_set_enabled(&view->frame->node,false);
		if (!view->wm->cleaning) {
			place_dialogs(view->wm);
			nested_seat_refresh_dialog(view->wm->seat);
			nested_seat_refresh(view->wm->seat);
		}
		return;
	}
	remove_view(view);
	if (!view->wm->cleaning && place_dialogs(view->wm)) nested_seat_refresh_dialog(view->wm->seat);
	if (!wl_list_empty(&view->pin_link) && view->wm->output && !view->wm->cleaning)
		wlr_output_schedule_frame(view->wm->output);
	if (view->catalogued && !view->wm->cleaning) {
		domain_send(view->wm, "unmap", view->id);
	}
}

static void on_view_tree_destroy(struct wl_listener *listener, void *data) {
	struct xdg_view *view = wl_container_of(listener, view, tree_destroy);
	wl_list_remove(&listener->link);
	view->tree = NULL;
}

static void on_view_ping_timeout(struct wl_listener *,void *);

static void on_view_title(struct wl_listener *listener,void *data) {
	(void)data;
	struct xdg_view *view=wl_container_of(listener,view,title);
	screencast_window_update(view->cast,view->toplevel->title,view->toplevel->app_id);
	if (!view->wm->cleaning) {
		place_view(tab_front(view));
		if(flow_return_available(view) && view->wm->output) wlr_output_schedule_frame(view->wm->output);
	}
}

static void on_view_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct xdg_view *view = wl_container_of(listener, view, commit);
	struct wlr_surface *surface=view->toplevel->base->surface;
	tab_hold_redraw(view);
	// A callback, input-region or opaque-region-only commit doesn't
	// change the pixels/viewport of an already-owned preview.
	if(surface->current.committed & (WLR_SURFACE_STATE_BUFFER | WLR_SURFACE_STATE_SURFACE_DAMAGE |
			WLR_SURFACE_STATE_BUFFER_DAMAGE | WLR_SURFACE_STATE_TRANSFORM |
			WLR_SURFACE_STATE_SCALE | WLR_SURFACE_STATE_VIEWPORT))
		++view->preview_generation;
	if(view->mapped && view->slot>=0)
		render_debug_surface(view->wm->render_debug,RENDER_APP,view->id,view->toplevel->base->surface);
	if (view->toplevel->base->initial_commit) {
		// wm_capabilities was added in xdg_toplevel version 5.
		if(wl_resource_get_version(view->toplevel->resource)>=5)
			wlr_xdg_toplevel_set_wm_capabilities(view->toplevel,
				view->toplevel->scheduled.wm_capabilities | WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MINIMIZE |
				WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MAXIMIZE);
		set_view_decoration(view,false);
		wlr_xdg_surface_schedule_configure(view->toplevel->base);
	}
	if (view->dialog) {
		if (place_dialogs(view->wm)) nested_seat_refresh_dialog(view->wm->seat);
	} else place_view(view);
	if (view->slot>=0 && (node_strip_active(view->wm) || flow_return_available(view)))
		wlr_output_schedule_frame(view->wm->output);
	if(!wl_list_empty(&view->pin_link) && pin_scene_available(view->wm))
		for(int i=0;i<view->wm->pin.painted_count;i++) if(view->wm->pin.tiles[i].id==view->id) {
			wlr_output_schedule_frame(view->wm->output);
			break;
		}
}

static void on_view_configure(struct wl_listener *listener,void *data) {
	(void)data;
	struct xdg_view *view=wl_container_of(listener,view,configure);
	render_debug_activity(view->wm->render_debug,RENDER_CONFIGURE);
}

static void on_view_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct xdg_view *view = wl_container_of(listener, view, destroy);
	screencast_window_remove(view->cast);
	view->cast=NULL;
	view->toplevel->base->data = NULL;
	pin_forget(view->wm,view);
	if(view->wm->tab_hold.id==view->id) tab_hold_clear(view->wm);
	owned_preview_clear(&view->preview_copy);
	detach_view_decoration(view);
	view->mapped = false;
	group_detach(view);
	if (!view->dialog) remove_view(view);
	struct xdg_view *dialog;
	wl_list_for_each(dialog,&view->wm->dialogs,dialog_link) {
		if (dialog->dialog_parent==view) dialog->dialog_parent=NULL;
	}
	wl_list_remove(&view->dialog_link);
	if (!view->wm->cleaning && view->catalogued) {
		domain_send(view->wm, "close", view->id);
	}
	wl_list_remove(&view->link);
	wl_list_remove(&view->map.link);
	wl_list_remove(&view->unmap.link);
	wl_list_remove(&view->capture_unmap.link);
	wl_list_remove(&view->commit.link);
	wl_list_remove(&view->configure.link);
	wl_list_remove(&view->request_maximize.link);
	wl_list_remove(&view->request_move.link);
	wl_list_remove(&view->request_resize.link);
	wl_list_remove(&view->request_minimize.link);
	wl_list_remove(&view->set_parent.link);
	wl_list_remove(&view->app_id.link);
	wl_list_remove(&view->title.link);
	wl_list_remove(&view->ping_timeout.link);
	wl_list_remove(&view->destroy.link);
	if (view->tree != NULL) {
		wl_list_remove(&view->tree_destroy.link);
	}
	free(view->app_name);
	free(view->status.note);
	if (view->chrome) window_chrome_destroy(view->chrome);
	window_return_preview_destroy(view->return_preview);
	wlr_scene_node_destroy(&view->frame->node);
	free(view->media.title);
	free(view->media.artist);
	free(view->media.art);
	if(view->icon.buffer) wlr_buffer_drop(view->icon.buffer);
	free(view);
}

static void on_toplevel(struct wl_listener *listener, void *data) {
	struct nested *wm = wl_container_of(listener, wm, toplevel);
	struct wlr_xdg_toplevel *toplevel = data;
	struct xdg_view *view = calloc(1, sizeof(*view));
	if (view == NULL) {
		wl_resource_post_no_memory(toplevel->resource);
		return;
	}
	struct wlr_surface *surface = toplevel->base->surface;
	// Capture while the scene's own unmap listener still has the live
	// subsurface tree enabled. Focus and membership use the normal unmap.
	view->capture_unmap.notify=on_view_capture_unmap;
	wl_signal_add(&surface->events.unmap,&view->capture_unmap);
	view->frame = wlr_scene_tree_create(wm->app_tree);
	if (view->frame != NULL) {
		view->content = wlr_scene_tree_create(view->frame);
		view->popups = wlr_scene_tree_create(view->frame);
	}
	if (view->content != NULL && view->popups != NULL) {
		// Keep client menus above the frame chrome and outside the client clip.
		view->tree = wlr_scene_xdg_surface_create(view->content, toplevel->base);
	}
	if (view->tree == NULL) {
		if (view->frame != NULL) {
			wlr_scene_node_destroy(&view->frame->node);
		}
		wl_list_remove(&view->capture_unmap.link);
		free(view);
		wl_resource_post_no_memory(toplevel->resource);
		return;
	}
	view->wm = wm;
	view->toplevel = toplevel;
	toplevel->base->data = view->popups;
	view->id = ++wm->next_window_id;
	view->slot = -1;
	wl_list_init(&view->pin_link);
	wl_list_init(&view->dialog_link);
	wlr_scene_node_set_enabled(&view->frame->node, false);
	view->tree_destroy.notify = on_view_tree_destroy;
	wl_signal_add(&view->tree->node.events.destroy, &view->tree_destroy);
	view->map.notify = on_view_map;
	wl_signal_add(&surface->events.map, &view->map);
	view->unmap.notify = on_view_unmap;
	wl_signal_add(&surface->events.unmap, &view->unmap);
	view->commit.notify = on_view_commit;
	wl_signal_add(&surface->events.commit, &view->commit);
	view->configure.notify=on_view_configure;
	wl_signal_add(&toplevel->base->events.configure,&view->configure);
	view->request_maximize.notify=on_view_request_maximize;
	view->request_move.notify=on_view_request_move;
	wl_signal_add(&toplevel->events.request_move,&view->request_move);
	view->request_resize.notify=on_view_request_resize;
	wl_signal_add(&toplevel->events.request_resize,&view->request_resize);
	wl_signal_add(&toplevel->events.request_maximize,&view->request_maximize);
	view->request_minimize.notify=on_view_request_minimize;
	wl_signal_add(&toplevel->events.request_minimize,&view->request_minimize);
	view->set_parent.notify=on_view_parent;
	wl_signal_add(&toplevel->events.set_parent,&view->set_parent);
	view->destroy.notify = on_view_destroy;
	wl_signal_add(&toplevel->events.destroy, &view->destroy);
	view->app_id.notify = on_view_app_id;
	wl_signal_add(&toplevel->events.set_app_id, &view->app_id);
	view->title.notify=on_view_title;
	wl_signal_add(&toplevel->events.set_title,&view->title);
	view->ping_timeout.notify=on_view_ping_timeout;
	wl_signal_add(&toplevel->base->events.ping_timeout,&view->ping_timeout);
	wl_list_insert(wm->views.prev, &view->link);
}

static void native_output_added(struct wl_listener *listener,void *data) {
	struct nested *wm=wl_container_of(listener,wm,native_added);
	struct wlr_output *output=data;
	// The existing layout is one logical canvas. Publish only the first
	// active connector; do not expose a partially managed second output.
	const char *connector=getenv("MOTHERSHIP_OUTPUT");
	if(!wm->headless_test && connector && *connector && strcmp(connector,output->name)!=0) return;
	if(!wm->output && (wm->headless_test?wlr_output_is_headless(output):wlr_output_is_drm(output))) {
		wm->output=output;
	}
}

static void native_scope_active(struct wl_listener *listener,void *data) {
	(void)data;
	struct nested *wm=wl_container_of(listener,wm,session_active);
	nested_seat_local_active(wm->seat,wm->hw_session->active);
	if(wm->ready && wm->output && wm->hw_session->active) wlr_output_schedule_frame(wm->output);
}

static void native_scope_destroy(struct wl_listener *listener,void *data) {
	(void)data;
	struct nested *wm=wl_container_of(listener,wm,session_destroy);
	wl_list_remove(&wm->session_active.link);
	wl_list_remove(&wm->session_destroy.link);
	wm->hw_session=NULL;
	if(!wm->cleaning) stop(wm,"native seat ended");
}

static void native_logout(void *data) { stop(data,NULL); }

static bool render_capture_key(void *data) {
	struct nested *wm=data;
	return render_debug_toggle(wm->render_debug);
}

enum { IDLE_SECONDS=300, IDLE_CHECK_MS=30000 };
static int64_t monotonic_ms(void) {
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC,&now);
	return now.tv_sec*1000LL+now.tv_nsec/1000000;
}
// A client answers xdg_wm_base pings from its main loop, so silence means the
// app is stuck. Only input to the focused window asks; an idle session sends
// nothing. A silent client is asked again until it answers.
enum { PING_EVERY_MS=2000, PING_TIMEOUT_MS=5000, HUNG_TICK_MS=1000 };

static bool ping_view(struct xdg_view *view) {
	struct wlr_xdg_surface *base=view->toplevel->base;
	if(view->frozen || !view->mapped || !base->initialized || !base->client) return false;
	// The whole client shares one ping; a pending one counts for this window.
	if(!base->client->ping_serial) {
		view->pinged_at=monotonic_ms();
		wlr_xdg_surface_ping(base);
	}
	return true;
}

static void view_hung(struct xdg_view *view,bool hung) {
	struct nested *wm=view->wm;
	if(!hung) view->hung_since=0;
	else if(!view->hung_since) view->hung_since=monotonic_ms()-PING_TIMEOUT_MS;
	view->hung_ping=false;
	if(view->slot>=0 && wm->output && !view->dialog) place_view(view);
}

static int hung_tick(void *data) {
	struct nested *wm=data;
	struct xdg_view *view;
	bool any=false;
	wl_list_for_each(view,&wm->views,link) {
		if(!view->hung_since) continue;
		// A timeout clears hung_ping first, so a settled ping was answered.
		if(view->frozen || !view->mapped || (view->hung_ping && !view->toplevel->base->client->ping_serial)) {
			view_hung(view,false);
			continue;
		}
		any=true;
		if(!view->hung_ping) view->hung_ping=ping_view(view);
		if(view->slot>=0 && wm->output && !view->dialog) place_view(view);
	}
	if(any) wl_event_source_timer_update(wm->hung_timer,HUNG_TICK_MS);
	return 0;
}

static void on_view_ping_timeout(struct wl_listener *listener,void *data) {
	(void)data;
	struct xdg_view *view=wl_container_of(listener,view,ping_timeout);
	struct nested *wm=view->wm;
	if(wm->cleaning || view->frozen || !view->mapped) return;
	if(!wm->hung_timer) wm->hung_timer=wl_event_loop_add_timer(wl_display_get_event_loop(wm->server),hung_tick,wm);
	if(!wm->hung_timer) return;
	view_hung(view,true);
	wl_event_source_timer_update(wm->hung_timer,HUNG_TICK_MS);
}

// Input only resets a timestamp; nothing about it leaves the WM except the
// end of an idle period.
static void seat_activity(void *data) {
	struct nested *wm=data;
	wm->last_input_ms=monotonic_ms();
	if(wm->focused && !wm->focused->hung_since && wm->last_input_ms-wm->focused->pinged_at>=PING_EVERY_MS)
		ping_view(wm->focused);
	if(wm->idle_reported) {
		wm->idle_reported=false;
		domain_send(wm,"active",1);
	}
}
// Report idle once, with the seconds since the last input, so desktopd can
// end a Mission Log segment where the person actually stopped.
static int idle_check(void *data) {
	struct nested *wm=data;
	int64_t quiet=(monotonic_ms()-wm->last_input_ms)/1000;
	if(!wm->idle_reported && wm->domain_source && quiet>=IDLE_SECONDS) {
		wm->idle_reported=true;
		domain_send(wm,"idle",(uint64_t)quiet);
	}
	wl_event_source_timer_update(wm->idle_timer,IDLE_CHECK_MS);
	return 0;
}

static void pip_wake(void *data) {
	struct nested *wm=data;
	if(!wm->cleaning && wm->output) wlr_output_schedule_frame(wm->output);
}

static struct wlr_surface *pip_find_origin(void *data,struct wlr_surface *surface) {
	struct nested *wm=data;
	struct wl_client *client=wl_resource_get_client(surface->resource);
	struct wlr_surface *only=NULL;
	bool ambiguous=false;
	struct xdg_view *view;
	wl_list_for_each(view,&wm->views,link) {
		struct wlr_surface *candidate=view->toplevel->base->surface;
		if(!view->mapped || view->dialog || wl_resource_get_client(candidate->resource)!=client) continue;
		if(view==wm->focused) return candidate;
		if(only) ambiguous=true;
		only=candidate;
	}
	return ambiguous?NULL:only;
}

static void pip_focus_origin(void *data,struct wlr_surface *surface) {
	struct nested *wm=data;
	struct xdg_view *view;
	wl_list_for_each(view,&wm->views,link) {
		if(view->toplevel->base->surface!=surface || !view->mapped) continue;
		if(tab_show(wm,view)) break;
		if(view->catalogued && wm->map_pointer && wl_resource_get_version(wm->map_pointer)>=
				MOTHERSHIP_MAP_POINTER_V1_PIP_FOCUS_ORIGIN_SINCE_VERSION)
			mothership_map_pointer_v1_send_pip_focus_origin(wm->map_pointer,view->id>>32,(uint32_t)view->id);
		break;
	}
}

static bool pip_request_drag(void *data,struct wlr_surface *surface,
		struct wl_resource *seat,uint32_t serial,bool resize) {
	struct nested *wm=data;
	return nested_seat_pip_grab(wm->seat,surface,seat,serial,resize);
}

static bool create_input_seat(struct nested *wm,struct wl_display *parent) {
	wm->seat=nested_seat_create(wm->server,parent,parent?wlr_wl_output_get_surface(wm->output):NULL,
		hit_view,remember_focus,move_cursor,start_view_move,update_view_move,map_contact,
		map_weapon,activate_chrome,scroll_flow,scroll_node_strip,cycle_window,home_key_tap,node_panel_key,node_number,
		node_switch,close_focused_window,reorder_focused_window,render_capture_key,wm);
	if (!wm->seat) return false;
	nested_seat_set_frozen(wm->seat,client_frozen);
	nested_seat_media_bind(wm->seat,media_key);
	nested_seat_meta_bind(wm->seat,meta_key);
	nested_seat_dialog_bind(wm->seat,dialog_keyboard_target);
	nested_seat_screenshot_bind(wm->seat, screenshot_key, screenshot_abort, wm);
	nested_seat_move_bind(wm->seat, move_focused_window);
	nested_seat_activity_bind(wm->seat, seat_activity);
	nested_seat_pin_bind(wm->seat,pin_toggle);
	nested_seat_pick_bind(wm->seat,rule_pick_event);
	nested_seat_brightness_bind(wm->seat,brightness_key);
	nested_seat_card_bind(wm->seat,card_button);
	nested_seat_tab_bind(wm->seat,tab_key);
	nested_seat_focus_bind(wm->seat,attention_focus);
	wm->last_input_ms=monotonic_ms();
	wm->idle_timer=wl_event_loop_add_timer(wl_display_get_event_loop(wm->server),idle_check,wm);
	if(wm->idle_timer) wl_event_source_timer_update(wm->idle_timer,IDLE_CHECK_MS);
	return true;
}

extern void wmLoadDisplay(char *,int *,int *,int *,int *);
extern char *wmSaveDisplay(char *,int,int,int,int);

static struct wlr_output_mode *find_output_mode(struct wlr_output *out,int w,int h,int refresh) {
	struct wlr_output_mode *mode;
	wl_list_for_each(mode,&out->modes,link)
		if(mode->width==w && mode->height==h && mode->refresh==refresh)return mode;
	return NULL;
}

static bool display_fits(int w,int h,int scale) {
	return scale>=100 && scale<=300 && w>=640 && h>=360 &&
		(int64_t)w*100>=640*scale && (int64_t)h*100>=360*scale;
}

static bool headless_display_mode(int w,int h,int refresh) {
	return refresh==60000 && ((w==1280 && h==720) || (w==960 && h==540));
}

static void native_logical_size(struct nested *wm,int w,int h,uint32_t scale) {
	node_motion_settle(wm);
	wm->parent_window.scale_120=scale;
	wm->parent_window.width=(int)lround((double)w*120/scale);
	wm->parent_window.height=(int)lround((double)h*120/scale);
	wlr_scene_rect_set_size(wm->background,wm->parent_window.width,wm->parent_window.height);
}

static bool native_output_state(struct nested *wm,struct wlr_output_state *state,bool saved) {
	struct wlr_output *out=wm->output;
	struct wlr_output_mode *mode=wlr_output_preferred_mode(out);
	int w=mode?mode->width:out->width,h=mode?mode->height:out->height;
	if(w<=0 || h<=0) return false;
	int target_w=0,target_h=0,target_hz=0,percent=0;
	if(saved)wmLoadDisplay(out->name,&target_w,&target_h,&target_hz,&percent);
	struct wlr_output_mode *stored=find_output_mode(out,target_w,target_h,target_hz);
	bool custom=wm->headless_test && headless_display_mode(target_w,target_h,target_hz);
	uint32_t scale=120;
	if((stored || custom) && display_fits(target_w,target_h,percent)) {
		mode=stored;w=target_w;h=target_h;scale=(uint32_t)lround(percent*1.2);
	} else custom=false;
	const char *setting=getenv("MOTHERSHIP_OUTPUT_SCALE");
	if(setting && *setting) {
		char *end;
		double value=strtod(setting,&end);
		if(*end || !isfinite(value) || value<1 || value>3) return false;
		if(display_fits(w,h,lround(value*100)))scale=(uint32_t)lround(value*120.);
	}
	if(mode)wlr_output_state_set_mode(state,mode);
	else if(custom)wlr_output_state_set_custom_mode(state,w,h,target_hz);
	wlr_output_state_set_scale(state,(float)scale/120.f);
	native_logical_size(wm,w,h,scale);
	return true;
}

static void display_query(struct wl_client *client,struct wl_resource *resource) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(resource!=wm->map_pointer || !wm->native_output || !wm->output)return;
	struct wlr_output *out=wm->output;
	char name[160];
	snprintf(name,sizeof(name),"%s%s%s",out->make?out->make:"",
		out->make && out->model?" ":"",out->model?out->model:"");
	mothership_map_pointer_v1_send_display_current(resource,*name?name:out->name,out->name,
		out->width,out->height,wm->headless_test?60000:out->refresh,lround(out->scale*100));
	struct wlr_output_mode *mode;
	wl_list_for_each(mode,&out->modes,link)
		if(display_fits(mode->width,mode->height,100))
			mothership_map_pointer_v1_send_display_mode(resource,mode->width,mode->height,mode->refresh);
	if(wm->headless_test) {
		mothership_map_pointer_v1_send_display_mode(resource,1280,720,60000);
		mothership_map_pointer_v1_send_display_mode(resource,960,540,60000);
	}
	mothership_map_pointer_v1_send_display_done(resource);
}

static void display_apply(struct wl_client *client,struct wl_resource *resource,int32_t w,int32_t h,
		int32_t hz,int32_t scale) {
	(void)client;
	struct nested *wm=wl_resource_get_user_data(resource);
	if(resource!=wm->map_pointer || !wm->native_output || !wm->output)return;
	if(wm->hw_session && !wm->hw_session->active) {
		mothership_map_pointer_v1_send_display_result(resource,0,"The local display is inactive.");
		return;
	}
	if(wm->display_request.pending)return;
	if(wm->output->frame_pending) {
		// DRM cannot modeset over an in-flight page flip. The next frame
		// event processes this Apply before normal rendering resumes.
		wm->display_request.pending=true;
		wm->display_request.w=w;wm->display_request.h=h;
		wm->display_request.hz=hz;wm->display_request.scale=scale;
		wlr_output_schedule_frame(wm->output);
		return;
	}
	display_commit(wm,resource,w,h,hz,scale);
}

static void display_commit(struct nested *wm,struct wl_resource *resource,int w,int h,int hz,int scale) {
	struct wlr_output *out=wm->output;
	struct wlr_output_mode *mode=find_output_mode(out,w,h,hz);
	bool custom=wm->headless_test && headless_display_mode(w,h,hz);
	if((!mode && !custom) || !display_fits(w,h,scale)) {
		mothership_map_pointer_v1_send_display_result(resource,0,"This mode or scale is not available.");
		return;
	}
	uint32_t scale120=(uint32_t)lround(scale*1.2);
	float factor=scale120/120.f;
	uint32_t applied_scale=(uint32_t)lround(factor*100);
	if(w!=out->width || h!=out->height || (!custom && mode!=out->current_mode) || factor!=out->scale) {
		struct wlr_output_state state;
		wlr_output_state_init(&state);
		state.allow_reconfiguration=true;
		if(mode)wlr_output_state_set_mode(&state,mode);
		else wlr_output_state_set_custom_mode(&state,w,h,hz);
		wlr_output_state_set_scale(&state,factor);
		bool applied=wlr_scene_output_build_state(wm->scene_output,&state,NULL) &&
			state.buffer && wlr_output_test_state(out,&state) && wlr_output_commit_state(out,&state);
		wlr_output_state_finish(&state);
		if(!applied) {
			wlr_output_schedule_frame(out);
			mothership_map_pointer_v1_send_display_result(resource,0,"The output rejected the settings. No changes applied.");
			return;
		}
		screenshot_problem(wm, "The display size or scale changed.", true);

		resize_cancel(wm);
		maximize_finish(wm);
		native_logical_size(wm,w,h,scale120);
		window_motion_cancel(wm);
		if(wm->cursor_size)reload_cursor(wm,wm->cursor_size);
		mode_slide_finish(wm);wm->flow_sliding=false;
		wm->drag=NULL;
		if(is_flow(wm)) {arrange_flow(wm,wm->focused);present_flow(wm);}
		else if(is_stage(wm)) present_stage(wm);
		else for(int i=0;i<NODE_WINDOWS;i++) place_view(wm->slots[i]);
		position_panel(wm->panel);
		position_panel(wm->map_hud);
		position_panel(wm->wallpaper);
		position_panel(wm->node_telemetry);
		position_panel(wm->node_switcher);
		nested_seat_local_extent(wm->seat,wm->parent_window.width,wm->parent_window.height);
		nested_seat_refresh(wm->seat);
		wlr_output_schedule_frame(out);
	}
	char *error=wmSaveDisplay(out->name,w,h,hz,applied_scale);
	mothership_map_pointer_v1_send_display_result(resource,error?2:1,error?error:"");
	free(error);
}

int mothership_wm_run(struct mothership_control *control, int stop_read_fd, int domain_fd, const char **reason) {
	if (atomic_load(&control->phase) == STARTUP_INTERRUPTED) {
		*reason = NULL;
		return 0;
	}
	const char *headless=getenv("MOTHERSHIP_NATIVE_TEST_HEADLESS");
	struct nested wm = { .domain_fd = domain_fd,.native_output=control->parent_fd<0,
		.video_frost_tray=MAP_TRAY_HIDDEN,.preview_height=SHELL_PREVIEW_HEIGHT_DEFAULT,.dock_gap=SHELL_DOCK_GAP_DEFAULT,.sent_dock_gap=-1,
		.night={.from=NIGHT_WATCH_MAX_K,.to=NIGHT_WATCH_MAX_K,.shown=NIGHT_WATCH_MAX_K},
		.screenshot.pid_fd = -1 };
	wm.headless_test=wm.native_output && headless && !strcmp(headless,"1");
	wl_list_init(&wm.views);
	wl_list_init(&wm.pin.windows);
	struct wl_display *parent = NULL;
	struct wlr_renderer *renderer = NULL;
	struct wlr_allocator *allocator = NULL;
	struct wl_event_source *stop_source = NULL;
	*reason = "could not create a local Wayland server";
	wm.server = wl_display_create();
	if (wm.server == NULL) {
		goto done;
	}
	struct wl_event_loop *loop = wl_display_get_event_loop(wm.server);
	screenshot_watch_pid(&wm, loop);
	*reason = "could not watch the shutdown signal";
	stop_source = wl_event_loop_add_fd(loop, stop_read_fd, WL_EVENT_READABLE, on_stop_fd, &wm);
	if (stop_source == NULL) {
		goto done;
	}
	if(wm.native_output) {
		*reason="could not open a native DRM/input seat; start from an active local login";
		wm.backend=wm.headless_test?wlr_headless_backend_create(loop):wlr_backend_autocreate(loop,&wm.hw_session);
	} else {
		*reason="could not retain the selected parent Wayland display";
		const int fd=fcntl(control->parent_fd,F_DUPFD_CLOEXEC,0);
		if(fd<0 || (parent=wl_display_connect_to_fd(fd))==NULL) goto done;
		*reason="parent display cannot provide the wlroots Wayland backend";
		wm.backend=wlr_wl_backend_create(loop,parent);
	}
	if(!wm.backend) goto done;
	wm.backend_destroy.notify=on_backend_destroy;
	wl_signal_add(&wm.backend->events.destroy,&wm.backend_destroy);
	if(parent && wl_display_get_error(parent)!=0) goto done;
	if(wm.native_output && !wm.headless_test && !wm.hw_session) goto done;
	if(wm.hw_session) {
		wm.session_active.notify=native_scope_active;
		wm.session_destroy.notify=native_scope_destroy;
		wl_signal_add(&wm.hw_session->events.active,&wm.session_active);
		wl_signal_add(&wm.hw_session->events.destroy,&wm.session_destroy);
	}

	*reason = "could not initialize a renderer for the Wayland backend";
	renderer = wlr_renderer_autocreate(wm.backend);
	if (renderer == NULL || !wlr_renderer_init_wl_display(renderer, wm.server)) {
		goto done;
	}
	*reason = "could not allocate buffers for the nested Wayland output";
	allocator = wlr_allocator_autocreate(wm.backend, renderer);
	if (allocator == NULL) {
		goto done;
	}

	*reason = "could not create the nested Wayland globals or scene";
	wm.scene = wlr_scene_create();
	if (wm.scene == NULL ||
			wlr_compositor_create(wm.server, 5, renderer) == NULL ||
			wlr_subcompositor_create(wm.server) == NULL ||
			wlr_data_device_manager_create(wm.server) == NULL ||
			wlr_viewporter_create(wm.server) == NULL ||
			wlr_fractional_scale_manager_v1_create(wm.server, 1) == NULL) {
		goto done;
	}
	// Terminal and CLI clients (wl-clipboard, arboard) read and write the
	// clipboard through data-control; without it they fall back to X11.
	if (wlr_ext_data_control_manager_v1_create(wm.server, 1) == NULL ||
			wlr_data_control_manager_v1_create(wm.server) == NULL) {
		fprintf(stderr, "Mothership: could not advertise Wayland data control\n");
	}
	const char *presentation=getenv("MOTHERSHIP_EXPERIMENT_PRESENTATION");
	if ((!presentation || strcmp(presentation,"0")!=0) &&
			wlr_presentation_create(wm.server,wm.backend,2) == NULL) {
		fprintf(stderr,"Mothership: could not advertise Wayland presentation feedback\n");
	}
	if (renderer->features.timeline && wm.backend->features.timeline) {
		int drm_fd = wlr_renderer_get_drm_fd(renderer);
		if (drm_fd >= 0) {
			if (wlr_linux_drm_syncobj_manager_v1_create(wm.server, 1, drm_fd) == NULL) {
				fprintf(stderr, "Mothership: could not advertise Wayland explicit sync\n");
			} else {
				fprintf(stderr, "Mothership: Wayland explicit sync enabled\n");
			}
		}
	}
	struct wlr_xdg_shell *xdg_shell = wlr_xdg_shell_create(wm.server, 3);
	wm.activation = wlr_xdg_activation_v1_create(wm.server);
	if (wm.activation) {
		wm.activation->token_timeout_msec = 12000;
		wm.request_activate.notify = on_launch_activation;
		wl_signal_add(&wm.activation->events.request_activate, &wm.request_activate);
	}
	struct wlr_xdg_foreign_registry *foreign=wlr_xdg_foreign_registry_create(wm.server);
	if (foreign) {
		wlr_xdg_foreign_v1_create(wm.server,foreign);
		wlr_xdg_foreign_v2_create(wm.server,foreign);
	}
	struct wlr_xdg_decoration_manager_v1 *decorations=wlr_xdg_decoration_manager_v1_create(wm.server);
	if (xdg_shell == NULL || decorations == NULL) {
		goto done;
	}
	xdg_shell->ping_timeout=PING_TIMEOUT_MS;
	wm.new_decoration.notify=on_new_decoration;
	wl_signal_add(&decorations->events.new_toplevel_decoration,&wm.new_decoration);
	wm.toplevel.notify = on_toplevel;
	wl_signal_add(&xdg_shell->events.new_toplevel, &wm.toplevel);
	wm.new_popup.notify = on_app_popup;
	wl_signal_add(&xdg_shell->events.new_popup, &wm.new_popup);

	if(wm.native_output) {
		*reason="could not set up the local input seat";
		if(!create_input_seat(&wm,NULL) ||
				!nested_seat_attach_local(wm.seat,wm.backend,wm.hw_session,native_logout)) goto done;
		wm.native_added.notify=native_output_added;
		wl_signal_add(&wm.backend->events.new_output,&wm.native_added);
		if(wm.headless_test && !wlr_headless_add_output(wm.backend,1280,720)) goto done;
	}
	*reason="could not start the Wayland backend";
	if(!wlr_backend_start(wm.backend)) goto done;
	if(wm.native_output) {
		*reason="no connected DRM display was available for the native session";
		for(int i=0;!wm.output && !wm.stopping && wm.backend && i<30;i++) {
			if(wl_event_loop_dispatch(loop,100)<0) goto done;
		}
	} else {
		*reason="could not create the nested output";
		if(!nested_parent_open(&wm.parent_window,parent,parent_geometry_changed,parent_closed,&wm)) goto done;
		wm.output=wlr_wl_output_create_from_surface(wm.backend,wm.parent_window.surface);
		if(!wm.output) wm.parent_window.surface=NULL; // The backend owns it even on allocation failure.
	}
	if(!wm.output || wm.stopping) goto done;
	*reason="could not initialize output rendering";

	if (!wlr_output_init_render(wm.output, allocator, renderer)) {
		goto done;
	}
	wm.scene_output = wlr_scene_output_create(wm.scene, wm.output);
	const float color[4]=SHELL_RGBA_F(shell.well,1);
	wm.background = wlr_scene_rect_create(&wm.scene->tree, 800, 600, color);
	if (wm.scene_output == NULL || wm.background == NULL) {
		goto done;
	}
	wm.wallpaper_tree = wlr_scene_tree_create(&wm.scene->tree);
	// The map lies under every Node: an opening Node grows over it, and a
	// closing one uncovers it.
	wm.hud_tree = wlr_scene_tree_create(&wm.scene->tree);
	for(int i=0;i<NODE_LEAVING;i++) {
		struct node_leaving *l=&wm.node_motion.leaving[i];
		if(!(l->root=wlr_scene_tree_create(&wm.scene->tree)) || !(l->tree=wlr_scene_tree_create(l->root)) ||
				!node_contour_init(&l->contour,l->root)) goto done;
	}
	wm.app_tree = wlr_scene_tree_create(&wm.scene->tree);
	if(!node_contour_init(&wm.node_motion.contour,&wm.scene->tree)) goto done;
	wl_list_init(&wm.dialogs);
	if (wm.app_tree) wm.dialog_tree=wlr_scene_tree_create(wm.app_tree);
	wm.maximize_overlay = wlr_scene_tree_create(&wm.scene->tree);
	wm.resize.preview = window_resize_preview_create(&wm.scene->tree);
	wm.pin.tree = wlr_scene_tree_create(&wm.scene->tree);
	struct wlr_scene_tree *pip_tree=wlr_scene_tree_create(&wm.scene->tree);
	if(!pip_tree) goto done;
	wm.pip=pip_shell_create(wm.server,pip_tree,&wm,pip_wake,pip_find_origin,pip_focus_origin,pip_request_drag);
	if(!wm.pip) goto done;
	wm.shell_tree = wlr_scene_tree_create(&wm.scene->tree);
	if (wm.wallpaper_tree == NULL || wm.app_tree == NULL || wm.dialog_tree == NULL || wm.maximize_overlay == NULL ||
			wm.resize.preview == NULL || wm.hud_tree == NULL || wm.shell_tree == NULL ||
			wm.pin.tree == NULL) {
		goto done;
	}
	wm.node_strip_tree=wlr_scene_tree_create(&wm.scene->tree);
	if(!wm.node_strip_tree)goto done;
	wm.node_switcher_tree = wlr_scene_tree_create(&wm.scene->tree);
	if (!wm.node_switcher_tree) goto done;
	const float preview_fallback[4]=SHELL_RGBA_F(shell.well,1);
	const float preview_mark[4]=SHELL_RGBA_F(shell.member_edge,1);
	const float pin_ink[4]=SHELL_RGBA_F(shell.focus,1);
	const float warning_ink[4]=SHELL_RGBA_F(shell.warn,1);
	// Plates stay below every card, whichever card is raised.
	for(int i=0;i<NODE_WINDOWS;i++) for(int j=0;j<2;j++) {
		wm.strip_plate[i][j]=wlr_scene_rect_create(wm.node_strip_tree,1,1,preview_fallback);
		if(!wm.strip_plate[i][j])goto done;
		wlr_scene_node_set_enabled(&wm.strip_plate[i][j]->node,false);
	}
	for(int i=0;i<NODE_WINDOWS;i++) for(int j=0;j<4;j++) {
		wm.group_tray_ring[i][j]=wlr_scene_rect_create(wm.node_strip_tree,1,1,preview_mark);
		if(!wm.group_tray_ring[i][j])goto done;
		wlr_scene_node_set_enabled(&wm.group_tray_ring[i][j]->node,false);
	}
	for(int i=0;i<NODE_WINDOWS;i++) {
		struct wlr_scene_tree *tile=wlr_scene_tree_create(wm.node_strip_tree);
		if(!tile)goto done;
		wm.preview[i].ring=wlr_scene_rect_create(tile,1,1,preview_mark);
		wm.preview[i].background=wlr_scene_rect_create(tile,1,1,preview_fallback);
		wm.preview[i].placeholder=wlr_scene_rect_create(tile,1,1,preview_mark);
		wm.preview[i].image=wlr_scene_buffer_create(tile,NULL);
		if(!wm.preview[i].ring || !wm.preview[i].background || !wm.preview[i].placeholder || !wm.preview[i].image)goto done;
		wm.preview[i].icon=wlr_scene_buffer_create(tile,NULL);
		if(!wm.preview[i].icon)goto done;
		wlr_scene_node_set_enabled(&wm.preview[i].icon->node,false);
		for(int j=0;j<9;j++) {
			wm.preview[i].focus_marks[j]=wlr_scene_rect_create(tile,1,1,preview_mark);
			if(!wm.preview[i].focus_marks[j])goto done;
			wlr_scene_node_set_enabled(&wm.preview[i].focus_marks[j]->node,false);
		}
		for(int j=0;j<4;j++) {
			wm.preview[i].pin_mark[j]=wlr_scene_rect_create(tile,1,1,pin_ink);
			if(!wm.preview[i].pin_mark[j])goto done;
			wlr_scene_node_set_enabled(&wm.preview[i].pin_mark[j]->node,false);
		}
		wm.preview[i].tabs=wlr_scene_buffer_create(tile,NULL);
		if(!wm.preview[i].tabs)goto done;
		wlr_scene_node_set_enabled(&wm.preview[i].tabs->node,false);
		wm.preview[i].attention_sweep=wlr_scene_rect_create(tile,1,1,warning_ink);
		if(!wm.preview[i].attention_sweep)goto done;
		wlr_scene_node_set_enabled(&wm.preview[i].attention_sweep->node,false);
		for(int j=0;j<ATTENTION_ROWS;j++) {
			wm.preview[i].attention[j]=wlr_scene_rect_create(tile,1,1,warning_ink);
			if(!wm.preview[i].attention[j])goto done;
			wlr_scene_node_set_enabled(&wm.preview[i].attention[j]->node,false);
		}
	}
	wm.strip_marker_tree=wlr_scene_tree_create(wm.node_strip_tree);
	if(!wm.strip_marker_tree)goto done;
	for(int j=0;j<9;j++) {
		wm.strip_marker[j]=wlr_scene_rect_create(wm.strip_marker_tree,1,1,preview_mark);
		if(!wm.strip_marker[j])goto done;
		wlr_scene_node_set_enabled(&wm.strip_marker[j]->node,false);
	}
	wlr_scene_node_set_enabled(&wm.node_strip_tree->node,false);
	wm.stage_overlay=wlr_scene_tree_create(&wm.scene->tree);
	if(!wm.stage_overlay) goto done;
	wlr_scene_node_place_below(&wm.stage_overlay->node,&wm.node_strip_tree->node);
	wm.picker_tree=wlr_scene_tree_create(&wm.scene->tree);
	if(!wm.picker_tree) goto done;
	wlr_scene_node_set_enabled(&wm.picker_tree->node,false);
	for(int i=0;i<NODE_WINDOWS;i++) {
		wm.picker_preview[i]=wlr_scene_buffer_create(wm.picker_tree,NULL);
		if(!wm.picker_preview[i]) goto done;
		wm.picker_icon[i]=wlr_scene_buffer_create(wm.picker_tree,NULL);
		if(!wm.picker_icon[i]) goto done;
		wlr_scene_node_set_enabled(&wm.picker_icon[i]->node,false);
		for(int j=0;j<ATTENTION_ROWS;j++) {
			wm.picker_attention[i][j]=wlr_scene_rect_create(wm.picker_tree,1,1,warning_ink);
			if(!wm.picker_attention[i][j]) goto done;
			wlr_scene_node_set_enabled(&wm.picker_attention[i][j]->node,false);
		}
	}
	wm.picker_scale=150;
	wm.picker_focus_tree=wlr_scene_tree_create(&wm.scene->tree);
	if(!wm.picker_focus_tree) goto done;
	wlr_scene_node_set_enabled(&wm.picker_focus_tree->node,false);
	wm.picker_beam.scene=wlr_scene_buffer_create(wm.picker_focus_tree,NULL);
	if(!wm.picker_beam.scene) goto done;
	const float focus_background[4]=SHELL_RGBA_F(shell.glass,1);
	wm.picker_focus_face=wlr_scene_rect_create(wm.picker_focus_tree,1,1,focus_background);
	if(!wm.picker_focus_face)goto done;
	for(int i=0;i<FLOW_GROUP_MAX;i++) {
		wm.picker_focus_image[i]=wlr_scene_buffer_create(wm.picker_focus_tree,NULL);
		if(!wm.picker_focus_image[i])goto done;
	}
	for(int i=0;i<9;i++) {
		wm.picker_focus_marks[i]=wlr_scene_rect_create(wm.picker_focus_tree,1,1,preview_mark);
		if(!wm.picker_focus_marks[i]) goto done;
	}
	wm.rule_pick.overlay=wlr_scene_buffer_create(&wm.scene->tree,NULL);
	if(!wm.rule_pick.overlay) goto done;
	wlr_scene_node_set_enabled(&wm.rule_pick.overlay->node,false);
	wm.group_ghost=wlr_scene_buffer_create(&wm.scene->tree,NULL);
	if(!wm.group_ghost)goto done;
	wlr_scene_node_set_enabled(&wm.group_ghost->node,false);
	for(int i=0;i<9;i++) {
		wm.group_marks[i]=wlr_scene_rect_create(&wm.scene->tree,1,1,preview_mark);
		if(!wm.group_marks[i])goto done;
		wlr_scene_node_set_enabled(&wm.group_marks[i]->node,false);
	}
	if (wm.domain_fd >= 0) {
		struct wlr_layer_shell_v1 *layer = wlr_layer_shell_v1_create(wm.server, 4);
		if (layer == NULL ||
				wl_global_create(wm.server,&mothership_map_pointer_v1_interface,mothership_map_pointer_v1_interface.version,&wm,map_pointer_bind)==NULL) {
			goto done;
		}
		wm.new_panel.notify = on_new_panel;
		wl_signal_add(&layer->events.new_surface, &wm.new_panel);
	}

	wm.video_frost=video_frost_create(wm.wallpaper_tree,wm.output);
	const char *scene_glass_opt_in=getenv("MOTHERSHIP_EXPERIMENT_GRID_FROST");
	const bool shell_glass=wlr_renderer_is_gles2(renderer) &&
		(!scene_glass_opt_in || strcmp(scene_glass_opt_in,"0")!=0);
	if(shell_glass)
		for(unsigned i=0;i<SCENE_GLASS_COUNT;i++)
			wm.scene_glass[i].glass=scene_glass_create(wm.output,wm.shell_tree);
	wm.frame.notify = on_frame;
	wl_signal_add(&wm.output->events.frame, &wm.frame);
	wm.output_destroy.notify = on_output_destroy;
	wl_signal_add(&wm.output->events.destroy, &wm.output_destroy);
	struct wlr_output_state initial;
	wlr_output_state_init(&initial);
	wlr_output_state_set_enabled(&initial, true);
	*reason = "could not enable the output and submit its first frame";
	bool presented =
		(wm.native_output?native_output_state(&wm,&initial,true):output_geometry(&wm,&initial)) &&
		wlr_scene_output_build_state(wm.scene_output, &initial, NULL) &&
		initial.buffer != NULL &&
		wlr_output_commit_state(wm.output, &initial);
	wlr_output_state_finish(&initial);
	if(!presented && wm.native_output && wm.output && !wm.stopping) {
		wlr_output_state_init(&initial);
		wlr_output_state_set_enabled(&initial,true);
		presented=native_output_state(&wm,&initial,false) &&
			wlr_scene_output_build_state(wm.scene_output,&initial,NULL) &&
			initial.buffer && wlr_output_commit_state(wm.output,&initial);
		wlr_output_state_finish(&initial);
	}
	if (!presented || wm.stopping || (parent && wl_display_get_error(parent)!=0)) {
		goto done;
	}
	wlr_output_create_global(wm.output, wm.server);
	if(!reload_cursor(&wm,wmLoadCursorSize())) reload_cursor(&wm,24);

	*reason="could not create the Wayland input seat";
	if(parent && !create_input_seat(&wm,parent)) goto done;
	if(wm.native_output)
		nested_seat_local_extent(wm.seat,wm.parent_window.width,wm.parent_window.height);
	// Text input is optional: without it, ordinary keyboard input still works.
	wm.input_method_tree=wlr_scene_tree_create(&wm.scene->tree);
	if(wm.input_method_tree)
		wm.input_method=input_method_relay_create(wm.server,nested_seat_wlr_seat(wm.seat),
			nested_seat_keyboard(wm.seat),wm.input_method_tree,input_method_place_surface,
			input_method_refresh,&wm);
	if(wm.input_method) {
		nested_seat_input_method_bind(wm.seat,wm.input_method);
		input_method_relay_authorize(wm.input_method,wm.screenshot.identity.input_method);
	} else fprintf(stderr,"Mothership: Wayland input methods are unavailable\n");
	wm.screencast=screencast_create(wm.server,renderer,allocator,&transmit_hooks,&wm);
	if(wm.screencast) screencast_authorize(wm.screencast,wm.screenshot.identity.capture);
	else fprintf(stderr,"Mothership: Transmit capture is unavailable\n");
	wl_display_set_global_filter(wm.server,wm_global_filter,&wm);

	*reason = "could not bind a distinct child Wayland socket in XDG_RUNTIME_DIR";
	const char *socket = wl_display_add_socket_auto(wm.server);
	if (socket == NULL) {
		goto done;
	}
	if (wm.domain_fd >= 0) {
		*reason = "could not watch the desktopd control connection";
		wm.domain_source = wl_event_loop_add_fd(loop, wm.domain_fd,
			WL_EVENT_READABLE, on_domain_fd, &wm);
		wm.domain_active = wm.home_active = true;
		nested_seat_switch(wm.seat, NULL);
		const char *ready = wm.activation ? "ready_cryo" : "ready_home_markers";
		if (wm.domain_source == NULL || !domain_send(&wm, ready, 0)) {
			goto done;
		}
	}
	/* Only the winner of this transition may announce readiness. A later
	 * cancellation is handled by the stop source in the event loop. */
	if (!mothership_control_serve(control)) {
		goto done;
	}
	*reason = "could not report the child Wayland socket";
	if (printf("WAYLAND_DISPLAY=%s\n", socket) < 0 || fflush(stdout) != 0) {
		goto done;
	}
	wm.render_debug=render_debug_init(loop,wm.output,wm.headless_test?"headless":
		wm.native_output?"drm":"nested",wlr_renderer_is_gles2(renderer));
	nested_seat_set_render_debug(wm.seat,wm.render_debug);
	wm.ready = true;
	wl_display_run(wm.server);
	*reason = wm.failure;

done:
	if (wm.ready && wm.failure == NULL && *reason == NULL) {
		puts("WM_STOPPING");
		fflush(stdout);
	}
	wm.stopping = true;
	wm.cleaning = true;
	screenshot_reset(&wm);
	screenshot_pid_cleanup(&wm);
	nested_seat_set_render_debug(wm.seat,NULL);
	render_debug_destroy(wm.render_debug);
	wm.render_debug=NULL;
	if (wm.media_readout != NULL) {
		wl_event_source_remove(wm.media_readout);
		wm.media_readout=NULL;
	}
	if (wm.media_timer != NULL) {
		wl_event_source_remove(wm.media_timer);
		wm.media_timer=NULL;
	}
	if (wm.hung_timer != NULL) {
		wl_event_source_remove(wm.hung_timer);
		wm.hung_timer=NULL;
	}
	if (wm.idle_timer != NULL) {
		wl_event_source_remove(wm.idle_timer);
		wm.idle_timer=NULL;
	}
	domain_disconnect(&wm);
	if (wm.server != NULL) {
		wl_display_destroy_clients(wm.server);
	}
	// Clients are gone, so every cast window is already removed; the capture
	// manager asserts that its listeners are gone when the display dies.
	screencast_destroy(wm.screencast);
	wm.screencast=NULL;
	nested_seat_input_method_bind(wm.seat,NULL);
	input_method_relay_destroy(wm.input_method);
	wm.input_method=NULL;
	pip_shell_destroy(wm.pip);
	wm.pip=NULL;
	nested_seat_destroy(wm.seat);
	wm.seat=NULL;
	if (wm.new_panel.notify != NULL) {
		wl_list_remove(&wm.new_panel.link);
	}
	if (wm.toplevel.notify != NULL) {
		wl_list_remove(&wm.toplevel.link);
	}
	if (wm.new_popup.notify != NULL) {
		wl_list_remove(&wm.new_popup.link);
	}
	if (wm.new_decoration.notify != NULL) {
		wl_list_remove(&wm.new_decoration.link);
	}
	if (wm.request_activate.notify != NULL) {
		wl_list_remove(&wm.request_activate.link);
		wm.request_activate.notify = NULL;
	}
	for(unsigned i=0;i<SCENE_GLASS_COUNT;i++) scene_glass_destroy(wm.scene_glass[i].glass);
	for(int i=0;i<NODE_WINDOWS/2;i++) group_chrome_destroy(wm.group_grips[i]);
	video_frost_destroy(wm.video_frost);
	if (wm.backend != NULL) {
		wlr_backend_destroy(wm.backend);
	}
	if(wm.hw_session) wlr_session_destroy(wm.hw_session);
	if (wm.cursor_theme != NULL) {
		wlr_xcursor_theme_destroy(wm.cursor_theme);
	}
	window_resize_preview_destroy(wm.resize.preview);
	if (wm.scene != NULL) {
		wlr_scene_node_destroy(&wm.scene->tree.node);
	}
	if (allocator != NULL) {
		wlr_allocator_destroy(allocator);
	}
	if (renderer != NULL) {
		wlr_renderer_destroy(renderer);
	}
	if (parent != NULL) {
		nested_parent_finish(&wm.parent_window);
		wl_display_disconnect(parent);
	}
	if (stop_source != NULL) {
		wl_event_source_remove(stop_source);
	}
	if (wm.server != NULL) {
		wl_display_destroy(wm.server);
	}
	if (atomic_load(&control->phase) == STARTUP_INTERRUPTED) {
		*reason = NULL;
	}
	return *reason != NULL;
}
