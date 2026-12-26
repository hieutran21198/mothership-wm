#ifndef MOTHERSHIP_NESTED_SEAT_H
#define MOTHERSHIP_NESTED_SEAT_H

#include <stdbool.h>
#include <stdint.h>

struct wl_display;
struct wl_resource;
struct wl_surface;
struct wlr_surface;
struct wlr_seat_client;
struct nested_seat;
struct render_debug;

struct nested_hit {
	struct wlr_surface *surface;
	struct wlr_surface *toplevel;
	struct wlr_surface *panel_keyboard;
	void *handle, *decoration;
	int chrome_action;
	bool resize, frame_resize, tray, defer_move_focus, pin, pip;
	double x, y;
};

typedef struct nested_hit (*nested_hit_test)(void *data, double x, double y);
typedef void (*nested_cursor_move)(void *data, bool inside, double x, double y);
typedef void (*nested_selected)(void *data, struct wlr_surface *target);
#define NESTED_MAP_LEGACY_CLICK UINT32_MAX
typedef bool (*nested_map_contact)(void *data,struct wlr_surface *panel,double x,double y,uint32_t phase);
typedef bool (*nested_map_weapon)(void *data,uint32_t weapon,bool pressed);
typedef void (*nested_move_start)(void *data, struct nested_hit hit, double x, double y);
enum nested_move_phase { MOVE_CANCEL, MOVE_UPDATE, MOVE_DROP };
typedef void (*nested_move_update)(void *data, enum nested_move_phase phase, double x, double y);
typedef void (*nested_chrome_action)(void *data,struct nested_hit hit);
typedef bool (*nested_flow_scroll)(void *data,double x,double y,unsigned axis,double delta,bool wheel);
typedef bool (*nested_strip_scroll)(void *data,struct wlr_surface *surface,double x,double y,
	double delta,bool wheel);
enum cycle_phase { CYCLE_BEGIN, CYCLE_PREVIEW, CYCLE_COMMIT, CYCLE_CANCEL };
typedef bool (*nested_flow_cycle)(void *data,enum cycle_phase phase,int steps);
enum node_switch_action { NODE_SWITCH_NEXT, NODE_SWITCH_PREVIOUS, NODE_SWITCH_COMMIT, NODE_SWITCH_CANCEL };
typedef bool (*nested_node_switch)(void *data, enum node_switch_action action);

struct nested_seat *nested_seat_create(struct wl_display *server,
	struct wl_display *parent, struct wl_surface *output,
	nested_hit_test hit_test, nested_selected selected, nested_cursor_move move_cursor,
	nested_move_start start_move, nested_move_update update_move, nested_map_contact contact,
	nested_map_weapon weapon,
	nested_chrome_action chrome,nested_flow_scroll flow_scroll,nested_strip_scroll strip_scroll,nested_flow_cycle cycle,void (*home_tap)(void *),
	struct wlr_surface *(*node_panel_key)(void *,uint32_t),bool (*node_number)(void *,uint32_t),
	nested_node_switch node_switch,
	bool (*close_window)(void *,struct wlr_surface *),
	bool (*reorder_window)(void *,struct wlr_surface *,uint32_t),bool (*render_capture)(void *),void *data);
