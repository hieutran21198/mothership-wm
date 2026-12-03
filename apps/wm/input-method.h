#ifndef MOTHERSHIP_INPUT_METHOD_H
#define MOTHERSHIP_INPUT_METHOD_H

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

struct wl_display;
struct wlr_box;
struct wlr_keyboard;
struct wlr_scene_tree;
struct wlr_seat;
struct wlr_surface;
struct input_method_relay;

// Places a focused surface's origin and its output in logical layout px.
// Returns false when the surface is not shown.
typedef bool (*input_method_place)(void *data, struct wlr_surface *surface,
	int *x, int *y, struct wlr_box *output);

// Relays zwp_text_input_v3 on the focused surface to one zwp_input_method_v2
// on the seat, with its keyboard grab, virtual keyboard and candidate popups.
// The relay follows the seat's keyboard focus. Only the authorized client
// (the session's Fcitx) sees the input-method and virtual-keyboard globals;
// refresh asks the caller to read a pending authorization first.
struct input_method_relay *input_method_relay_create(struct wl_display *display,
	struct wlr_seat *seat, struct wlr_keyboard *keyboard, struct wlr_scene_tree *popups,
	input_method_place place, void (*refresh)(void *), void *data);
void input_method_relay_authorize(struct input_method_relay *relay, pid_t pid);
struct wl_client;
struct wl_global;
// The relay's global filter, for a display filter that also checks other globals.
bool input_method_relay_global_allowed(const struct wl_client *client, const struct wl_global *global, void *relay);
// Physical keys and modifiers after the WM's shortcuts. Returns true when
// the active input method's grab took them instead of the focused client.
bool input_method_relay_key(struct input_method_relay *relay, uint32_t time,
	uint32_t key, uint32_t state);
bool input_method_relay_modifiers(struct input_method_relay *relay);
// The candidate popup under the layout point, for pointer input only.
struct wlr_surface *input_method_relay_popup_at(struct input_method_relay *relay,
	double x, double y, double *sx, double *sy);
void input_method_relay_destroy(struct input_method_relay *relay);

#endif
