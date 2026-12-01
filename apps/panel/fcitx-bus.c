//go:build linux && cgo && panel

#include "fcitx-bus.h"
#include <gio/gio.h>

#define FCITX_NAME "org.fcitx.Fcitx5"
#define FCITX_PATH "/controller"
#define FCITX_CONTROLLER "org.fcitx.Fcitx.Controller1"
#define STATUS_ITEM "org.kde.StatusNotifierItem"
#define CALL_TIMEOUT 1000
// Signals often come in bursts (focus, icon, tooltip); read once after them.
#define READ_DELAY_MS 120

extern void panelInputMethodReport(char *);

static GDBusConnection *bus;
static GCancellable *calls;
static guint watch, groups_signal, item_signal, read_timer;
static char *owner, *next_method;
// Replies from a previous Fcitx instance are dropped.
static guint generation;
static gboolean reading, read_again;
static GString *pending;

static void schedule_read(guint delay);

static void append_field(GString *out, const char *value) {
	g_string_append_c(out, '\t');
	for (const char *c = value ? value : ""; *c; c++)
		g_string_append_c(out, *c == '\t' || *c == '\n' || *c == '\r' ? ' ' : *c);
}

static void drop_pending(void) {
	if (pending) g_string_free(pending, TRUE);
	pending = NULL;
}

static void finish_read(void) {
	reading = FALSE;
	drop_pending();
	if (read_again) {
		read_again = FALSE;
		schedule_read(0);
	}
}

// A failed or unanswered read leaves the label as it was.
static void current_done(GObject *source, GAsyncResult *result, gpointer data) {
	g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, NULL);
	if (GPOINTER_TO_UINT(data) != generation) return;
	if (reply && pending) {
		const char *current = NULL;
		g_variant_get(reply, "(&s)", &current);
		g_string_append(pending, "current");
		append_field(pending, current);
		g_string_append_c(pending, '\n');
		panelInputMethodReport(pending->str);
	}
	finish_read();
}

static void group_done(GObject *source, GAsyncResult *result, gpointer data) {
	g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, NULL);
	if (GPOINTER_TO_UINT(data) != generation) return;
	if (!reply || !owner) {
		finish_read();
		return;
	}
	// (group, default, layout, a{sv}, a(unique, name, native, icon, label,
	// language, addon, configurable, layout, a{sv})) in group order.
	g_autoptr(GVariant) entries = g_variant_get_child_value(reply, 4);
	pending = g_string_new(NULL);
	for (gsize i = 0; i < g_variant_n_children(entries); i++) {
		g_autoptr(GVariant) entry = g_variant_get_child_value(entries, i);
		const char *unique, *name, *label, *language;
		g_variant_get_child(entry, 0, "&s", &unique);
		g_variant_get_child(entry, 1, "&s", &name);
		g_variant_get_child(entry, 4, "&s", &label);
		g_variant_get_child(entry, 5, "&s", &language);
		g_string_append(pending, "method");
		append_field(pending, unique);
		append_field(pending, name);
		append_field(pending, label);
		append_field(pending, language);
		g_string_append_c(pending, '\n');
	}
	g_dbus_connection_call(bus, owner, FCITX_PATH, FCITX_CONTROLLER, "CurrentInputMethod", NULL,
		G_VARIANT_TYPE("(s)"), G_DBUS_CALL_FLAGS_NO_AUTO_START, CALL_TIMEOUT, calls,
		current_done, GUINT_TO_POINTER(generation));
}

static gboolean read_now(gpointer data) {
	(void)data;
	read_timer = 0;
	if (!bus || !owner) return G_SOURCE_REMOVE;
	if (reading) {
		read_again = TRUE;
		return G_SOURCE_REMOVE;
	}
	reading = TRUE;
	g_dbus_connection_call(bus, owner, FCITX_PATH, FCITX_CONTROLLER, "FullInputMethodGroupInfo",
		g_variant_new("(s)", ""), G_VARIANT_TYPE("(sssa{sv}a(sssssssbsa{sv}))"),
		G_DBUS_CALL_FLAGS_NO_AUTO_START, CALL_TIMEOUT, calls, group_done, GUINT_TO_POINTER(generation));
	return G_SOURCE_REMOVE;
}

