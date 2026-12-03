#ifndef MOTHERSHIP_SCREENCAST_H
#define MOTHERSHIP_SCREENCAST_H
#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>
#include <wayland-server-core.h>

// Transmit: the ext-image-copy-capture globals, offered only to the session's
// ScreenCast portal backend (xdg-desktop-portal-wlr). A display is captured
// from its output; a window is captured from a scene of its own that holds
// only that window, so the stream never shows the Mothership frame or what
// lies behind it, and it keeps updating while the window's Node is hidden.
struct screencast;
struct screencast_window;
struct wlr_renderer;
struct wlr_allocator;
struct wlr_xdg_toplevel;

struct screencast_hooks {
	// A window got its foreign-toplevel identifier (what the picker sees).
	void (*window_named)(void *data, uint64_t id, const char *identifier);
	void (*window_gone)(void *data, uint64_t id);
	// A capture session started or ended. window is 0 for a display.
	void (*session_begin)(void *data, uint32_t session, uint64_t window, const char *connector);
	void (*session_end)(void *data, uint32_t session, uint64_t window);
};

struct screencast *screencast_create(struct wl_display *display, struct wlr_renderer *renderer,
	struct wlr_allocator *allocator, const struct screencast_hooks *hooks, void *data);
void screencast_destroy(struct screencast *cast);
// The only process allowed to bind the capture globals; 0 allows none.
void screencast_authorize(struct screencast *cast, pid_t pid);
// For the display's global filter: false hides a capture global from client.
bool screencast_global_allowed(struct screencast *cast, const struct wl_client *client,
	const struct wl_global *global);

struct screencast_window *screencast_window_add(struct screencast *cast, struct wlr_xdg_toplevel *toplevel,
	uint64_t id, const char *title, const char *app_id);
void screencast_window_update(struct screencast_window *window, const char *title, const char *app_id);
// Ends every stream of the window and withdraws it from the list.
void screencast_window_remove(struct screencast_window *window);

// Replays every named window and live session through the hooks.
void screencast_replay(struct screencast *cast);
// Stops one session, or every session for 0.
void screencast_stop(struct screencast *cast, uint32_t session);
bool screencast_window_live(struct screencast *cast, uint64_t id);
bool screencast_display_live(struct screencast *cast);
#endif
