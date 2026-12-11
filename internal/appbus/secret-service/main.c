#include <gio/gio.h>
#include <stdio.h>

#define SERVICE "org.freedesktop.secrets"
#define ROOT "/org/freedesktop/secrets"
#define BUS "org.freedesktop.DBus"
#define BUS_PATH "/org/freedesktop/DBus"

struct relay {
    GDBusConnection *local;
    const char *upstream;
    GHashTable *clients;
};

struct client {
    struct relay *relay;
    char *name;
    GDBusConnection *connection;
    GCancellable *pending;
    guint signals;
};

struct request {
    struct relay *relay;
    GDBusMessage *message;
};

static gboolean secret_path(const char *path) {
    return path && (g_str_equal(path, ROOT) || g_str_has_prefix(path, ROOT "/"));
}

static gboolean secret_interface(const char *interface) {
    return interface && (g_str_equal(interface, "org.freedesktop.Secret.Service") ||
        g_str_equal(interface, "org.freedesktop.Secret.Collection") ||
        g_str_equal(interface, "org.freedesktop.Secret.Item") ||
        g_str_equal(interface, "org.freedesktop.Secret.Session") ||
        g_str_equal(interface, "org.freedesktop.Secret.Prompt"));
}

static void free_client(gpointer data) {
    struct client *client = data;
    g_dbus_connection_signal_unsubscribe(client->connection, client->signals);
    g_cancellable_cancel(client->pending);
    g_dbus_connection_close(client->connection, NULL, NULL, NULL);
    g_object_unref(client->connection);
    g_object_unref(client->pending);
    g_free(client->name);
    g_free(client);
}

static void provider_signal(GDBusConnection *connection G_GNUC_UNUSED,
    const char *sender G_GNUC_UNUSED, const char *path, const char *interface,
    const char *member, GVariant *body, gpointer data) {
    struct client *client = data;
    if (secret_path(path) && (secret_interface(interface) ||
        g_str_equal(interface, "org.freedesktop.DBus.Properties"))) {
        g_dbus_connection_emit_signal(client->relay->local, client->name, path,
            interface, member, body, NULL);
    }
}

static void client_departed(GDBusConnection *connection G_GNUC_UNUSED,
    const char *sender G_GNUC_UNUSED, const char *path G_GNUC_UNUSED,
    const char *interface G_GNUC_UNUSED, const char *member G_GNUC_UNUSED,
    GVariant *body, gpointer data) {
    struct relay *relay = data;
    const char *name, *old_owner, *new_owner;
    g_variant_get(body, "(&s&s&s)", &name, &old_owner, &new_owner);
    if (*name == ':' && *old_owner && !*new_owner)
        g_hash_table_remove(relay->clients, name);
}

static struct client *get_client(struct relay *relay, const char *name) {
    struct client *client = g_hash_table_lookup(relay->clients, name);
    if (client && !g_dbus_connection_is_closed(client->connection))
        return client;
    g_hash_table_remove(relay->clients, name);

    // Dispatch happens on the main context. A caller may have exited while
    // its message was queued by the connection worker.
    g_autoptr(GVariant) owner = g_dbus_connection_call_sync(relay->local, BUS,
        BUS_PATH, BUS, "NameHasOwner", g_variant_new("(s)", name),
        G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, 2000, NULL, NULL);
    gboolean present = FALSE;
    if (owner)
        g_variant_get(owner, "(b)", &present);
    if (!present)
        return NULL;

    GDBusConnection *connection = g_dbus_connection_new_for_address_sync(
        relay->upstream, G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
        G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION, NULL, NULL, NULL);
    if (!connection)
        return NULL;
    client = g_new0(struct client, 1);
    client->relay = relay;
    client->name = g_strdup(name);
    client->connection = connection;
    client->pending = g_cancellable_new();
    client->signals = g_dbus_connection_signal_subscribe(connection, SERVICE, NULL, NULL, NULL,
        NULL, G_DBUS_SIGNAL_FLAGS_NONE, provider_signal, client, NULL);
    g_hash_table_insert(relay->clients, client->name, client);
    return client;
}

static void send_error(struct request *request, const char *name, const char *text) {
    if (g_dbus_message_get_flags(request->message) & G_DBUS_MESSAGE_FLAGS_NO_REPLY_EXPECTED)
        return;
    g_autoptr(GDBusMessage) reply = g_dbus_message_new_method_error_literal(
        request->message, name, text);
    g_dbus_connection_send_message(request->relay->local, reply,
        G_DBUS_SEND_MESSAGE_FLAGS_NONE, NULL, NULL);
}

static void free_request(struct request *request) {
    g_object_unref(request->message);
    g_free(request);
}

