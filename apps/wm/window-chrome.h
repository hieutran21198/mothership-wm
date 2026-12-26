#ifndef MOTHERSHIP_WINDOW_CHROME_H
#define MOTHERSHIP_WINDOW_CHROME_H
#include <stdbool.h>
#include <stdint.h>

struct wlr_box;
struct wlr_buffer;
struct wlr_scene_buffer;
struct wlr_scene_node;
struct wlr_scene_tree;
struct window_chrome;
struct window_resize_preview;
struct window_return_preview;

enum {
	// A slim metal edge around the app, deeper along the bottom, where the
	// name, marks and actions sit. See docs/software-knowledges/system/window-frame.md.
	WINDOW_CHROME_EDGE=6, WINDOW_CHROME_BOTTOM=28, WINDOW_CHROME_GRIP=28,
	WINDOW_PIN_TILE_CUT=4,
	WINDOW_RETURN_PAD=10, WINDOW_RETURN_FOOTER=40,
	// Added to the lower edge while the window's player shows its deck.
	WINDOW_MEDIA_DECK=20, WINDOW_MEDIA_BANDS=24,
	// Windows one frame can hold, and the tray card's count of them.
	WINDOW_TABS=8, WINDOW_TAB_COUNT_W=15, WINDOW_TAB_COUNT_H=13,
};

enum window_chrome_hit {
	WINDOW_CHROME_NONE,
	WINDOW_CHROME_FRAME,
	WINDOW_CHROME_TITLE,
	WINDOW_CHROME_FLOAT,
	WINDOW_CHROME_MAXIMIZE,
	WINDOW_CHROME_MINIMIZE,
	WINDOW_CHROME_CLOSE,
	WINDOW_CHROME_RESIZE,
	WINDOW_CHROME_RETURN_MAXIMIZED,
	WINDOW_CHROME_MEDIA_TOGGLE,
	WINDOW_CHROME_MEDIA_PREVIOUS,
	WINDOW_CHROME_MEDIA_NEXT,
	WINDOW_CHROME_MEDIA_SEEK,
	WINDOW_CHROME_GROUP_MINIMIZE,
	WINDOW_CHROME_TAB,
	WINDOW_CHROME_LOAD_SWITCH,
};

enum { WINDOW_MEDIA_CAN_TOGGLE=1, WINDOW_MEDIA_CAN_PREVIOUS=2, WINDOW_MEDIA_CAN_NEXT=4, WINDOW_MEDIA_CAN_SEEK=8,
	WINDOW_MEDIA_CAN_VOLUME=16 };

// One window's player, shown as a deck in its lower edge. position_ms was read at
// sampled_ms on CLOCK_MONOTONIC; a playing deck advances it.
struct window_media {
	bool shown, playing;
	unsigned caps;
	const char *title, *artist;
	unsigned position_ms, length_ms;
	long long sampled_ms;
	// While the edge slides: how far the deck still is from its full height, 1
	// for a plain edge. A leaving deck keeps what it showed until it is gone.
	double sunk;
	bool leaving;
};
// What a deck adds to the lower edge now.
int window_media_rise(double sunk);

struct window_chrome *window_chrome_create(struct wlr_scene_tree *);
void window_chrome_destroy(struct window_chrome *);
// Returns whether it was shown before.
bool window_chrome_show(struct window_chrome *,bool);
// Transmit: a TX lamp after the name and lit cuts at the top corners while the
// window is captured. The next update repaints the frame.
void window_chrome_transmit(struct window_chrome *,bool);

// One window of a frame that holds several windows of an app.
struct window_frame_tab {
	const char *title;
	bool attention;
};

