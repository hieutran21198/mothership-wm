//go:build linux && cgo && panel

#define _GNU_SOURCE
#include "window-media.h"
#include "generated-map-pointer.h"
#include "map-pointer.h"
#include "media-bus.h"
#include "media-player.h"
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gtk/gtk.h>
#include <math.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

extern uint64_t panelMediaWindow(int);
extern void panelFocusedWindow(uint64_t);
extern void panelWindowMediaArtwork(char *,unsigned int);
extern void panelWindowMediaVolume(uint64_t,int);

enum { DECK_ART=64, LEVEL_INTERVAL_US=33000 };

// One window's deck as last sent to the WM.
struct deck {
	uint64_t window;
	guint source,art_generation;
	uint32_t state,caps,position,length;
	gint64 sent_at;
	char *title,*artist,*art;
};

static GPtrArray *decks;
static uint64_t focus_window;
static gboolean focus_deck;
static guint art_counter;
// Spectrum smoothing for the metered source.
static guint level_source;
static double level_shown[MEDIA_BANDS],bass_shown,kick_shown;
static gint64 level_time,level_sent;
static gboolean level_still;

static void deck_free(gpointer data) {
	struct deck *d=data;
	g_free(d->title);g_free(d->artist);g_free(d->art);g_free(d);
}

static struct deck *find_window(GPtrArray *list,uint64_t window) {
	for(guint i=0;list && i<list->len;i++) {
		struct deck *d=g_ptr_array_index(list,i);
		if(d->window==window)return d;
	}
	return NULL;
}

static struct deck *find_source(guint source) {
	for(guint i=0;source && decks && i<decks->len;i++) {
		struct deck *d=g_ptr_array_index(decks,i);
		if(d->source==source)return d;
	}
	return NULL;
}

static uint32_t deck_state(const struct media_source *s) {
	// A paused track keeps its deck, so pause and play never resize the app.
	if(s->playing)return MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_PLAYING;
	if(s->paused)return MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_PAUSED;
	return MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_NONE;
}

static uint32_t deck_caps(const struct media_source *s) {
	uint32_t caps=0;
	if(s->playing?s->pause:s->play)caps|=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_CAPS_TOGGLE;
	if(s->previous)caps|=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_CAPS_PREVIOUS;
	if(s->next)caps|=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_CAPS_NEXT;
	if(s->seek)caps|=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_CAPS_SEEK;
	// The wheel needs the audio stream's process to find the volume.
	if(media_bus_audio_pid(s)>1)caps|=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_CAPS_VOLUME;
	return caps;
}

static uint32_t to_ms(gint64 us) {return (uint32_t)CLAMP(us/1000,0,(gint64)UINT32_MAX);}

// Where the WM thinks the deck is now.
static gint64 expected_ms(const struct deck *d,gint64 now) {
	gint64 p=d->position;
	if(d->state==MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_PLAYING)p+=(now-d->sent_at)/1000;
	return d->length?MIN(p,(gint64)d->length):p;
}

static void send_deck(struct deck *d,gint64 now) {
	d->sent_at=now;
	map_pointer_set_window_media(d->window,d->state,d->caps,d->title,d->artist,d->position,d->length);
}

static void send_none(uint64_t window) {
	map_pointer_set_window_media(window,MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_NONE,0,"","",0,0);
}

void window_media_sync(void) {
	if(!map_pointer_media_available())return;
	if(!decks)decks=g_ptr_array_new_with_free_func(deck_free);
	GPtrArray *sources=media_bus_sources();
	g_autoptr(GPtrArray) next=g_ptr_array_new_with_free_func(deck_free);
	for(guint i=0;sources && i<sources->len;i++) {
		struct media_source *s=g_ptr_array_index(sources,i);
		const uint32_t state=deck_state(s);
		if(!s->available || !s->identified || s->pid<=1 ||
			state==MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_NONE)continue;
		const uint64_t window=panelMediaWindow(s->pid);
		if(!window)continue;
		// Two players in one window: the playing one keeps the deck.
		struct deck *same=find_window(next,window);
		if(same && (same->state==MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_PLAYING ||
			state!=MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_STATE_PLAYING))continue;
		if(same)g_ptr_array_remove(next,same);
		struct deck *d=g_new0(struct deck,1);
		*d=(struct deck){.window=window,.source=s->id,.state=state,.caps=deck_caps(s),
			.position=to_ms(media_bus_position(s)),.length=to_ms(s->length),
			.title=g_strdup(*s->title?s->title:s->label),.artist=g_strdup(s->artist),
			.art=g_strdup(s->art && *s->art?s->art:NULL)};
		g_ptr_array_add(next,d);
	}
	const gint64 now=g_get_monotonic_time();
	for(guint i=0;i<decks->len;i++) {
		struct deck *old=g_ptr_array_index(decks,i);
		if(!find_window(next,old->window))send_none(old->window);
	}
	for(guint i=0;i<next->len;i++) {
		struct deck *d=g_ptr_array_index(next,i);
		struct deck *old=find_window(decks,d->window);
		const gboolean same_source=old && old->source==d->source;
		// Resend on any change, or when the player's position jumps (a seek).
		const gboolean changed=!same_source || old->state!=d->state || old->caps!=d->caps ||
			old->length!=d->length || g_strcmp0(old->title,d->title)!=0 ||
			g_strcmp0(old->artist,d->artist)!=0 || ABS(expected_ms(old,now)-(gint64)d->position)>1500;
		if(changed)send_deck(d,now);
		else {d->position=old->position;d->sent_at=old->sent_at;}
		if(same_source && g_strcmp0(old->art,d->art)==0)d->art_generation=old->art_generation;
		else {
			if(old && old->art)map_pointer_set_window_media_art(d->window,-1,0,0);
			if(d->art) {
				d->art_generation=++art_counter;
				panelWindowMediaArtwork(d->art,d->art_generation);
			}
		}
	}
	g_ptr_array_unref(decks);
	decks=g_steal_pointer(&next);
	if(level_source && !find_source(level_source))level_source=0;
}

