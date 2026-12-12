#ifndef MOTHERSHIP_WINDOW_CHROME_H
#define MOTHERSHIP_WINDOW_CHROME_H
#include <stdbool.h>

struct wlr_box;
struct wlr_scene_buffer;
struct wlr_scene_node;
struct wlr_scene_tree;
struct window_chrome;
struct window_resize_preview;
struct window_return_preview;

enum {
	WINDOW_CHROME_TOP=44, WINDOW_CHROME_BOTTOM=28, WINDOW_CHROME_EDGE=12,
	WINDOW_CONTENT_PAD=4,
	WINDOW_CONTENT_TOP=WINDOW_CHROME_TOP+WINDOW_CONTENT_PAD,
	WINDOW_CONTENT_BOTTOM=WINDOW_CHROME_BOTTOM+WINDOW_CONTENT_PAD,
	WINDOW_CONTENT_EDGE=WINDOW_CHROME_EDGE+WINDOW_CONTENT_PAD,
	WINDOW_PIN_TILE_CUT=4,
	WINDOW_RETURN_PAD=10, WINDOW_RETURN_FOOTER=40,
	// The media deck adds a row above the key guide in the footer.
	WINDOW_MEDIA_DECK=40, WINDOW_MEDIA_BANDS=24,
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
};

enum { WINDOW_MEDIA_CAN_TOGGLE=1, WINDOW_MEDIA_CAN_PREVIOUS=2, WINDOW_MEDIA_CAN_NEXT=4, WINDOW_MEDIA_CAN_SEEK=8,
	WINDOW_MEDIA_CAN_VOLUME=16 };

// One window's player, shown as a deck in its footer. position_ms was read at
// sampled_ms on CLOCK_MONOTONIC; a playing deck advances it.
struct window_media {
	bool shown, playing;
	unsigned caps;
	const char *title, *artist;
	unsigned position_ms, length_ms;
	long long sampled_ms;
};

struct window_chrome *window_chrome_create(struct wlr_scene_tree *);
void window_chrome_destroy(struct window_chrome *);
void window_chrome_show(struct window_chrome *,bool);
// Transmit: a TX lamp before the title and 45° marks at the top corners
// while the window is captured. The next update repaints the header.
void window_chrome_transmit(struct window_chrome *,bool);
void window_chrome_update(struct window_chrome *,int width,int height,double scale,
	const char *title,bool focused,bool pinned,bool float_action,bool floating,bool maximized,
	bool small_actions,bool minimize,bool resizable,bool header,const char *hints);
// Set the deck before the next update. Showing or hiding it changes the
// footer height, so the caller must place the client again.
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
// header=false draws the bezel-only frame: no title or controls, and a top
// bezel as thin as the sides. The client draws its own header inside.
// Hints are "Key Label" items separated by '|'. Each item splits at its
// last space. Items that do not fit the footer are dropped from the end.
// The aperture is relative to the outer frame. NULL restores all strips.
void window_chrome_clip(struct window_chrome *,const struct wlr_box *);
bool window_chrome_owns_node(const struct window_chrome *,const struct wlr_scene_node *);
struct wlr_box window_chrome_maximize_box(const struct window_chrome *);
enum window_chrome_hit window_chrome_hit_at(const struct window_chrome *,double x,double y);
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