static void provider_reply(GObject *source, GAsyncResult *result, gpointer data) {
    struct request *request = data;
    g_autoptr(GError) error = NULL;
    g_autoptr(GDBusMessage) response = g_dbus_connection_send_message_with_reply_finish(
        G_DBUS_CONNECTION(source), result, &error);
    if (response) {
        g_autoptr(GDBusMessage) reply = g_dbus_message_new_method_reply(request->message);
        g_dbus_message_set_message_type(reply, g_dbus_message_get_message_type(response));
        if (g_dbus_message_get_message_type(response) == G_DBUS_MESSAGE_TYPE_ERROR)
            g_dbus_message_set_error_name(reply, g_dbus_message_get_error_name(response));
        g_dbus_message_set_body(reply, g_dbus_message_get_body(response));
        g_dbus_connection_send_message(request->relay->local, reply,
            G_DBUS_SEND_MESSAGE_FLAGS_NONE, NULL, NULL);
    } else if (!g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
        send_error(request, BUS ".Error.NoReply", "The desktop keyring did not respond");
    }
    free_request(request);
}

static gboolean forward_request(gpointer data) {
    struct request *request = data;
    GDBusMessage *message = request->message;
    const char *path = g_dbus_message_get_path(message);
    const char *interface = g_dbus_message_get_interface(message);
    if (!secret_path(path) || g_dbus_message_get_num_unix_fds(message) ||
        (!secret_interface(interface) && !(interface &&
            (g_str_equal(interface, BUS ".Properties") ||
             g_str_equal(interface, BUS ".Introspectable") ||
             g_str_equal(interface, BUS ".Peer"))))) {
        send_error(request, BUS ".Error.UnknownMethod", "Only Secret Service objects are available");
        free_request(request);
        return G_SOURCE_REMOVE;
    }

    struct client *client = get_client(request->relay, g_dbus_message_get_sender(message));
    if (!client) {
        send_error(request, BUS ".Error.ServiceUnknown", "The desktop keyring bus is unavailable");
        free_request(request);
        return G_SOURCE_REMOVE;
    }
    g_autoptr(GDBusMessage) call = g_dbus_message_new_method_call(SERVICE, path,
        interface, g_dbus_message_get_member(message));
    g_dbus_message_set_body(call, g_dbus_message_get_body(message));
    g_dbus_message_set_flags(call, g_dbus_message_get_flags(message));
    if (g_dbus_message_get_flags(call) & G_DBUS_MESSAGE_FLAGS_NO_REPLY_EXPECTED) {
        g_dbus_connection_send_message(client->connection, call,
            G_DBUS_SEND_MESSAGE_FLAGS_NONE, NULL, NULL);
        free_request(request);
    } else {
        g_dbus_connection_send_message_with_reply(client->connection, call,
            G_DBUS_SEND_MESSAGE_FLAGS_NONE, 25000, NULL, client->pending,
            provider_reply, request);
    }
    return G_SOURCE_REMOVE;
}

static GDBusMessage *local_filter(GDBusConnection *connection, GDBusMessage *message,
    gboolean incoming, gpointer data) {
    if (!incoming || g_dbus_message_get_message_type(message) != G_DBUS_MESSAGE_TYPE_METHOD_CALL)
        return message;
    const char *destination = g_dbus_message_get_destination(message);
    if (!destination || (!g_str_equal(destination, SERVICE) &&
        !g_str_equal(destination, g_dbus_connection_get_unique_name(connection))))
        return message;
    struct request *request = g_new(struct request, 1);
    request->relay = data;
    request->message = message;
    g_idle_add_full(G_PRIORITY_DEFAULT, forward_request, request, NULL);
    return NULL;
}

static void local_closed(GDBusConnection *connection G_GNUC_UNUSED,
    gboolean vanished G_GNUC_UNUSED, GError *error G_GNUC_UNUSED, gpointer data) {
    g_main_loop_quit(data);
}

int main(int argc, char **argv) {
    if (argc != 3 || g_str_equal(argv[1], argv[2]))
        return 2;
    g_autoptr(GError) error = NULL;
    g_autoptr(GDBusConnection) local = g_dbus_connection_new_for_address_sync(argv[1],
        G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
        G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION, NULL, NULL, &error);
    if (!local) {
        fprintf(stderr, "Secret Service: %s\n", error->message);
        return 1;
    }
    g_autoptr(GHashTable) clients = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, free_client);
    struct relay relay = { .local = local, .upstream = argv[2], .clients = clients };
    g_autoptr(GMainLoop) loop = g_main_loop_new(NULL, FALSE);
    g_signal_connect(local, "closed", G_CALLBACK(local_closed), loop);
    g_dbus_connection_signal_subscribe(local, BUS, BUS, "NameOwnerChanged", BUS_PATH,
        NULL, G_DBUS_SIGNAL_FLAGS_NONE, client_departed, &relay, NULL);
    g_dbus_connection_add_filter(local, local_filter, &relay, NULL);

    g_autoptr(GVariant) acquired = g_dbus_connection_call_sync(local, BUS, BUS_PATH, BUS,
        "RequestName", g_variant_new("(su)", SERVICE, 4u),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 2000, NULL, &error);
    guint32 status = 0;
    if (acquired)
        g_variant_get(acquired, "(u)", &status);
    if (status != 1) {
        fprintf(stderr, "Secret Service: %s\n", error ? error->message : "name already in use");
        return 1;
    }

    puts("READY");
    fflush(stdout);
    g_main_loop_run(loop);
    return 0;
}
