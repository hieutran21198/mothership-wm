//go:build linux && cgo && wlroots

#include "input-method.h"
#include "input-popup.h"

#include <stdlib.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_input_method_v2.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_text_input_v3.h>
#include <wlr/types/wlr_virtual_keyboard_v1.h>
#include <wlr/util/box.h>

// Input state only: which text input is active and where its popup goes.
// The Panel reads and switches Fcitx's method over D-Bus, not through here.

struct text_input {
	struct input_method_relay *relay;
	struct wlr_text_input_v3 *input;
	struct wl_list link;
	struct wl_listener enable, commit, disable, destroy;
};

struct input_popup {
	struct input_method_relay *relay;
	struct wlr_input_popup_surface_v2 *popup;
	struct wlr_scene_tree *tree;
	struct wlr_box sent;
	struct wl_list link;
	struct wl_listener commit, destroy;
};

struct virtual_keyboard {
	struct input_method_relay *relay;
	struct wlr_keyboard *keyboard;
	struct wl_list link;
	struct wl_listener key, modifiers, destroy;
};

struct input_method_relay {
	struct wl_display *display;
	struct wlr_seat *seat;
	struct wlr_keyboard *keyboard;
	struct wlr_scene_tree *popups;
	input_method_place place;
	void (*refresh)(void *);
	void *data;
	struct wlr_text_input_manager_v3 *text_inputs;
	struct wlr_input_method_manager_v2 *input_methods;
	struct wlr_virtual_keyboard_manager_v1 *virtual_keyboards;
	pid_t authorized;
	struct wl_list inputs, popup_list, keyboards;
	struct wlr_input_method_v2 *method;
	struct text_input *active;
	struct wlr_surface *focus;
	struct wl_listener new_text_input, new_input_method, new_virtual_keyboard;
	struct wl_listener focus_change, focus_destroy;
	struct wl_listener method_commit, method_grab, method_popup, method_destroy, grab_destroy;
};

static bool authorized_client(struct input_method_relay *relay, struct wl_client *client) {
	pid_t pid = 0;
	uid_t uid = (uid_t)-1;
	gid_t gid;
	wl_client_get_credentials(client, &pid, &uid, &gid);
	if (pid != relay->authorized && relay->refresh) relay->refresh(relay->data);
	return relay->authorized > 0 && pid == relay->authorized && uid == getuid();
}

// Only the launcher's Fcitx may grab the keyboard or inject keys.
static bool global_filter(const struct wl_client *client, const struct wl_global *global, void *data) {
	struct input_method_relay *relay = data;
	if (global != relay->input_methods->global && global != relay->virtual_keyboards->global) return true;
	return authorized_client(relay, (struct wl_client *)client);
}

static bool same_client(struct wl_resource *resource, struct wlr_surface *surface) {
	return wl_resource_get_client(resource) == wl_resource_get_client(surface->resource);
}

static void place_popup(struct input_popup *entry) {
	struct input_method_relay *relay = entry->relay;
	struct text_input *active = relay->active;
	struct wlr_surface *surface = entry->popup->surface;
	struct wlr_box output = {0};
	int sx = 0, sy = 0;
	bool shown = active && surface->mapped && active->input->focused_surface &&
		relay->place(relay->data, active->input->focused_surface, &sx, &sy, &output);
	wlr_scene_node_set_enabled(&entry->tree->node, shown);
	if (!shown) return;
	struct input_popup_rect caret = {sx, sy, 0, 0};
	if (active->input->current.features & WLR_TEXT_INPUT_V3_FEATURE_CURSOR_RECTANGLE) {
		struct wlr_box c = active->input->current.cursor_rectangle;
		caret = (struct input_popup_rect){sx + c.x, sy + c.y, c.width, c.height};
	}
	struct input_popup_rect at = input_popup_place(caret, surface->current.width,
		surface->current.height, (struct input_popup_rect){output.x, output.y, output.width, output.height});
	wlr_scene_node_set_position(&entry->tree->node, at.x, at.y);
	// Fcitx redraws on a new rectangle; send it only when it changes.
	struct wlr_box relative = {caret.x - at.x, caret.y - at.y, caret.width, caret.height};
	if (!wlr_box_equal(&relative, &entry->sent)) {
		entry->sent = relative;
		wlr_input_popup_surface_v2_send_text_input_rectangle(entry->popup, &relative);
	}
}

static void place_popups(struct input_method_relay *relay) {
	struct input_popup *entry;
	wl_list_for_each(entry, &relay->popup_list, link) place_popup(entry);
}

