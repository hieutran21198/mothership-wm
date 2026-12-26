#ifndef MOTHERSHIP_HOME_PANEL_H
#define MOTHERSHIP_HOME_PANEL_H
#include <gtk/gtk.h>
#include "../../internal/wayland/map-frame.h"
enum home_action { HOME_RELOAD, HOME_AUDIO, HOME_LOCK, HOME_NOTIFICATIONS, HOME_ACTIONS };
enum { HOME_HEIGHT=SHELL_DOCK_HEIGHT };
int panel_gap(void);
int panel_home_gap(void);
// Output bottom to the top of the dock in the current view, including Node
// tray cards that stand above the rail.
int panel_dock_clear(void);
enum { NODE_TELEMETRY_SCREEN_HEIGHT=51, NODE_TELEMETRY_FULL_WIDTH=380,
	NODE_TELEMETRY_PREFERRED_WIDTH=478,
	NODE_TELEMETRY_GAP=16, NODE_TELEMETRY_MIN_WIDTH=156, NODE_PREVIEW_MIN_WIDTH=208 };
// Readouts sit inside the shared Node display: 7 px side inset, and the
// same vertical offset as the Node telemetry layer (dock top + 4, centered 47 px).
enum { HOME_DISPLAY_INSET=7, HOME_DISPLAY_TOP=6, NODE_TELEMETRY_LAYER_TOP=4 };
// Home and Node dock buttons share one fixed face. A wing is sized to hold
// its faces; only an output too narrow for that wing compacts them.
enum { HOME_BUTTON_WIDTH=44, HOME_BUTTON_HEIGHT=36, HOME_BUTTON_GAP=8, HOME_BUTTON_INSET=13 };
struct home_wing_fit { int face,gap,inset; };
struct home_dock_geometry {
	int x,width,left_wing,tray,media;
	struct home_wing_fit fit;
};
struct home_dock_geometry home_dock_measure(int output_width,gboolean node,gboolean node_telemetry);

GtkWidget *home_dock_new(void (*action)(enum home_action));
void home_dock_layout(int output_width,gboolean reload);
// Home and the active Node share one dock. A mode or size change eases the
// housing, telemetry and wing faces over HOME_DOCK_MORPH_US.
enum { HOME_DOCK_MORPH_US=260000 };
GtkWidget *home_dock_widget(void);
void home_dock_show_home(gboolean shown);
void home_dock_media_changed(void);
void home_dock_show_node(gboolean shown);
void home_dock_node_shape(struct home_dock_geometry geometry,int tel_w,int lane_x,int lane_w,gboolean divider,int status,int rise);
// Clear space above the rail for standing tray cards, and the y of the
// rail's readouts below it.
int home_dock_rise(void);
// The space under the dock. It glides to a new gap in a Node and on the way
// to or from one, and applies at once in Home. drawn_gap is the current step.
void home_dock_set_gap(int gap,gboolean node);
int home_dock_drawn_gap(void);
int home_dock_display_top(void);
void home_dock_node_buttons(GtkWidget *const left[3],GtkWidget *const right[3]);
void home_dock_morph_handlers(void (*settled)(void),void (*resized)(void));
gboolean home_dock_node_settled(void);
// The drawn dock's x and its preview lane. TRUE in a Node, also while only the
// rail's width changes; FALSE on the way to or from Home.
gboolean home_dock_node_lane(int *left,int *x,int *width);
// The dock no longer moves toward or away from Home's shape.
gboolean home_dock_home_settled(void);
int home_dock_left(void);
int home_dock_width(void);
int home_dock_notice_center(void);
GtkWidget *home_dock_notice_button(void);
int home_dock_systems_center(void);
GtkWidget *home_dock_systems_button(void);
void home_dock_systems_open(gboolean);
void home_dock_systems_mute(gboolean output,gboolean input);
void home_dock_notice_open(gboolean);
void home_dock_notice_count(int);
int home_dock_telemetry_width(void);
// Home readout openers over the painted telemetry. A Node has none.
enum home_readout { HOME_READOUT_LOAD, HOME_READOUT_NET, HOME_READOUT_POWER, HOME_READOUT_CLOCK, HOME_READOUTS };
// The PWR column: only while the machine has a system battery. charge is
// 0 discharging, 1 charging, 2 full on AC.
void home_dock_set_power(gboolean present,int percent,int charge);
// One reserve-colour ring from the cells when the battery reaches 10%.
void home_dock_power_ring(void);
// Show the backlight level in place of the battery for 1.2 s after a key.
void home_dock_power_brightness(int percent);
void home_dock_readout_handler(void (*activate)(enum home_readout));
GtkWidget *home_dock_readout_opener(enum home_readout);
// The opener's center in output px, or -1 while it is not shown.
int home_dock_readout_center(enum home_readout);
void home_dock_readout_open(enum home_readout,gboolean open);
// The long date for the clock opener's reading, e.g. "Monday 30 November".
void home_dock_readout_day(const char *);
// Status slot: a narrow column at the left of the display that exists only
// while it has an item (the privacy lamp). Telemetry and the Node preview
// lane start after it. On Home it opens Systems; in a Node it is read-only.
enum { HOME_STATUS_SPAN=108, HOME_STATUS_COMPACT=30, HOME_STATUS_HOME_REST=106 };
// Its span inside an inner display width that must keep rest px, or 0.
int home_dock_status_span(int inner,int rest);
void home_dock_status_handlers(void (*activate)(void),void (*changed)(void));
GtkWidget *home_dock_status_opener(void);
void home_dock_status_open(gboolean open);
// The privacy watch's state, posted on the GTK thread (privacy.go statusPost).
void home_dock_status_post(const char *);
// Fcitx's current input method as a keycap between NET and the time
// (input_method.go). An empty label hides it.
void home_dock_input_method_post(const char *label,const char *accessible,int switchable);
void home_slash_face(GtkDrawingArea *,cairo_t *,int,int,gpointer);
void home_dock_sample(int,const int *,int,double,double,double,double,gboolean,int,int,const char *,const char *);
// The current Node's reactor for Node telemetry: CPU percent of host (<0 unknown) and GiB held.
void home_dock_node_reactor(gboolean known,double cpu_percent,double ram_gib);
void home_apps_glyph(cairo_t *);
void home_mechanical_button(GtkWidget *,gboolean primary);
void home_node_dock_face(cairo_t *,int w,int tray_x,int tray_width);
GtkWidget *home_node_telemetry_new(void);
#endif