struct wlr_backend;
struct wlr_session;
bool nested_seat_attach_local(struct nested_seat *,struct wlr_backend *,struct wlr_session *,void (*logout)(void *));
void nested_seat_detach_local(struct nested_seat *);
void nested_seat_local_extent(struct nested_seat *,int width,int height);
void nested_seat_local_active(struct nested_seat *,bool active);
void nested_seat_set_render_debug(struct nested_seat *,struct render_debug *);
bool nested_seat_set_shortcuts(struct nested_seat *,uint64_t,uint64_t,uint64_t,uint64_t);
// Physical (US) label of the configured close key, such as "Q".
const char *nested_seat_close_key_name(const struct nested_seat *);
void nested_seat_move_bind(struct nested_seat *,bool (*move)(void *,struct wlr_surface *,uint32_t));
// Called on every key, pointer motion, button or scroll; carries no data.
void nested_seat_activity_bind(struct nested_seat *,void (*activity)(void *));
// Meta+P toggles the focused window's pin.
void nested_seat_pin_bind(struct nested_seat *,bool (*pin)(void *,struct wlr_surface *));
// Meta + ` steps through a frame's tabs (1, or -1 with Shift) and Meta + T
// separates or joins one (0). False leaves the key to the app.
void nested_seat_tab_bind(struct nested_seat *,bool (*tab)(void *,int));
// Media keys for decks: action 1 toggle, 2 previous, 3 next. chord marks
// Meta + . [ ], which reach the client when the callback returns false.
void nested_seat_media_bind(struct nested_seat *,bool (*media)(void *,int,bool));
// Reports Meta going down alone, then its release or a chord that uses it.
void nested_seat_meta_bind(struct nested_seat *,void (*meta)(void *,bool held));
// True while Meta is still held alone. The hold then no longer counts as the
// tap that opens Home.
bool nested_seat_peek_keys(struct nested_seat *);
// Brightness keys (step +1 or -1) for the Panel; false leaves the key to clients.
void nested_seat_brightness_bind(struct nested_seat *,bool (*brightness)(void *,int));
// Middle and secondary presses on a Node lane card (hit.tray). The press
// returns whether it was taken; the release always ends that sequence.
typedef bool (*nested_card_button)(void *data,uint32_t button,bool pressed,struct nested_hit hit,double x,double y);
void nested_seat_card_bind(struct nested_seat *,nested_card_button card);
// Reports each surface that is given keyboard focus, whether or not the
// parent output currently holds the keyboard.
void nested_seat_focus_bind(struct nested_seat *,void (*target)(void *,struct wlr_surface *));
// Physical keys and modifiers go to an active input-method grab after the
// shell's shortcuts; see input-method.h.
struct input_method_relay;
struct wlr_seat;
struct wlr_keyboard;
void nested_seat_input_method_bind(struct nested_seat *,struct input_method_relay *);
struct wlr_seat *nested_seat_wlr_seat(struct nested_seat *);
struct wlr_keyboard *nested_seat_keyboard(struct nested_seat *);
void nested_seat_shortcut_panel(struct nested_seat *,struct wlr_surface *);
void nested_seat_screenshot_bind(struct nested_seat *,bool (*open)(void *),void (*abort)(void *),void *);
// Window Rules pick: while active the compositor owns the pointer and the
// keyboard. No client receives input. Motion, a primary press, Tab
// (Shift+Tab), Enter and Escape reach the callback; other input is dropped.
enum nested_pick_event { PICK_MOTION, PICK_LEAVE, PICK_CLICK, PICK_NEXT, PICK_PREVIOUS, PICK_COMMIT, PICK_CANCEL };
void nested_seat_pick_bind(struct nested_seat *,void (*pick)(void *,enum nested_pick_event,double,double));
void nested_seat_pick_modal(struct nested_seat *,bool active);
bool nested_seat_picking(const struct nested_seat *);
void nested_seat_screenshot_modal(struct nested_seat *,struct wlr_surface *);
// The selected app remains available while a shell overlay owns the keyboard.
struct wlr_surface *nested_seat_selected_surface(const struct nested_seat *seat);
void nested_seat_forget(struct nested_seat *seat, struct wlr_surface *gone,
	struct wlr_surface *fallback);
void nested_seat_switch(struct nested_seat *seat, struct wlr_surface *target);
void nested_seat_panel(struct nested_seat *seat, struct wlr_surface *panel, bool acquire);
void nested_seat_blank_shell(struct nested_seat *seat,struct wlr_surface *panel);
void nested_seat_cancel_map_pointer(struct nested_seat *seat);
void nested_seat_cancel_node_switch(struct nested_seat *seat);
struct wlr_surface *nested_seat_map_position(struct nested_seat *,double *x,double *y);
void nested_seat_refresh(struct nested_seat *seat);
bool nested_seat_pip_grab(struct nested_seat *,struct wlr_surface *,struct wl_resource *,
	uint32_t serial,bool resize);
// Turns a client's validated move or resize request into a WM drag that
// starts with the given hit, as if the press had landed on WM chrome.
bool nested_seat_client_grab(struct nested_seat *,struct wlr_surface *,struct wlr_seat_client *,
	uint32_t serial,struct nested_hit hit);
void nested_seat_dialog_bind(struct nested_seat *,struct wlr_surface *(*target)(void *,struct wlr_surface *));
void nested_seat_refresh_dialog(struct nested_seat *);
// Cryosleep: frozen(data, surface) reports a held client. It gets no
// keyboard or pointer focus; refocus applies a changed hold at once.
void nested_seat_set_frozen(struct nested_seat *,bool (*frozen)(void *,struct wlr_surface *));
void nested_seat_refocus(struct nested_seat *);
// Clears the clipboard when client set it, so no paste waits on a frozen app.
struct wl_client;
void nested_seat_clear_selection_from(struct nested_seat *,struct wl_client *);
void nested_seat_destroy(struct nested_seat *seat);

#endif