static void send_state(struct wlr_input_method_v2 *method, struct wlr_text_input_v3 *input) {
	if (input->active_features & WLR_TEXT_INPUT_V3_FEATURE_SURROUNDING_TEXT)
		wlr_input_method_v2_send_surrounding_text(method, input->current.surrounding.text,
			input->current.surrounding.cursor, input->current.surrounding.anchor);
	wlr_input_method_v2_send_text_change_cause(method, input->current.text_change_cause);
	if (input->active_features & WLR_TEXT_INPUT_V3_FEATURE_CONTENT_TYPE)
		wlr_input_method_v2_send_content_type(method, input->current.content_type.hint,
			input->current.content_type.purpose);
}

static struct text_input *enabled_input(struct input_method_relay *relay) {
	if (!relay->method) return NULL;
	struct text_input *entry;
	wl_list_for_each(entry, &relay->inputs, link) {
		if (entry->input->focused_surface && entry->input->current_enabled) return entry;
	}
	return NULL;
}

// Activate the input method for next, or deactivate it. A re-enable of the
// active field restarts it, as text-input-v3 resets the field's state.
static void activate(struct input_method_relay *relay, struct text_input *next, bool restart) {
	struct text_input *previous = relay->active;
	relay->active = next;
	struct wlr_input_method_v2 *method = relay->method;
	if (method && (previous != next || restart)) {
		if (previous && previous != next) wlr_input_method_v2_send_deactivate(method);
		if (next) {
			wlr_input_method_v2_send_activate(method);
			send_state(method, next->input);
		}
		wlr_input_method_v2_send_done(method);
	}
	place_popups(relay);
}

// Text inputs of the focused surface's client get enter while an input
// method exists; all others are left.
static void update_inputs(struct input_method_relay *relay) {
	struct text_input *entry;
	wl_list_for_each(entry, &relay->inputs, link) {
		struct wlr_text_input_v3 *input = entry->input;
		struct wlr_surface *next = relay->method && relay->focus &&
			same_client(input->resource, relay->focus) ? relay->focus : NULL;
		if (input->focused_surface == next) continue;
		if (input->focused_surface) wlr_text_input_v3_send_leave(input);
		if (next) wlr_text_input_v3_send_enter(input, next);
	}
}

static void set_focus(struct input_method_relay *relay, struct wlr_surface *surface) {
	if (relay->focus == surface) return;
	if (relay->focus) wl_list_remove(&relay->focus_destroy.link);
	relay->focus = surface;
	if (surface) wl_signal_add(&surface->events.destroy, &relay->focus_destroy);
	update_inputs(relay);
	activate(relay, enabled_input(relay), false);
}

static void focus_change(struct wl_listener *listener, void *data) {
	struct input_method_relay *relay = wl_container_of(listener, relay, focus_change);
	struct wlr_seat_keyboard_focus_change_event *event = data;
	set_focus(relay, event->new_surface);
}

static void focus_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct input_method_relay *relay = wl_container_of(listener, relay, focus_destroy);
	set_focus(relay, NULL);
}

static void text_input_enable(struct wl_listener *listener, void *data) {
	(void)data;
	struct text_input *entry = wl_container_of(listener, entry, enable);
	struct text_input *next = enabled_input(entry->relay);
	activate(entry->relay, next, next == entry);
}

static void text_input_disable(struct wl_listener *listener, void *data) {
	(void)data;
	struct text_input *entry = wl_container_of(listener, entry, disable);
	activate(entry->relay, enabled_input(entry->relay), false);
}

static void text_input_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct text_input *entry = wl_container_of(listener, entry, commit);
	struct input_method_relay *relay = entry->relay;
	if (relay->active != entry || !relay->method) return;
	send_state(relay->method, entry->input);
	wlr_input_method_v2_send_done(relay->method);
	place_popups(relay);
}

static void text_input_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct text_input *entry = wl_container_of(listener, entry, destroy);
	struct input_method_relay *relay = entry->relay;
	wl_list_remove(&entry->enable.link);
	wl_list_remove(&entry->commit.link);
	wl_list_remove(&entry->disable.link);
	wl_list_remove(&entry->destroy.link);
	wl_list_remove(&entry->link);
	free(entry);
	activate(relay, enabled_input(relay), false);
}

