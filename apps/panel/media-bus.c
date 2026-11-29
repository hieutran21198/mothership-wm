//go:build linux && cgo && panel

#include "media-bus.h"
#include "media-player.h"
#include <math.h>
#include <unistd.h>

#define MPRIS_NAME "org.mpris.MediaPlayer2"
#define MPRIS_PATH "/org/mpris/MediaPlayer2"
#define PLAYER_IFACE MPRIS_NAME ".Player"
#define DBUS_NAME "org.freedesktop.DBus"
#define DBUS_PATH "/org/freedesktop/DBus"
#define PROPERTIES "org.freedesktop.DBus.Properties"
#define NO_TRACK MPRIS_PATH "/TrackList/NoTrack"

static GDBusConnection *bus;
static GCancellable *session;
static GPtrArray *sources;
static guint next_id, name_signal;

static void source_free(gpointer data) {
	struct media_source *s=data;
	if(s->proxy) g_signal_handlers_disconnect_by_data(s->proxy,s);
	g_clear_object(&s->proxy);
	g_free(s->name);g_free(s->owner);g_free(s->label);g_free(s->title);
	g_free(s->artist);g_free(s->art);g_free(s->track);g_free(s);
}

GPtrArray *media_bus_sources(void) {return sources;}
struct media_source *media_bus_find(guint id) {
	for(guint i=0;sources && i<sources->len;i++) {
		struct media_source *s=g_ptr_array_index(sources,i);
		if(s->id==id)return s;
	}
	return NULL;
}

static gint index_for_name(const char *name) {
	for(guint i=0;sources && i<sources->len;i++) {
		struct media_source *s=g_ptr_array_index(sources,i);
		if(g_str_equal(s->name,name))return (gint)i;
	}
	return -1;
}

// Browsers can advertise multiple players from the same process. The stream
// cannot be attributed to one of them from a process ID alone.
gint media_bus_audio_pid(const struct media_source *s) {
	if(!s || s->pid<=0)return 0;
	for(guint i=0;i<sources->len;i++) {
		struct media_source *other=g_ptr_array_index(sources,i);
		if(other==s || !other->available)continue;
		if(!other->identified || other->pid==s->pid)return 0;
	}
	return s->pid;
}

gint64 media_bus_position(const struct media_source *s) {
	double pos=s->position;
	if(s->playing && s->sampled)pos+=(g_get_monotonic_time()-s->sampled)*s->rate;
	return (gint64)CLAMP(pos,0.,(double)s->length);
}

static gboolean flag(GDBusProxy *proxy,const char *key) {
	g_autoptr(GVariant) value=g_dbus_proxy_get_cached_property(proxy,key);
	return value && g_variant_is_of_type(value,G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(value);
}

static void copy_text(char **dest,const char *value) {
	if(!value)value="";
	if(g_strcmp0(*dest,value)==0)return;
	g_free(*dest);
	// Metadata can come from web pages. Bound layout and art URI input.
	gsize len=strlen(value);
	*dest=len<=8192?g_strdup(value):g_utf8_make_valid(value,8192);
}

struct position_query {guint id,serial;};
static void position_done(GObject *object,GAsyncResult *result,gpointer data) {
	g_autofree struct position_query *query=data;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(object),result,NULL);
	struct media_source *s=media_bus_find(query->id);
	if(!s || s->position_request!=query->serial || !reply)return;
	g_autoptr(GVariant) value=NULL;
	g_variant_get(reply,"(v)",&value);
	if(!g_variant_is_of_type(value,G_VARIANT_TYPE_INT64))return;
	s->position=g_variant_get_int64(value);s->sampled=g_get_monotonic_time();
	media_player_changed();
}

