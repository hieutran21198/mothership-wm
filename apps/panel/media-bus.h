#ifndef MOTHERSHIP_MEDIA_BUS_H
#define MOTHERSHIP_MEDIA_BUS_H

#include <gio/gio.h>

struct media_source {
	guint id;
	GDBusProxy *proxy;
	char *name, *owner, *label, *title, *artist, *art, *track;
	gint pid;
	gboolean identified, available, playing, paused, play, pause, next, previous, seek;
	gint64 length, position, sampled;
	double rate;
	guint position_request;
};

enum media_command { MEDIA_PLAY, MEDIA_PAUSE, MEDIA_PREVIOUS, MEDIA_NEXT, MEDIA_SEEK };
void media_bus_connect(const char *address);
void media_bus_disconnect(void);
GPtrArray *media_bus_sources(void);
struct media_source *media_bus_find(guint id);
gint media_bus_audio_pid(const struct media_source *source);
gint64 media_bus_position(const struct media_source *source);
void media_bus_command(guint id, enum media_command command, const char *track, gint64 position);

#endif