static void schedule_read(guint delay) {
	if (!owner || read_timer) return;
	read_timer = g_timeout_add(delay, read_now, NULL);
}

// Fcitx's controller has no method-changed signal. Its status item emits
// NewIcon or a tooltip change on a switch and on a change of focused field.
static void item_changed(GDBusConnection *b, const char *sender, const char *path, const char *iface,
		const char *name, GVariant *value, gpointer data) {
	(void)b; (void)sender; (void)path; (void)iface; (void)name; (void)value; (void)data;
	schedule_read(READ_DELAY_MS);
}

static void fcitx_appeared(GDBusConnection *b, const char *name, const char *name_owner, gpointer data) {
	(void)b; (void)name; (void)data;
	g_free(owner);
	owner = g_strdup(name_owner);
	generation++;
	reading = read_again = FALSE;
	drop_pending();
	schedule_read(0);
}

static void fcitx_vanished(GDBusConnection *b, const char *name, gpointer data) {
	(void)b; (void)name; (void)data;
	gboolean was = owner != NULL;
	g_clear_pointer(&owner, g_free);
	g_clear_pointer(&next_method, g_free);
	generation++;
	reading = read_again = FALSE;
	drop_pending();
	if (read_timer) g_source_remove(read_timer);
	read_timer = 0;
	if (was) panelInputMethodReport("");
}

void fcitx_bus_set_next(const char *unique_name) {
	g_free(next_method);
	next_method = unique_name && *unique_name ? g_strdup(unique_name) : NULL;
}

static void switch_done(GObject *source, GAsyncResult *result, gpointer data) {
	g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, NULL);
	if (GPOINTER_TO_UINT(data) == generation) schedule_read(0);
}

void fcitx_bus_switch(void) {
	if (!bus || !owner || !next_method) return;
	g_dbus_connection_call(bus, owner, FCITX_PATH, FCITX_CONTROLLER, "SetCurrentIM",
		g_variant_new("(s)", next_method), NULL, G_DBUS_CALL_FLAGS_NO_AUTO_START, CALL_TIMEOUT,
		calls, switch_done, GUINT_TO_POINTER(generation));
}

void fcitx_bus_connect(const char *address) {
	if (bus || !address) return;
	bus = g_dbus_connection_new_for_address_sync(address, G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
		G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION, NULL, NULL, NULL);
	if (!bus) return;
	g_dbus_connection_set_exit_on_close(bus, FALSE);
	calls = g_cancellable_new();
	groups_signal = g_dbus_connection_signal_subscribe(bus, FCITX_NAME, FCITX_CONTROLLER,
		"InputMethodGroupsChanged", FCITX_PATH, NULL, G_DBUS_SIGNAL_FLAGS_NONE, item_changed, NULL, NULL);
	item_signal = g_dbus_connection_signal_subscribe(bus, NULL, STATUS_ITEM, NULL, NULL, NULL,
		G_DBUS_SIGNAL_FLAGS_NONE, item_changed, NULL, NULL);
	watch = g_bus_watch_name_on_connection(bus, FCITX_NAME, G_BUS_NAME_WATCHER_FLAGS_NONE,
		fcitx_appeared, fcitx_vanished, NULL, NULL);
}

void fcitx_bus_disconnect(void) {
	if (!bus) return;
	g_bus_unwatch_name(watch);
	g_dbus_connection_signal_unsubscribe(bus, groups_signal);
	g_dbus_connection_signal_unsubscribe(bus, item_signal);
	if (read_timer) g_source_remove(read_timer);
	read_timer = 0;
	generation++;
	reading = read_again = FALSE;
	drop_pending();
	g_cancellable_cancel(calls);
	g_clear_object(&calls);
	g_clear_pointer(&owner, g_free);
	g_clear_pointer(&next_method, g_free);
	g_clear_object(&bus);
}