void window_media_focus(uint64_t id,gboolean deck) {
	panelFocusedWindow(id);
	const gboolean changed=focus_window!=id || focus_deck!=deck;
	focus_window=id;focus_deck=deck;
	if(!changed)return;
	media_player_deck_focus(deck);
	// Focus order can move a multi-window app's deck; the Panel also meters
	// the focused deck's source.
	media_player_changed();
}

guint window_media_focused_source(void) {
	if(!focus_deck)return 0;
	struct deck *d=find_window(decks,focus_window);
	return d?d->source:0;
}

gboolean window_media_shows(guint source) {return find_source(source)!=NULL;}

void window_media_action(uint64_t id,uint32_t action,uint32_t position_ms) {
	// A keyboard media key with no deck in focus: the selected player.
	if(!id) {
		media_player_transport(action==MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_ACTION_TOGGLE?"toggle":
			action==MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_ACTION_PREVIOUS?"previous":
			action==MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_ACTION_NEXT?"next":"");
		return;
	}
	struct deck *d=find_window(decks,id);
	struct media_source *s=d?media_bus_find(d->source):NULL;
	if(!s)return;
	switch(action) {
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_ACTION_TOGGLE:
		media_bus_command(s->id,s->playing?MEDIA_PAUSE:MEDIA_PLAY,NULL,0);break;
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_ACTION_PREVIOUS:
		media_bus_command(s->id,MEDIA_PREVIOUS,NULL,0);break;
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_ACTION_NEXT:
		media_bus_command(s->id,MEDIA_NEXT,NULL,0);break;
	case MOTHERSHIP_MAP_POINTER_V1_WINDOW_MEDIA_ACTION_SEEK:
		// The WM shows the target at once; record it so the next sync only
		// resends when the player lands elsewhere.
		d->position=position_ms;d->sent_at=g_get_monotonic_time();
		media_bus_command(s->id,MEDIA_SEEK,s->track,(gint64)position_ms*1000);break;
	}
}

void window_media_volume(uint64_t id,int32_t steps) {
	if(!steps || !find_window(decks,id))return;
	panelWindowMediaVolume(id,CLAMP(steps,-20,20));
}

void window_media_volume_result(uint64_t id,int percent,gboolean muted) {
	if(percent<0 || !find_window(decks,id))return;
	map_pointer_set_window_media_volume(id,(uint32_t)percent,muted);
}

static void art_size(GdkPixbufLoader *loader,int w,int h,gpointer data) {
	(void)data;
	if(w<=0 || h<=0 || w>4096 || h>4096)gdk_pixbuf_loader_set_size(loader,1,1);
	else gdk_pixbuf_loader_set_size(loader,MAX(1,w*DECK_ART/MAX(w,h)),MAX(1,h*DECK_ART/MAX(w,h)));
}