static void request_position(struct media_source *s) {
	if(!s->available || !s->length || !s->owner)return;
	struct position_query *query=g_new(struct position_query,1);
	*query=(struct position_query){s->id,++s->position_request};
	g_dbus_connection_call(bus,s->owner,MPRIS_PATH,PROPERTIES,"Get",
		g_variant_new("(ss)",PLAYER_IFACE,"Position"),G_VARIANT_TYPE("(v)"),
		G_DBUS_CALL_FLAGS_NO_AUTO_START,1000,session,position_done,query);
}

static void read_player(struct media_source *s) {
	g_autoptr(GVariant) status=g_dbus_proxy_get_cached_property(s->proxy,"PlaybackStatus");
	g_autoptr(GVariant) meta=g_dbus_proxy_get_cached_property(s->proxy,"Metadata");
	g_autoptr(GVariant) rate=g_dbus_proxy_get_cached_property(s->proxy,"Rate");
	const char *str=status && g_variant_is_of_type(status,G_VARIANT_TYPE_STRING)?g_variant_get_string(status,NULL):"";
	gint64 pos=media_bus_position(s);
	s->playing=g_str_equal(str,"Playing");s->paused=g_str_equal(str,"Paused");
	s->rate=rate && g_variant_is_of_type(rate,G_VARIANT_TYPE_DOUBLE)?g_variant_get_double(rate):1.;
	if(!isfinite(s->rate))s->rate=1.;
	const char *title=NULL,*album=NULL,*art=NULL,*track=NULL;
	g_auto(GStrv) artists=NULL;
	gint64 length=0;
	if(meta && g_variant_is_of_type(meta,G_VARIANT_TYPE_VARDICT)) {
		g_variant_lookup(meta,"xesam:title","&s",&title);
		g_variant_lookup(meta,"xesam:album","&s",&album);
		g_variant_lookup(meta,"xesam:artist","^as",&artists);
		g_variant_lookup(meta,"mpris:artUrl","&s",&art);
		g_variant_lookup(meta,"mpris:trackid","&o",&track);
		g_variant_lookup(meta,"mpris:length","x",&length);
	}
	if(track && g_str_equal(track,NO_TRACK))track=NULL;
	gboolean changed=g_strcmp0(s->track,track?track:"")!=0 || g_strcmp0(s->title,title?title:"")!=0;
	if(changed)s->position_request++;
	copy_text(&s->track,track);copy_text(&s->title,title);copy_text(&s->art,art);
	g_autofree char *artist=artists?g_strjoinv(", ",artists):NULL;
	copy_text(&s->artist,artist && *artist?artist:album);
	s->length=MAX(0,length);
	s->position=changed?0:pos;s->sampled=g_get_monotonic_time();
	s->available=s->playing || (s->paused && (track || (title && *title))) || (track && title && *title);
	gboolean control=flag(s->proxy,"CanControl");
	s->play=control && flag(s->proxy,"CanPlay");
	s->pause=control && flag(s->proxy,"CanPause");
	s->previous=control && flag(s->proxy,"CanGoPrevious");
	s->next=control && flag(s->proxy,"CanGoNext");
	s->seek=control && s->length>0 && track && *s->track && g_variant_is_object_path(s->track) && flag(s->proxy,"CanSeek");
	request_position(s);
	media_player_changed();
}

static void properties_changed(GDBusProxy *proxy,GVariant *changed,const char *const *invalid,gpointer data) {
	(void)proxy;(void)changed;(void)invalid;
	read_player(data);
}

static void player_signal(GDBusProxy *proxy,const char *sender,const char *name,GVariant *args,gpointer data) {
	(void)proxy;(void)sender;
	if(!g_str_equal(name,"Seeked") || !g_variant_is_of_type(args,G_VARIANT_TYPE("(x)")))return;
	struct media_source *s=data;
	s->position_request++;
	g_variant_get(args,"(x)",&s->position);s->sampled=g_get_monotonic_time();
	media_player_changed();
}