static void new_text_input(struct wl_listener *listener, void *data) {
	struct input_method_relay *relay = wl_container_of(listener, relay, new_text_input);
	struct wlr_text_input_v3 *input = data;
	if (input->seat != relay->seat) return;
	struct text_input *entry = calloc(1, sizeof(*entry));
	if (!entry) {
		wl_resource_post_no_memory(input->resource);
		return;
	}
	entry->relay = relay;
	entry->input = input;
	entry->enable.notify = text_input_enable;
	wl_signal_add(&input->events.enable, &entry->enable);
	entry->commit.notify = text_input_commit;
	wl_signal_add(&input->events.commit, &entry->commit);
	entry->disable.notify = text_input_disable;
	wl_signal_add(&input->events.disable, &entry->disable);
	entry->destroy.notify = text_input_destroy;
	wl_signal_add(&input->events.destroy, &entry->destroy);
	wl_list_insert(&relay->inputs, &entry->link);
	update_inputs(relay);
}

// Composition goes only to the field the input method was activated for.
static void method_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct input_method_relay *relay = wl_container_of(listener, relay, method_commit);
	struct text_input *active = relay->active;
	if (!active || !active->input->focused_surface) return;
	struct wlr_input_method_v2_state *state = &relay->method->current;
	struct wlr_text_input_v3 *input = active->input;
	if (state->preedit.text)
		wlr_text_input_v3_send_preedit_string(input, state->preedit.text,
			state->preedit.cursor_begin, state->preedit.cursor_end);
	if (state->commit_text) wlr_text_input_v3_send_commit_string(input, state->commit_text);
	if (state->delete.before_length || state->delete.after_length)
		wlr_text_input_v3_send_delete_surrounding_text(input,
			state->delete.before_length, state->delete.after_length);
	wlr_text_input_v3_send_done(input);
}

// The grab ended (deactivation or Fcitx exited): ordinary delivery resumes
// with the physical keyboard and its current modifiers.
static void grab_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct input_method_relay *relay = wl_container_of(listener, relay, grab_destroy);
	wl_list_remove(&relay->grab_destroy.link);
	if (!relay->keyboard->keymap) return;
	wlr_seat_set_keyboard(relay->seat, relay->keyboard);
	wlr_seat_keyboard_notify_modifiers(relay->seat, &relay->keyboard->modifiers);
}

static void method_grab(struct wl_listener *listener, void *data) {
	struct input_method_relay *relay = wl_container_of(listener, relay, method_grab);
	struct wlr_input_method_keyboard_grab_v2 *grab = data;
	if (relay->keyboard->keymap) wlr_input_method_keyboard_grab_v2_set_keyboard(grab, relay->keyboard);
	relay->grab_destroy.notify = grab_destroy;
	wl_signal_add(&grab->events.destroy, &relay->grab_destroy);
}

static void popup_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct input_popup *entry = wl_container_of(listener, entry, commit);
	place_popup(entry);
}

static void popup_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct input_popup *entry = wl_container_of(listener, entry, destroy);
	wl_list_remove(&entry->commit.link);
	wl_list_remove(&entry->destroy.link);
	wl_list_remove(&entry->link);
	wlr_scene_node_destroy(&entry->tree->node);
	free(entry);
}

static void method_popup(struct wl_listener *listener, void *data) {
	struct input_method_relay *relay = wl_container_of(listener, relay, method_popup);
	struct wlr_input_popup_surface_v2 *popup = data;
	struct input_popup *entry = calloc(1, sizeof(*entry));
	if (entry) entry->tree = wlr_scene_subsurface_tree_create(relay->popups, popup->surface);
	if (!entry || !entry->tree) {
		free(entry);
		wl_resource_post_no_memory(popup->resource);
		return;
	}
	entry->relay = relay;
	entry->popup = popup;
	entry->sent = (struct wlr_box){-1, -1, -1, -1};
	entry->commit.notify = popup_commit;
	wl_signal_add(&popup->surface->events.commit, &entry->commit);
	entry->destroy.notify = popup_destroy;
	wl_signal_add(&popup->events.destroy, &entry->destroy);
	wl_list_insert(&relay->popup_list, &entry->link);
	place_popup(entry);
}

static void method_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct input_method_relay *relay = wl_container_of(listener, relay, method_destroy);
	wl_list_remove(&relay->method_commit.link);
	wl_list_remove(&relay->method_grab.link);
	wl_list_remove(&relay->method_popup.link);
	wl_list_remove(&relay->method_destroy.link);
	relay->method = NULL;
	relay->active = NULL;
	update_inputs(relay);
	place_popups(relay);
}