void window_media_art(guint generation,const guint8 *bytes,gsize length) {
	struct deck *d=NULL;
	for(guint i=0;decks && i<decks->len;i++) {
		struct deck *e=g_ptr_array_index(decks,i);
		if(e->art_generation==generation)d=e;
	}
	if(!d || !bytes || !length)return;
	g_autoptr(GdkPixbufLoader) loader=gdk_pixbuf_loader_new();
	g_signal_connect(loader,"size-prepared",G_CALLBACK(art_size),NULL);
	const gboolean wrote=gdk_pixbuf_loader_write(loader,bytes,length,NULL);
	if(!gdk_pixbuf_loader_close(loader,NULL) || !wrote)return;
	GdkPixbuf *pixbuf=gdk_pixbuf_loader_get_pixbuf(loader);
	if(!pixbuf)return;
	const int w=gdk_pixbuf_get_width(pixbuf),h=gdk_pixbuf_get_height(pixbuf);
	if(w<2 || h<2 || w>128 || h>128)return;
	const int channels=gdk_pixbuf_get_n_channels(pixbuf),step=gdk_pixbuf_get_rowstride(pixbuf);
	const size_t size=(size_t)w*h*4;
	int fd=memfd_create("mothership-deck-art",MFD_CLOEXEC);
	if(fd<0)return;
	guint32 *pixels=ftruncate(fd,(off_t)size)==0?mmap(NULL,size,PROT_WRITE,MAP_SHARED,fd,0):MAP_FAILED;
	if(pixels==MAP_FAILED) {close(fd);return;}
	const guchar *source=gdk_pixbuf_read_pixels(pixbuf);
	for(int y=0;y<h;y++) {
		const guchar *p=source+y*step;
		for(int x=0;x<w;x++,p+=channels) {
			const guint32 a=channels==4?p[3]:255;
			pixels[y*w+x]=a<<24 | ((p[0]*a+127)/255)<<16 | ((p[1]*a+127)/255)<<8 | (p[2]*a+127)/255;
		}
	}
	munmap(pixels,size);
	map_pointer_set_window_media_art(d->window,fd,(uint32_t)w,(uint32_t)h);
	close(fd);
}

static gboolean reduced_motion(void) {
	gboolean animations=TRUE;
	GtkSettings *settings=gtk_settings_get_default();
	if(settings)g_object_get(settings,"gtk-enable-animations",&animations,NULL);
	return !animations;
}

void window_media_levels(guint source,const double *levels) {
	struct deck *d=find_source(source);
	if(source!=level_source) {
		struct deck *old=find_source(level_source);
		if(old)map_pointer_set_window_media_levels(old->window,NULL,0);
		level_source=source;level_time=level_sent=0;level_still=FALSE;
		memset(level_shown,0,sizeof level_shown);bass_shown=kick_shown=0;
	}
	if(!d)return;
	if(!levels) {
		memset(level_shown,0,sizeof level_shown);bass_shown=kick_shown=0;level_still=FALSE;
		map_pointer_set_window_media_levels(d->window,NULL,0);
		return;
	}
	// Reduced motion shows one still frame.
	if(level_still)return;
	const gint64 now=g_get_monotonic_time();
	const double dt=level_time?CLAMP((now-level_time)/1e6,0.,.1):0.;
	level_time=now;
	// Bars rise at once and fall smoothly, as in the Panel tray.
	for(int i=0;i<MEDIA_BANDS;i++) {
		const double target=CLAMP(levels[i],0.,1.);
		level_shown[i]=target>=level_shown[i]?target:MAX(target,level_shown[i]-dt*2.6);
	}
	// The tray's bass rules: sub-bass rises at once and falls over about
	// 0.6 s; a kick lifts the low bars and fades in 0.35 s. Reduced motion
	// sends no glow.
	const gboolean still=reduced_motion();
	const double sub=still?0.:CLAMP(levels[MEDIA_SUB],0.,1.);
	bass_shown=sub>bass_shown?bass_shown+(sub-bass_shown)*MIN(1.,dt*30.):MAX(sub,bass_shown-dt/.6);
	kick_shown=still?0.:MAX(MAX(0.,kick_shown-dt/.35),CLAMP(levels[MEDIA_KICK],0.,1.));
	if(level_sent && now-level_sent<LEVEL_INTERVAL_US)return;
	level_sent=now;
	uint8_t bytes[MEDIA_BANDS+2];
	for(int i=0;i<MEDIA_BANDS;i++)bytes[i]=(uint8_t)lround(level_shown[i]*255.);
	bytes[MEDIA_BANDS]=(uint8_t)lround(bass_shown*255.);
	bytes[MEDIA_BANDS+1]=(uint8_t)lround(kick_shown*255.);
	map_pointer_set_window_media_levels(d->window,bytes,sizeof bytes);
	level_still=reduced_motion();
}

void window_media_connected(void) {
	// A new WM connection has no decks: forget what was sent and send again.
	if(decks)g_ptr_array_set_size(decks,0);
	level_source=0;
	media_player_changed();
}

void window_media_disconnected(void) {
	if(decks)g_ptr_array_set_size(decks,0);
	level_source=0;
	if(focus_deck)media_player_deck_focus(FALSE);
	focus_window=0;focus_deck=FALSE;
}