static void identity_done(GObject *object,GAsyncResult *result,gpointer data) {
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(object),result,NULL);
	struct media_source *s=media_bus_find(GPOINTER_TO_UINT(data));
	if(!s || !reply)return;
	g_autoptr(GVariant) identity=NULL;
	g_variant_get(reply,"(v)",&identity);
	if(!g_variant_is_of_type(identity,G_VARIANT_TYPE_STRING))return;
	const char *text=g_variant_get_string(identity,NULL);
	if(*text)copy_text(&s->label,text);
	media_player_changed();
}

static void credentials_done(GObject *object,GAsyncResult *result,gpointer data) {
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(object),result,NULL);
	struct media_source *s=media_bus_find(GPOINTER_TO_UINT(data));
	if(!s)return;
	s->identified=TRUE;
	if(reply) {
		g_autoptr(GVariant) credentials=g_variant_get_child_value(reply,0);
		guint32 uid,pid;
		if(g_variant_lookup(credentials,"UnixUserID","u",&uid) && uid==getuid() &&
			g_variant_lookup(credentials,"ProcessID","u",&pid) && pid<=G_MAXINT)s->pid=(gint)pid;
	}
	media_player_changed();
}

static void player_ready(GObject *object,GAsyncResult *result,gpointer data) {
	(void)object;
	g_autoptr(GDBusProxy) proxy=g_dbus_proxy_new_finish(result,NULL);
	struct media_source *s=media_bus_find(GPOINTER_TO_UINT(data));
	if(!s || !proxy)return;
	s->owner=g_dbus_proxy_get_name_owner(proxy);
	if(!s->owner)return;
	s->proxy=g_steal_pointer(&proxy);
	g_signal_connect(s->proxy,"g-properties-changed",G_CALLBACK(properties_changed),s);
	g_signal_connect(s->proxy,"g-signal",G_CALLBACK(player_signal),s);
	g_dbus_connection_call(bus,s->owner,MPRIS_PATH,PROPERTIES,"Get",
		g_variant_new("(ss)",MPRIS_NAME,"Identity"),G_VARIANT_TYPE("(v)"),
		G_DBUS_CALL_FLAGS_NO_AUTO_START,1000,session,identity_done,data);
	g_dbus_connection_call(bus,DBUS_NAME,DBUS_PATH,DBUS_NAME,"GetConnectionCredentials",
		g_variant_new("(s)",s->owner),G_VARIANT_TYPE("(a{sv})"),
		G_DBUS_CALL_FLAGS_NONE,1000,session,credentials_done,data);
	read_player(s);
}

static gint compare_sources(gconstpointer a,gconstpointer b) {
	const struct media_source *const *left=a,*const *right=b;
	return g_strcmp0((*left)->name,(*right)->name);
}

static void add_source(const char *name) {
	if(!sources || !g_str_has_prefix(name,MPRIS_NAME ".") || index_for_name(name)>=0)return;
	struct media_source *s=g_new0(struct media_source,1);
	s->id=++next_id;s->name=g_strdup(name);s->label=g_strdup(name+sizeof MPRIS_NAME);
	g_ptr_array_add(sources,s);
	g_ptr_array_sort(sources,compare_sources);
	g_dbus_proxy_new(bus,G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START|G_DBUS_PROXY_FLAGS_GET_INVALIDATED_PROPERTIES,
		NULL,name,MPRIS_PATH,PLAYER_IFACE,session,player_ready,GUINT_TO_POINTER(s->id));
}

static void owner_changed(GDBusConnection *connection,const char *sender,const char *path,const char *iface,
	const char *signal,GVariant *args,gpointer data) {
	(void)connection;(void)sender;(void)path;(void)iface;(void)signal;(void)data;
	const char *name,*old_owner,*new_owner;
	g_variant_get(args,"(&s&s&s)",&name,&old_owner,&new_owner);
	if(!g_str_has_prefix(name,MPRIS_NAME "."))return;
	gint index=index_for_name(name);
	if(index>=0 && *old_owner)g_ptr_array_remove_index(sources,(guint)index);
	if(*new_owner)add_source(name);
	if(index>=0 && *old_owner)media_player_changed();
}