static void new_input_method(struct wl_listener *listener, void *data) {
	struct input_method_relay *relay = wl_container_of(listener, relay, new_input_method);
	struct wlr_input_method_v2 *method = data;
	if (method->seat != relay->seat || relay->method ||
			!authorized_client(relay, wl_resource_get_client(method->resource))) {
		wlr_input_method_v2_send_unavailable(method);
		return;
	}
	relay->method = method;
	relay->method_commit.notify = method_commit;
	wl_signal_add(&method->events.commit, &relay->method_commit);
	relay->method_grab.notify = method_grab;
	wl_signal_add(&method->events.grab_keyboard, &relay->method_grab);
	relay->method_popup.notify = method_popup;
	wl_signal_add(&method->events.new_popup_surface, &relay->method_popup);
	relay->method_destroy.notify = method_destroy;
	wl_signal_add(&method->events.destroy, &relay->method_destroy);
	update_inputs(relay);
	activate(relay, enabled_input(relay), false);
}

// The physical keyboard stays on the seat while Fcitx's keymap matches it,
// so clients do not receive a new keymap for each forwarded key.
static void use_keyboard(struct input_method_relay *relay, struct wlr_keyboard *keyboard) {
	struct wlr_keyboard *current = wlr_seat_get_keyboard(relay->seat);
	if (current == keyboard) return;
	if (current == relay->keyboard && current->keymap && keyboard->keymap &&
			wlr_keyboard_keymaps_match(current->keymap, keyboard->keymap)) return;
	wlr_seat_set_keyboard(relay->seat, keyboard);
}

// Keys Fcitx forwards go to the focused client, bypassing the WM's
// shortcuts and the grab.
static void virtual_key(struct wl_listener *listener, void *data) {
	struct virtual_keyboard *entry = wl_container_of(listener, entry, key);
	struct wlr_keyboard_key_event *event = data;
	use_keyboard(entry->relay, entry->keyboard);
	wlr_seat_keyboard_notify_key(entry->relay->seat, event->time_msec, event->keycode, event->state);
}

static void virtual_modifiers(struct wl_listener *listener, void *data) {
	(void)data;
	struct virtual_keyboard *entry = wl_container_of(listener, entry, modifiers);
	use_keyboard(entry->relay, entry->keyboard);
	wlr_seat_keyboard_notify_modifiers(entry->relay->seat, &entry->keyboard->modifiers);
}

static void virtual_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct virtual_keyboard *entry = wl_container_of(listener, entry, destroy);
	struct input_method_relay *relay = entry->relay;
	// Keep the seat's focus; only its keyboard returns to the physical one.
	if (wlr_seat_get_keyboard(relay->seat) == entry->keyboard && relay->keyboard->keymap)
		wlr_seat_set_keyboard(relay->seat, relay->keyboard);
	wl_list_remove(&entry->key.link);
	wl_list_remove(&entry->modifiers.link);
	wl_list_remove(&entry->destroy.link);
	wl_list_remove(&entry->link);
	free(entry);
}

static void new_virtual_keyboard(struct wl_listener *listener, void *data) {
	struct input_method_relay *relay = wl_container_of(listener, relay, new_virtual_keyboard);
	struct wlr_virtual_keyboard_v1 *keyboard = data;
	struct virtual_keyboard *entry = calloc(1, sizeof(*entry));
	if (!entry) {
		wl_resource_post_no_memory(keyboard->resource);
		return;
	}
	entry->relay = relay;
	entry->keyboard = &keyboard->keyboard;
	entry->key.notify = virtual_key;
	wl_signal_add(&keyboard->keyboard.events.key, &entry->key);
	entry->modifiers.notify = virtual_modifiers;
	wl_signal_add(&keyboard->keyboard.events.modifiers, &entry->modifiers);
	entry->destroy.notify = virtual_destroy;
	wl_signal_add(&keyboard->keyboard.base.events.destroy, &entry->destroy);
	wl_list_insert(&relay->keyboards, &entry->link);
}