struct window_frame {
	int width,height;
	double scale;
	// The metal shared with a group's other members, in frame coordinates. An
	// empty hull is this frame alone.
	int hull_x,hull_y,hull_w,hull_h;
	const char *name;
	// lit brightens the metal: this window or another member of its group has
	// focus. Only the focused window itself carries the light bar.
	bool focused,lit,pinned;
	bool float_action,floating,maximized,small_actions,minimize,resizable;
	// The group's number, on the member that carries its plate; or 0.
	unsigned group;
	// The window's title after the name, and the one note that needs attention,
	// which replaces it. Either may be NULL.
	const char *title,*note;
	// The frame's windows, copied; none for a single window. They follow the
	// name in place of the title.
	const struct window_frame_tab *tabs;
	int tab_count,tab_open;
	// Lit ticks of the engraved load scales, 0 to 10. load: both are known and
	// show where there is room to spare. A high scale takes room from the title.
	unsigned char cpu,ram;
	bool load,cpu_high,ram_high,cpu_hot,ram_hot;
	// The switch beside both scales, on a frame whose windows have different
	// loads: whether they show the focused window or the total.
	enum window_load_switch {WINDOW_LOAD_PLAIN,WINDOW_LOAD_FOCUSED,WINDOW_LOAD_TOTAL} load_switch;
	// The app records now; each shows as an icon.
	bool microphone,camera;
};
void window_chrome_update(struct window_chrome *,const struct window_frame *);
// Whether a frame that asks for the load switch has room for it.
bool window_chrome_load_switch_fits(const struct window_chrome *,const struct window_frame *);
// The app's square ARGB8888 icon, copied; NULL for none. serial names the
// image, so an unchanged one costs nothing. Set it before the next update.
void window_chrome_icon(struct window_chrome *,struct wlr_buffer *,uint64_t serial);
// The key tab over the lower edge, risen from 0 to 1. Hints are "Key Label"
// items separated by '|', each split at its last space. Items that do not fit
// are dropped from the end. NULL removes the tab.
void window_chrome_keys(struct window_chrome *,const char *hints,double risen);
// Register a bundled shell font for frame text, on the compositor thread.
bool window_chrome_add_font(const char *path);
void window_chrome_clear_fonts(void);
// Set the deck before the next update. Showing or hiding it changes the
// lower edge's height, so the caller must place the client again. So does each
// step of a slide.
void window_chrome_media(struct window_chrome *,const struct window_media *);
// Premultiplied ARGB8888 with stride width*4; NULL or a zero size clears it.
void window_chrome_media_art(struct window_chrome *,const unsigned char *pixels,int width,int height);
// Up to WINDOW_MEDIA_BANDS levels, 0-255, then optional sub-bass and kick
// bytes. Zero count clears the spectrum.
void window_chrome_media_levels(struct window_chrome *,const unsigned char *levels,int count);
// Repaint only the deck, for the running clock.
void window_chrome_media_tick(struct window_chrome *);
// Seek fraction (0-1) for a frame-local x on the deck's seek strip.
double window_chrome_media_seek(const struct window_chrome *,double x);
// Seek-line pointer: a fraction while hovered or dragged, or -1 for none.
// A drag moves the playhead to the pointer until it ends.
void window_chrome_media_pointer(struct window_chrome *,double fraction,bool dragging);
// Shows the volume in the time readout until window_chrome_now_ms() passes until_ms.
void window_chrome_media_volume(struct window_chrome *,unsigned percent,bool muted,long long until_ms);
// Lights one deck key (a WINDOW_CHROME_MEDIA_* hit) until until_ms.
void window_chrome_media_flash(struct window_chrome *,int key,long long until_ms);
// Frame-local point inside the deck glass.
bool window_chrome_media_contains(const struct window_chrome *,double x,double y);
// Repaints a shown deck, for readouts and key lights that have expired.
void window_chrome_media_refresh(struct window_chrome *);
long long window_chrome_now_ms(void);
// The aperture is relative to the outer frame. NULL restores all strips.
void window_chrome_clip(struct window_chrome *,const struct wlr_box *);
// Keep a picture of the app between the app and the frame's edges and guide.
void window_chrome_cover(struct window_chrome *,struct wlr_scene_node *);
bool window_chrome_owns_node(const struct window_chrome *,const struct wlr_scene_node *);
struct wlr_box window_chrome_maximize_box(const struct window_chrome *);
enum window_chrome_hit window_chrome_hit_at(const struct window_chrome *,double x,double y);
// The tab under a frame-local point, or -1. Where only the count fits, that is
// the tab after the open one.
int window_chrome_tab_at(const struct window_chrome *,double x,double y);
// Whether that point is the tab's own Close.
bool window_chrome_tab_close_at(const struct window_chrome *,double x,double y);
// The tray card's plate with the number of windows in its frame.
bool window_chrome_count_tile(struct wlr_scene_buffer *,double scale,int count);
struct window_resize_preview *window_resize_preview_create(struct wlr_scene_tree *);
void window_resize_preview_destroy(struct window_resize_preview *);
void window_resize_preview_hide(struct window_resize_preview *);
void window_resize_preview_place(struct window_resize_preview *,
	const struct wlr_box *original,const struct wlr_box *proposed,int width,int height);
void window_resize_preview_band(struct window_resize_preview *,struct wlr_box band,int width,int height);
bool window_chrome_pin_tile(struct wlr_scene_buffer *,int width,int height,double scale,bool pinned);
// Window Rules pick overlay over the whole output: dims everything except the
// target frame, draws lock-on brackets and its "app · title" tag, and the pick
// guide centred with its bottom at guide_bottom. A zero-width target draws the
// dim and the guide only.
bool window_chrome_pick_overlay(struct wlr_scene_buffer *,int width,int height,double scale,
	struct wlr_box target,const char *label,int guide_bottom);
struct window_return_preview *window_return_preview_create(struct wlr_scene_tree *);
void window_return_preview_destroy(struct window_return_preview *);
void window_return_preview_hide(struct window_return_preview *);
bool window_return_preview_owns_node(const struct window_return_preview *,const struct wlr_scene_node *);
struct wlr_scene_buffer *window_return_preview_place(struct window_return_preview *,
	const struct wlr_box *,double scale,const char *title,bool hovered);
enum { PIP_HEADER=28, PIP_PAD=4, PIP_FOOTER=8, PIP_CONTROL=25 };
bool window_chrome_pip(struct wlr_scene_buffer *,int width,int height,double scale,
	const char *title,bool movable,bool left,bool has_origin);
#endif