static void initial_names(GObject *object,GAsyncResult *result,gpointer data) {
	(void)data;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(object),result,NULL);
	if(!reply || G_DBUS_CONNECTION(object)!=bus)return;
	g_auto(GStrv) names=NULL;
	g_variant_get(reply,"(^as)",&names);
	for(guint i=0;names[i];i++)add_source(names[i]);
}

static void bus_closed(GDBusConnection *connection,gboolean vanished,GError *error,gpointer data) {
	(void)vanished;(void)error;(void)data;
	if(connection==bus)media_bus_disconnect();
}

static void connect_done(GObject *object,GAsyncResult *result,gpointer data) {
	(void)object;
	g_autoptr(GCancellable) expected=data;
	g_autoptr(GDBusConnection) connection=g_dbus_connection_new_for_address_finish(result,NULL);
	if(!connection || expected!=session)return;
	bus=g_steal_pointer(&connection);
	g_dbus_connection_set_exit_on_close(bus,FALSE);
	g_signal_connect(bus,"closed",G_CALLBACK(bus_closed),NULL);
	sources=g_ptr_array_new_with_free_func(source_free);
	name_signal=g_dbus_connection_signal_subscribe(bus,DBUS_NAME,DBUS_NAME,"NameOwnerChanged",DBUS_PATH,
		MPRIS_NAME,G_DBUS_SIGNAL_FLAGS_MATCH_ARG0_NAMESPACE,owner_changed,NULL,NULL);
	g_dbus_connection_call(bus,DBUS_NAME,DBUS_PATH,DBUS_NAME,"ListNames",NULL,G_VARIANT_TYPE("(as)"),
		G_DBUS_CALL_FLAGS_NONE,1000,session,initial_names,NULL);
}

void media_bus_connect(const char *address) {
	if(!address || !*address || session)return;
	session=g_cancellable_new();
	g_dbus_connection_new_for_address(address,G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT|
		G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,NULL,session,connect_done,g_object_ref(session));
}

void media_bus_disconnect(void) {
	if(!session)return;
	g_cancellable_cancel(session);
	if(bus && name_signal)g_dbus_connection_signal_unsubscribe(bus,name_signal);
	name_signal=0;
	g_clear_pointer(&sources,g_ptr_array_unref);
	g_clear_object(&bus);g_clear_object(&session);
	media_player_changed();
}

static void command_done(GObject *object,GAsyncResult *result,gpointer data) {
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(object),result,NULL);
	struct media_source *s=media_bus_find(GPOINTER_TO_UINT(data));
	if(!s)return;
	if(!reply)media_player_error(s->id);
	else request_position(s);
}

void media_bus_command(guint id,enum media_command command,const char *track,gint64 position) {
	struct media_source *s=media_bus_find(id);
	if(!bus || !s || !s->available || !s->owner)return;
	const char *method=NULL;
	GVariant *args=NULL;
	switch(command) {
	case MEDIA_PLAY: if(s->play)method="Play";break;
	case MEDIA_PAUSE: if(s->pause)method="Pause";break;
	case MEDIA_PREVIOUS: if(s->previous)method="Previous";break;
	case MEDIA_NEXT: if(s->next)method="Next";break;
	case MEDIA_SEEK:
		if(s->seek && g_strcmp0(track,s->track)==0) {
			method="SetPosition";
			args=g_variant_new("(ox)",s->track,CLAMP(position,0,s->length));
		}
		break;
	}
	if(method)g_dbus_connection_call(bus,s->owner,MPRIS_PATH,PLAYER_IFACE,method,args,G_VARIANT_TYPE_UNIT,
		G_DBUS_CALL_FLAGS_NO_AUTO_START,1500,session,command_done,GUINT_TO_POINTER(id));
}