struct input_method_relay *input_method_relay_create(struct wl_display *display,
		struct wlr_seat *seat, struct wlr_keyboard *keyboard, struct wlr_scene_tree *popups,
		input_method_place place, void (*refresh)(void *), void *data) {
	struct input_method_relay *relay = calloc(1, sizeof(*relay));
	if (!relay) return NULL;
	relay->text_inputs = wlr_text_input_manager_v3_create(display);
	relay->input_methods = wlr_input_method_manager_v2_create(display);
	relay->virtual_keyboards = wlr_virtual_keyboard_manager_v1_create(display);
	if (!relay->text_inputs || !relay->input_methods || !relay->virtual_keyboards) {
		free(relay);
		return NULL;
	}
	relay->display = display;
	relay->seat = seat;
	relay->keyboard = keyboard;
	relay->popups = popups;
	relay->place = place;
	relay->refresh = refresh;
	relay->data = data;
	wl_list_init(&relay->inputs);
	wl_list_init(&relay->popup_list);
	wl_list_init(&relay->keyboards);
	relay->new_text_input.notify = new_text_input;
	wl_signal_add(&relay->text_inputs->events.new_text_input, &relay->new_text_input);
	relay->new_input_method.notify = new_input_method;
	wl_signal_add(&relay->input_methods->events.new_input_method, &relay->new_input_method);
	relay->new_virtual_keyboard.notify = new_virtual_keyboard;
	wl_signal_add(&relay->virtual_keyboards->events.new_virtual_keyboard, &relay->new_virtual_keyboard);
	relay->focus_change.notify = focus_change;
	wl_signal_add(&seat->keyboard_state.events.focus_change, &relay->focus_change);
	relay->focus_destroy.notify = focus_destroy;
	wl_display_set_global_filter(display, global_filter, relay);
	set_focus(relay, seat->keyboard_state.focused_surface);
	return relay;
}

bool input_method_relay_global_allowed(const struct wl_client *client, const struct wl_global *global, void *relay) {
	return !relay || global_filter(client, global, relay);
}

void input_method_relay_authorize(struct input_method_relay *relay, pid_t pid) {
	if (relay) relay->authorized = pid;
}

static struct wlr_input_method_keyboard_grab_v2 *active_grab(struct input_method_relay *relay) {
	if (!relay || !relay->method || !relay->active || !relay->keyboard->keymap) return NULL;
	return relay->method->keyboard_grab;
}

bool input_method_relay_key(struct input_method_relay *relay, uint32_t time, uint32_t key, uint32_t state) {
	struct wlr_input_method_keyboard_grab_v2 *grab = active_grab(relay);
	if (!grab) return false;
	wlr_input_method_keyboard_grab_v2_set_keyboard(grab, relay->keyboard);
	wlr_input_method_keyboard_grab_v2_send_key(grab, time, key, state);
	return true;
}

bool input_method_relay_modifiers(struct input_method_relay *relay) {
	struct wlr_input_method_keyboard_grab_v2 *grab = active_grab(relay);
	if (!grab) return false;
	wlr_input_method_keyboard_grab_v2_set_keyboard(grab, relay->keyboard);
	wlr_input_method_keyboard_grab_v2_send_modifiers(grab, &relay->keyboard->modifiers);
	return true;
}

struct wlr_surface *input_method_relay_popup_at(struct input_method_relay *relay,
		double x, double y, double *sx, double *sy) {
	if (!relay || wl_list_empty(&relay->popup_list)) return NULL;
	struct wlr_scene_node *node = wlr_scene_node_at(&relay->popups->node, x, y, sx, sy);
	if (!node || node->type != WLR_SCENE_NODE_BUFFER) return NULL;
	struct wlr_scene_surface *surface = wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(node));
	return surface ? surface->surface : NULL;
}

void input_method_relay_destroy(struct input_method_relay *relay) {
	if (!relay) return;
	wl_display_set_global_filter(relay->display, NULL, NULL);
	if (relay->method && relay->method->keyboard_grab) wl_list_remove(&relay->grab_destroy.link);
	if (relay->method) method_destroy(&relay->method_destroy, NULL);
	struct text_input *input, *next_input;
	wl_list_for_each_safe(input, next_input, &relay->inputs, link) {
		wl_list_remove(&input->enable.link);
		wl_list_remove(&input->commit.link);
		wl_list_remove(&input->disable.link);
		wl_list_remove(&input->destroy.link);
		wl_list_remove(&input->link);
		free(input);
	}
	struct input_popup *popup, *next_popup;
	wl_list_for_each_safe(popup, next_popup, &relay->popup_list, link) popup_destroy(&popup->destroy, NULL);
	struct virtual_keyboard *keyboard, *next_keyboard;
	wl_list_for_each_safe(keyboard, next_keyboard, &relay->keyboards, link)
		virtual_destroy(&keyboard->destroy, NULL);
	if (relay->focus) wl_list_remove(&relay->focus_destroy.link);
	wl_list_remove(&relay->focus_change.link);
	wl_list_remove(&relay->new_text_input.link);
	wl_list_remove(&relay->new_input_method.link);
	wl_list_remove(&relay->new_virtual_keyboard.link);
	free(relay);
}
