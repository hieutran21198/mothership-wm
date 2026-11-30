//go:build linux && cgo && panel

#include "media-player.h"
#include "media-bus.h"
#include "analog-button.h"
#include "home-panel.h"
#include <math.h>
#include <string.h>

extern void panelMediaMonitor(int,unsigned int);
extern void panelMediaArtwork(char *,unsigned int);
extern int panelMediaProcessInNode(int,char *);

#define PLAYER_WIDTH 452
#define PLAYER_HEIGHT 315
#define PLAYER_MOTION_MS 165
#define PLAY_ICON "media-playback-start-symbolic"
#define PAUSE_ICON "media-playback-pause-symbolic"
// The tray fills the recessed display. Its row sits above a seek strip on
// the lower edge; the spectrum and the strip start where the labels start.
#define TRAY_HEIGHT NODE_TELEMETRY_SCREEN_HEIGHT
#define TRAY_ROW_HEIGHT 42
#define TRAY_SEEK_HEIGHT 12
#define TRAY_ART 36
#define TRAY_INSET 7
#define TRAY_END 10
#define TRAY_TEXT_X (TRAY_INSET+3+TRAY_ART+10)
#define TRAY_LABELS_MIN 170
#define TRAY_PLAY_MIN 104

struct transport {
	GtkWidget *play,*previous,*next,*seek,*seek_ink,*scope,*elapsed,*duration;
	guint seek_source,seek_commit;
	char *seek_track;
	gboolean tracking,updating,seek_dirty,tray;
};

static GtkWidget *pane,*glass,*body,*scroller,*hero,*cover,*metadata,*title,*artist,*state,*limited,*notice;
static GtkWidget *footer,*source_scroll,*source_list,*spectrum_clock;
static GtkWidget *compact,*compact_open,*compact_play,*compact_cover,*compact_label,*compact_title,*compact_artist,*progress;
static GtkWidget *wide,*wide_open,*wide_cover,*wide_title,*wide_artist;
static struct transport board_controls,wide_controls;
static void (*on_toggle)(void),(*on_changed)(void);
static gboolean showing,source_selected,alternate,animations=TRUE,frozen_sample;
static gboolean home_scope,home_source_selected;
static int strip_width;
static guint selected,media_count,monitor_generation,art_generation,clock_timer,close_timer,spectrum_tick;
static guint home_selected;
static gint monitor_pid;
static char *art_uri,*shown_track,*node_scope;
static cairo_surface_t *artwork;
static gint64 level_time,frame_time;
static double levels[MEDIA_BANDS],peaks[MEDIA_BANDS],sample_levels[MEDIA_BANDS];
static double bass_sample,bass_level,kick_glow;

static struct media_source *current(void) {return media_bus_find(selected);}
static gboolean source_in_scope(const struct media_source *s) {
	return s && s->available &&
		(home_scope || (node_scope && panelMediaProcessInNode(s->pid,node_scope)));
}
static gboolean wide_visible(void) {return wide && gtk_widget_get_mapped(wide);}

static void chamfer(cairo_t *cr,double x,double y,double w,double h,double cut) {
	cairo_move_to(cr,x+cut,y);cairo_line_to(cr,x+w-cut,y);cairo_line_to(cr,x+w,y+cut);
	cairo_line_to(cr,x+w,y+h-cut);cairo_line_to(cr,x+w-cut,y+h);cairo_line_to(cr,x+cut,y+h);
	cairo_line_to(cr,x,y+h-cut);cairo_line_to(cr,x,y+cut);cairo_close_path(cr);
}

static void paint_glass(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)data;
	if(w<25 || h<25)return;
	cairo_pattern_t *light=cairo_pattern_create_linear(0,0,w*.68,h);
	cairo_pattern_add_color_stop_rgb(light,0,.075,.145,.184);
	cairo_pattern_add_color_stop_rgb(light,.5,.052,.105,.139);
	cairo_pattern_add_color_stop_rgb(light,1,.039,.087,.117);
	chamfer(cr,.5,.5,w-1,h-1,12);
	cairo_set_source(cr,light);cairo_fill_preserve(cr);
	cairo_pattern_destroy(light);
	cairo_set_line_width(cr,1);
	cairo_set_source_rgb(cr,.286,.405,.444);cairo_stroke(cr);
}

static void draw_disc(cairo_t *cr,int w,int h,double radius) {
	cairo_set_line_width(cr,1.2);cairo_set_source_rgba(cr,.46,.68,.73,.77);
	cairo_arc(cr,w*.5,h*.5,radius,0,2*G_PI);cairo_stroke(cr);
	cairo_arc(cr,w*.5,h*.5,radius*.28,0,2*G_PI);cairo_fill(cr);
}

static void paint_art(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer hero_art) {
	(void)area;
	if(w<8 || h<8)return;
	if(!artwork) {draw_disc(cr,w,h,hero_art?MIN(w,h)*.24:MIN(w,h)*.31);return;}
	const double iw=cairo_image_surface_get_width(artwork),ih=cairo_image_surface_get_height(artwork);
	const double scale=MAX(w/iw,h/ih);
	if(!hero_art) {chamfer(cr,0,0,w,h,4);cairo_clip(cr);}
	else cairo_push_group(cr);
	cairo_save(cr);
	cairo_translate(cr,(w-iw*scale)*.5,(h-ih*scale)*.56);
	cairo_scale(cr,scale,scale);
	cairo_set_source_surface(cr,artwork,0,0);cairo_paint(cr);
	cairo_restore(cr);
	if(!hero_art)return;
	cairo_pattern_t *image=cairo_pop_group(cr);
	cairo_push_group(cr);
	cairo_pattern_t *vertical=cairo_pattern_create_linear(0,0,0,h);
	cairo_pattern_add_color_stop_rgba(vertical,0,0,0,0,0);
	cairo_pattern_add_color_stop_rgba(vertical,.13,0,0,0,1);
	cairo_pattern_add_color_stop_rgba(vertical,.81,0,0,0,1);
	cairo_pattern_add_color_stop_rgba(vertical,1,0,0,0,0);
	cairo_set_source(cr,image);cairo_mask(cr,vertical);
	cairo_pattern_destroy(vertical);cairo_pattern_destroy(image);
	image=cairo_pop_group(cr);
	cairo_pattern_t *horizontal=cairo_pattern_create_linear(0,0,w,0);
	cairo_pattern_add_color_stop_rgba(horizontal,0,0,0,0,0);
	cairo_pattern_add_color_stop_rgba(horizontal,.33,0,0,0,1);
	cairo_pattern_add_color_stop_rgba(horizontal,.87,0,0,0,1);
	cairo_pattern_add_color_stop_rgba(horizontal,1,0,0,0,0);
	cairo_set_source(cr,image);cairo_mask(cr,horizontal);
	cairo_pattern_destroy(horizontal);cairo_pattern_destroy(image);
}

static void redraw_art(void) {
	gtk_widget_queue_draw(cover);gtk_widget_queue_draw(compact_cover);gtk_widget_queue_draw(wide_cover);
}

static void image_size(GdkPixbufLoader *loader,int w,int h,gpointer data) {
	(void)data;
	if(w>4096 || h>4096 || (gint64)w*h>10000000)gdk_pixbuf_loader_set_size(loader,1,1);
	else if(MAX(w,h)>384)gdk_pixbuf_loader_set_size(loader,MAX(1,w*384/MAX(w,h)),MAX(1,h*384/MAX(w,h)));
}

static cairo_surface_t *art_surface(GdkPixbuf *pixbuf) {
	int w=gdk_pixbuf_get_width(pixbuf),h=gdk_pixbuf_get_height(pixbuf);
	int channels=gdk_pixbuf_get_n_channels(pixbuf),step=gdk_pixbuf_get_rowstride(pixbuf);
	cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w,h);
	if(cairo_surface_status(surface)!=CAIRO_STATUS_SUCCESS) {cairo_surface_destroy(surface);return NULL;}
	unsigned char *destination=cairo_image_surface_get_data(surface);
	int stride=cairo_image_surface_get_stride(surface);
	const guchar *source=gdk_pixbuf_read_pixels(pixbuf);
	for(int y=0;y<h;y++) {
		guint32 *row=(guint32 *)(destination+y*stride);
		const guchar *pixel=source+y*step;
		for(int x=0;x<w;x++,pixel+=channels) {
			guint32 a=channels==4?pixel[3]:255;
			row[x]=a<<24 | ((pixel[0]*a+127)/255)<<16 | ((pixel[1]*a+127)/255)<<8 | (pixel[2]*a+127)/255;
		}
	}
	cairo_surface_mark_dirty(surface);
	return surface;
}

void media_player_art(guint generation,const guint8 *bytes,gsize length) {
	if(generation!=art_generation)return;
	g_clear_pointer(&artwork,cairo_surface_destroy);
	if(bytes && length) {
		g_autoptr(GdkPixbufLoader) loader=gdk_pixbuf_loader_new();
		g_signal_connect(loader,"size-prepared",G_CALLBACK(image_size),NULL);
		gboolean wrote=gdk_pixbuf_loader_write(loader,bytes,length,NULL);
		if(gdk_pixbuf_loader_close(loader,NULL) && wrote) {
			GdkPixbuf *pixbuf=gdk_pixbuf_loader_get_pixbuf(loader);
			if(pixbuf && gdk_pixbuf_get_width(pixbuf)>1 && gdk_pixbuf_get_height(pixbuf)>1)artwork=art_surface(pixbuf);
		}
	}
	redraw_art();
}

static void set_art(const char *uri) {
	if(g_strcmp0(uri,art_uri)==0)return;
	g_free(art_uri);art_uri=g_strdup(uri);
	g_clear_pointer(&artwork,cairo_surface_destroy);redraw_art();
	panelMediaArtwork(art_uri,++art_generation);
}

static void paint_scope(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)data;
	if(w<10 || h<3)return;
	const int columns=MEDIA_BANDS*2-1;
	const double pitch=w/(double)columns,width=MAX(1,round(pitch*.5));
	cairo_pattern_t *ink=cairo_pattern_create_linear(0,h,0,0);
	cairo_pattern_add_color_stop_rgb(ink,0,.117,.275,.341);
	cairo_pattern_add_color_stop_rgb(ink,.36,.222,.500,.566);
	cairo_pattern_add_color_stop_rgb(ink,.73,.487,.814,.838);
	cairo_pattern_add_color_stop_rgb(ink,1,.718,.932,.918);
	for(int i=0;i<columns;i++) {
		double level=i%2?(levels[i/2]+levels[i/2+1])*.5:levels[i/2];
		double y=round((h-1)*level);
		if(y>0)cairo_rectangle(cr,round((i+.5)*pitch-width*.5),h-y,width,y);
	}
	cairo_set_source(cr,ink);cairo_fill(cr);cairo_pattern_destroy(ink);
	for(int i=0;i<MEDIA_BANDS;i++)
		if(peaks[i]-levels[i]>.075)
			cairo_rectangle(cr,round((2*i+.5)*pitch-width*.5),round(h-peaks[i]*(h-1)),width,1);
	cairo_set_source_rgb(cr,.655,.9,.913);cairo_fill(cr);
}

static void fill_bars(cairo_t *cr,cairo_path_t *bars,double left,double right,double base,double top,double alpha,double fade) {
	cairo_save(cr);
	cairo_rectangle(cr,left,0,right-left,base+1);cairo_clip(cr);
	cairo_new_path(cr);cairo_append_path(cr,bars);
	cairo_pattern_t *ink=cairo_pattern_create_linear(0,base,0,top);
	cairo_pattern_add_color_stop_rgba(ink,0,.561,.875,.89,alpha);
	cairo_pattern_add_color_stop_rgba(ink,1,.561,.875,.89,alpha*fade);
	cairo_set_source(cr,ink);cairo_fill(cr);cairo_pattern_destroy(ink);
	cairo_restore(cr);
}

// The full tray shows the spectrum faintly behind its glass. Bars before the
// playhead are brighter. Sub-bass lights the floor, and a kick briefly lifts
// the whole spectrum with the low bands highest.
static void paint_backdrop(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)data;
	const double left=TRAY_TEXT_X,right=w-TRAY_END,base=h-TRAY_SEEK_HEIGHT+3,room=30;
	if(right-left<40 || h<TRAY_HEIGHT-4)return;
	if(bass_level>.01) {
		cairo_pattern_t *floor=cairo_pattern_create_linear(0,h,0,h-24);
		cairo_pattern_add_color_stop_rgba(floor,0,.561,.875,.89,.05+.17*bass_level);
		cairo_pattern_add_color_stop_rgba(floor,1,.561,.875,.89,0);
		cairo_pattern_t *ends=cairo_pattern_create_linear(left,0,right,0);
		cairo_pattern_add_color_stop_rgba(ends,0,0,0,0,0);
		cairo_pattern_add_color_stop_rgba(ends,.12,0,0,0,1);
		cairo_pattern_add_color_stop_rgba(ends,.88,0,0,0,1);
		cairo_pattern_add_color_stop_rgba(ends,1,0,0,0,0);
		cairo_set_source(cr,floor);cairo_mask(cr,ends);
		cairo_pattern_destroy(ends);cairo_pattern_destroy(floor);
	}
	const int columns=MAX(16,(int)((right-left)/14));
	const double pitch=(right-left)/columns,bar=MAX(2.,round(pitch*.5));
	gboolean any=FALSE;
	cairo_new_path(cr);
	for(int c=0;c<columns;c++) {
		const double band=c*(MEDIA_BANDS-1.)/(columns-1.),low=1.-band/(MEDIA_BANDS-1.);
		const int i=MIN(MEDIA_BANDS-2,(int)band);
		const double f=band-i;
		const double level=MIN(1.,levels[i]*(1.-f)+levels[i+1]*f+kick_glow*.4*low*low);
		const double height=round(level*room);
		if(height<1)continue;
		cairo_rectangle(cr,round(left+c*pitch+(pitch-bar)*.5),base-height,bar,height);
		any=TRUE;
	}
	if(!any)return;
	cairo_path_t *bars=cairo_copy_path(cr);
	cairo_new_path(cr);
	struct media_source *s=current();
	const double fraction=s && s->length?CLAMP(media_bus_position(s)/(double)s->length,0.,1.):0.;
	const double split=round(left+3+(right-left-7)*fraction),boost=1.+.8*kick_glow;
	fill_bars(cr,bars,split,w,base,base-room,MIN(.3,.11*boost),.05);
	fill_bars(cr,bars,0,split,base,base-room,MIN(.5,.24*boost),.1);
	cairo_path_destroy(bars);
}

static void redraw_scopes(void) {
	if(showing)gtk_widget_queue_draw(board_controls.scope);
	if(wide_visible())gtk_widget_queue_draw(wide_controls.scope);
}

static void clear_levels(void) {
	if(spectrum_tick)gtk_widget_remove_tick_callback(spectrum_clock,spectrum_tick);
	spectrum_tick=0;frame_time=0;level_time=0;
	memset(levels,0,sizeof levels);memset(peaks,0,sizeof peaks);memset(sample_levels,0,sizeof sample_levels);
	bass_sample=bass_level=kick_glow=0;
	redraw_scopes();
}

static gboolean spectrum_step(GtkWidget *widget,GdkFrameClock *clock,gpointer data) {
	(void)widget;(void)data;
	const gint64 now=gdk_frame_clock_get_frame_time(clock);
	const double dt=frame_time?CLAMP((now-frame_time)/1000000.,0.,.10):1./60.;
	frame_time=now;
	const gboolean live=monitor_pid && now-level_time<180000;
	gboolean moving=FALSE,changed=FALSE;
	for(int i=0;i<MEDIA_BANDS;i++) {
		const double target=live?sample_levels[i]:0.;
		const double old=levels[i],peak=peaks[i];
		levels[i]=target>old?MIN(target,old+(target-old)*dt*48.+.003):MAX(target,old-dt*2.6);
		peaks[i]=MAX(levels[i],peak-dt*.86);
		changed|=levels[i]!=old || peak!=peaks[i];
		moving|=peaks[i]>0.;
	}
	// Sub-bass rises at once and falls over about 0.6 s; a kick fades in 0.35 s.
	const double sub=live?bass_sample:0.,old_bass=bass_level,old_kick=kick_glow;
	bass_level=sub>bass_level?bass_level+(sub-bass_level)*MIN(1.,dt*30.):MAX(sub,bass_level-dt/.6);
	kick_glow=MAX(0.,kick_glow-dt/.35);
	changed|=bass_level!=old_bass || kick_glow!=old_kick;
	moving|=bass_level>0. || kick_glow>0.;
	if(changed)redraw_scopes();
	if(live || moving)return G_SOURCE_CONTINUE;
	spectrum_tick=0;frame_time=0;
	return G_SOURCE_REMOVE;
}

static void start_spectrum(void) {
	if(!spectrum_tick)spectrum_tick=gtk_widget_add_tick_callback(spectrum_clock,spectrum_step,NULL,NULL);
}

static void refresh_monitor(gboolean changed_source) {
	struct media_source *s=current();
	gboolean visible=showing || wide_visible();
	if(changed_source || !visible || !s || !s->playing)frozen_sample=FALSE;
	gint pid=visible && s && s->playing && !frozen_sample?media_bus_audio_pid(s):0;
	if(changed_source || pid!=monitor_pid) {
		monitor_pid=pid;
		panelMediaMonitor(pid,++monitor_generation);
	}
	if(changed_source || !visible || (!animations && !frozen_sample) || (s && s->playing && !pid && !frozen_sample))clear_levels();
	else if(!pid && level_time && animations)start_spectrum();
}

void media_player_levels(guint generation,const double *sample) {
	if(generation!=monitor_generation || !monitor_pid || (!showing && !wide_visible()))return;
	if(!sample) {clear_levels();return;}
	level_time=g_get_monotonic_time();
	for(int i=0;i<MEDIA_BANDS;i++)sample_levels[i]=CLAMP(sample[i],0.,1.);
	bass_sample=CLAMP(sample[MEDIA_SUB],0.,1.);
	if(animations) {
		kick_glow=MAX(kick_glow,CLAMP(sample[MEDIA_KICK],0.,1.));
		start_spectrum();return;
	}
	// Reduced motion uses one still frame for the current source.
	memcpy(levels,sample_levels,sizeof levels);memcpy(peaks,levels,sizeof peaks);
	bass_level=bass_sample;kick_glow=0;
	redraw_scopes();frozen_sample=TRUE;monitor_pid=0;
	panelMediaMonitor(0,++monitor_generation);
}

static const char *source_title(struct media_source *s) {return *s->title?s->title:"Now Playing";}
static void update_toggle(GtkWidget *button,struct media_source *s) {
	gtk_widget_set_sensitive(button,s && (s->playing?s->pause:s->play));
	const char *icon=s && s->playing?PAUSE_ICON:PLAY_ICON;
	GtkWidget *primary=g_object_get_data(G_OBJECT(button),"media-primary-icon");
	if(primary)gtk_image_set_from_icon_name(GTK_IMAGE(primary),icon);
	else analog_button_icon(button,icon);
	gtk_accessible_update_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_LABEL,s && s->playing?"Pause":"Play",-1);
}

static gboolean transport_command(enum media_command command) {
	struct media_source *s=current();
	if(!source_in_scope(s)) return FALSE;
	switch(command) {
	case MEDIA_PLAY: if(!s->play) return FALSE; break;
	case MEDIA_PAUSE: if(!s->pause) return FALSE; break;
	case MEDIA_PREVIOUS: if(!s->previous) return FALSE; break;
	case MEDIA_NEXT: if(!s->next) return FALSE; break;
	default: return FALSE;
	}
	media_bus_command(s->id,command,NULL,0);
	return TRUE;
}

static void run_command(GtkButton *button,gpointer data) {
	(void)button;
	transport_command(GPOINTER_TO_INT(data));
}

gboolean media_player_transport(const char *action) {
	if(strcmp(action,"play")==0) return transport_command(MEDIA_PLAY);
	if(strcmp(action,"pause")==0) return transport_command(MEDIA_PAUSE);
	if(strcmp(action,"previous")==0) return transport_command(MEDIA_PREVIOUS);
	if(strcmp(action,"next")==0) return transport_command(MEDIA_NEXT);
	if(strcmp(action,"toggle")==0) {
		const struct media_source *s=current();
		return s && transport_command(s->playing?MEDIA_PAUSE:MEDIA_PLAY);
	}
	return FALSE;
}

static void toggle_play(GtkButton *button,gpointer data) {
	(void)button;(void)data;
	media_player_transport("toggle");
}

static void time_label(GtkWidget *label,gint64 position) {
	if(!label)return;
	gint64 seconds=MAX(0,position)/G_USEC_PER_SEC;
	char text[32];
	g_snprintf(text,sizeof text,"%" G_GINT64_FORMAT ":%02d",seconds/60,(int)(seconds%60));
	gtk_label_set_text(GTK_LABEL(label),text);
}

static void update_position(struct transport *t,struct media_source *s,gint64 position) {
	if(t->tracking || t->seek_commit)return;
	t->updating=TRUE;
	gtk_range_set_range(GTK_RANGE(t->seek),0.,MAX(1.,s->length/1000000.));
	gtk_range_set_value(GTK_RANGE(t->seek),position/1000000.);
	t->updating=FALSE;
	time_label(t->elapsed,position);
}

static gboolean clock_step(gpointer data) {
	(void)data;
	struct media_source *s=current();
	if(!s || (!gtk_widget_get_mapped(compact) && !wide_visible() && !showing))goto stop;
	const gint64 position=media_bus_position(s);
	if(showing)update_position(&board_controls,s,position);
	if(wide_visible())update_position(&wide_controls,s,position);
	if(s->length)gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(progress),position/(double)s->length);
	if(s->playing && s->length)return G_SOURCE_CONTINUE;
stop:
	clock_timer=0;
	return G_SOURCE_REMOVE;
}

static void refresh_clock(void) {
	g_clear_handle_id(&clock_timer,g_source_remove);
	if(clock_step(NULL))clock_timer=g_timeout_add_seconds(1,clock_step,NULL);
}

static void forget_seek(struct transport *t) {
	g_clear_handle_id(&t->seek_commit,g_source_remove);
	g_clear_pointer(&t->seek_track,g_free);
	t->seek_source=0;t->seek_dirty=FALSE;
}

static void start_seek(struct transport *t) {
	struct media_source *s=current();
	forget_seek(t);
	if(s && s->seek) {t->seek_source=s->id;t->seek_track=g_strdup(s->track);}
}

static gboolean commit_seek(gpointer data) {
	struct transport *t=data;
	t->seek_commit=0;
	if(t->seek_source==selected && t->seek_dirty && source_in_scope(current()))media_bus_command(t->seek_source,MEDIA_SEEK,t->seek_track,
		(gint64)llround(gtk_range_get_value(GTK_RANGE(t->seek))*1000000.));
	forget_seek(t);
	return G_SOURCE_REMOVE;
}

static void seek_moved(GtkRange *range,gpointer data) {
	struct transport *t=data;
	gtk_widget_queue_draw(t->seek_ink);
	if(t->updating)return;
	if(!t->tracking && !t->seek_commit)start_seek(t);
	t->seek_dirty=TRUE;
	time_label(t->elapsed,(gint64)(gtk_range_get_value(range)*1000000.));
	if(!t->tracking) {
		g_clear_handle_id(&t->seek_commit,g_source_remove);
		t->seek_commit=g_timeout_add(120,commit_seek,t);
	}
}

static gboolean seek_event(GtkEventControllerLegacy *controller,GdkEvent *event,gpointer data) {
	(void)controller;
	struct transport *t=data;
	const GdkEventType type=gdk_event_get_event_type(event);
	if(type==GDK_BUTTON_PRESS && gdk_button_event_get_button(event)==GDK_BUTTON_PRIMARY) {
		start_seek(t);t->tracking=TRUE;
	} else if(type==GDK_BUTTON_RELEASE && t->tracking) {
		t->tracking=FALSE;
		if(t->seek_dirty)t->seek_commit=g_timeout_add(120,commit_seek,t);
		else forget_seek(t);
	}
	return GDK_EVENT_PROPAGATE;
}

static void sync_transport(struct transport *t,struct media_source *s,gboolean expanded) {
	if(t->seek_source && (!s || s->id!=t->seek_source || g_strcmp0(s->track,t->seek_track)!=0))forget_seek(t);
	update_toggle(t->play,s);
	gtk_widget_set_sensitive(t->previous,s && s->previous);
	gtk_widget_set_sensitive(t->next,s && s->next);
	gtk_widget_set_sensitive(t->seek,s && s->seek);
	if(expanded)gtk_widget_set_visible(limited,s && !s->length);
	gtk_widget_set_visible(gtk_widget_get_parent(t->elapsed),s && s->length);
	if(s) {
		update_position(t,s,media_bus_position(s));
		time_label(t->duration,s->length);
	}
}

static void select_source(GtkButton *button,gpointer data) {
	(void)button;
	const guint id=GPOINTER_TO_UINT(data);
	if(id==selected)return;
	struct media_source *s=media_bus_find(id);
	if(!source_in_scope(s))return;
	source_selected=TRUE;selected=id;
	gtk_widget_set_visible(notice,FALSE);
	refresh_monitor(TRUE);
	media_player_changed();
}

static void sync_sources(GPtrArray *sources) {
	GtkWidget *button=gtk_widget_get_first_child(source_list);
	for(guint i=0;sources && i<sources->len;i++) {
		struct media_source *s=g_ptr_array_index(sources,i);
		if(!button) {
			button=gtk_button_new_with_label("");
			gtk_widget_add_css_class(button,"media-source");
			gtk_box_append(GTK_BOX(source_list),button);
		}
		gtk_button_set_label(GTK_BUTTON(button),s->label);
		GtkWidget *label=gtk_button_get_child(GTK_BUTTON(button));
		gtk_label_set_max_width_chars(GTK_LABEL(label),16);
		gtk_label_set_ellipsize(GTK_LABEL(label),PANGO_ELLIPSIZE_END);
		if(GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button),"media-id"))!=s->id) {
			g_signal_handlers_disconnect_by_func(button,G_CALLBACK(select_source),g_object_get_data(G_OBJECT(button),"media-id"));
			g_object_set_data(G_OBJECT(button),"media-id",GUINT_TO_POINTER(s->id));
			g_signal_connect(button,"clicked",G_CALLBACK(select_source),GUINT_TO_POINTER(s->id));
		}
		analog_button_on(button,s->id==selected);
		button=gtk_widget_get_next_sibling(button);
	}
	while(button) {
		GtkWidget *next=gtk_widget_get_next_sibling(button);
		gtk_box_remove(GTK_BOX(source_list),button);button=next;
	}
}

void media_player_changed(void) {
	if(!pane)return;
	GPtrArray *sources=media_bus_sources();
	g_autoptr(GPtrArray) scoped=g_ptr_array_new();
	struct media_source *choice=NULL,*first=NULL,*playing=NULL;
	const guint old_count=media_count,old_id=selected;
	media_count=0;
	for(guint i=0;sources && i<sources->len;i++) {
		struct media_source *s=g_ptr_array_index(sources,i);
		if(!source_in_scope(s))continue;
		g_ptr_array_add(scoped,s);
		media_count++;
		if(s->id==selected)choice=s;
		if(!first)first=s;
		if(!playing && s->playing)playing=s;
	}
	if(!choice) {source_selected=FALSE;choice=playing?playing:first;}
	else if(!source_selected && !choice->playing && playing)choice=playing;
	selected=choice?choice->id:0;
	const gboolean track_changed=old_id!=selected || g_strcmp0(shown_track,choice?choice->track:NULL)!=0;
	if(track_changed) {
		gtk_widget_set_visible(notice,FALSE);
		g_free(shown_track);shown_track=g_strdup(choice?choice->track:NULL);
	}
	if(!choice) {
		media_player_close();
		gtk_widget_set_visible(pane,FALSE);
		set_art(NULL);refresh_monitor(old_id!=0);
		if(old_count)on_changed();
		return;
	}
	gtk_label_set_text(GTK_LABEL(title),source_title(choice));
	gtk_label_set_text(GTK_LABEL(compact_title),source_title(choice));
	gtk_label_set_text(GTK_LABEL(wide_title),source_title(choice));
	gtk_label_set_text(GTK_LABEL(artist),choice->artist);
	gtk_label_set_text(GTK_LABEL(wide_artist),choice->artist);
	gtk_label_set_text(GTK_LABEL(compact_artist),choice->artist);
	gtk_label_set_text(GTK_LABEL(state),choice->playing?"PLAYING":choice->paused?"PAUSED":"STOPPED");
	g_autofree char *description=g_strdup_printf("%s, %s",source_title(choice),choice->label);
	gtk_accessible_update_property(GTK_ACCESSIBLE(compact_open),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,description,-1);
	gtk_accessible_update_property(GTK_ACCESSIBLE(wide_open),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,description,-1);
	gtk_widget_set_visible(progress,choice->length>0 && gtk_widget_get_visible(compact_label));
	gtk_widget_set_visible(gtk_widget_get_parent(board_controls.seek),choice->length>0);
	gtk_widget_set_visible(gtk_widget_get_parent(wide_controls.seek),choice->length>0);
	update_toggle(compact_play,choice);
	sync_transport(&board_controls,choice,TRUE);sync_transport(&wide_controls,choice,FALSE);
	sync_sources(scoped);
	gtk_widget_set_visible(source_scroll,media_count>1);
	set_art(choice->art && *choice->art?choice->art:NULL);
	refresh_monitor(track_changed);refresh_clock();
	if(!old_count)on_changed();
}

void media_player_context(gboolean home,const char *node) {
	if(home_scope!=home || g_strcmp0(node_scope,node)!=0) {
		media_player_place(0,0);
		if(home_scope) {
			home_selected=selected;
			home_source_selected=source_selected;
		}
		home_scope=home;
		g_free(node_scope);
		node_scope=g_strdup(node);
		selected=home?home_selected:0;
		source_selected=home && home_source_selected;
	}
	media_player_changed();
}

void media_player_error(guint id) {
	if(id==selected && showing)gtk_widget_set_visible(notice,TRUE);
}

static gboolean end_close(gpointer data) {
	(void)data;
	close_timer=0;
	if(!showing)gtk_widget_set_visible(pane,FALSE);
	return G_SOURCE_REMOVE;
}

static void toggle_clicked(GtkButton *button,gpointer data) {(void)button;(void)data;on_toggle();}
static void close_clicked(GtkButton *button,gpointer data) {(void)button;(void)data;media_player_close();}

static GtkWidget *label(const char *text,const char *style,int width) {
	GtkWidget *w=gtk_label_new(text);
	gtk_label_set_xalign(GTK_LABEL(w),0);
	if(width) {gtk_label_set_max_width_chars(GTK_LABEL(w),width);gtk_label_set_ellipsize(GTK_LABEL(w),PANGO_ELLIPSIZE_END);}
	if(style)gtk_widget_add_css_class(w,style);
	return w;
}

static GtkWidget *icon_button(const char *icon,const char *name,int w,int h,GCallback callback,gpointer data) {
	GtkWidget *button=gtk_button_new_from_icon_name(icon);
	analog_button_style(button,0,0);
	gtk_widget_set_size_request(button,w,h);
	gtk_accessible_update_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_LABEL,name,-1);
	g_signal_connect(button,"clicked",callback,data);
	return button;
}

static GtkWidget *make_art(int w,int h,gboolean hero_art) {
	GtkWidget *area=gtk_drawing_area_new();
	gtk_widget_set_size_request(area,w,h);
	gtk_widget_set_can_target(area,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(area),paint_art,GINT_TO_POINTER(hero_art),NULL);
	return area;
}

static GtkWidget *make_scope(GtkDrawingAreaDrawFunc paint,int height) {
	GtkWidget *scope=gtk_drawing_area_new();
	gtk_widget_set_size_request(scope,-1,height);
	gtk_widget_set_can_target(scope,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(scope),paint,NULL,NULL);
	return scope;
}

static void paint_primary(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;
	if(w<12 || h<12)return;
	GtkStateFlags state=gtk_widget_get_state_flags(data);
	chamfer(cr,0,0,w,h,5);
	if(state&GTK_STATE_FLAG_INSENSITIVE)cairo_set_source_rgb(cr,.34,.42,.46);
	else if(state&GTK_STATE_FLAG_ACTIVE)cairo_set_source_rgb(cr,.48,.73,.77);
	else if(state&GTK_STATE_FLAG_PRELIGHT)cairo_set_source_rgb(cr,.80,.97,.96);
	else cairo_set_source_rgb(cr,.63,.88,.89);
	cairo_fill(cr);
	if(state&GTK_STATE_FLAG_FOCUS_VISIBLE) {
		chamfer(cr,2.5,2.5,w-5,h-5,3.5);
		cairo_set_source_rgb(cr,.11,.34,.40);
		cairo_set_line_width(cr,1);cairo_stroke(cr);
	}
}

static void refresh_face(GtkWidget *button,GtkStateFlags previous,gpointer data) {
	(void)button;(void)previous;
	gtk_widget_queue_draw(data);
}

static GtkWidget *primary_play(void) {
	GtkWidget *button=gtk_button_new(),*face=gtk_drawing_area_new(),*contents=gtk_overlay_new();
	GtkWidget *image=gtk_image_new_from_icon_name(PLAY_ICON);
	gtk_widget_set_can_target(face,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(face),paint_primary,button,NULL);
	gtk_overlay_set_child(GTK_OVERLAY(contents),face);
	gtk_overlay_add_overlay(GTK_OVERLAY(contents),image);
	gtk_button_set_child(GTK_BUTTON(button),contents);
	gtk_widget_add_css_class(button,"media-primary");
	gtk_widget_set_size_request(button,48,39);
	g_object_set_data(G_OBJECT(button),"media-primary-icon",image);
	g_signal_connect_object(button,"state-flags-changed",G_CALLBACK(refresh_face),face,0);
	g_signal_connect(button,"clicked",G_CALLBACK(toggle_play),NULL);
	return button;
}

static GtkWidget *make_transport(struct transport *t) {
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
	t->previous=icon_button("media-skip-backward-symbolic","Previous track",36,34,
		G_CALLBACK(run_command),GINT_TO_POINTER(MEDIA_PREVIOUS));
	t->play=primary_play();
	t->next=icon_button("media-skip-forward-symbolic","Next track",36,34,
		G_CALLBACK(run_command),GINT_TO_POINTER(MEDIA_NEXT));
	gtk_box_append(GTK_BOX(row),t->previous);gtk_box_append(GTK_BOX(row),t->play);gtk_box_append(GTK_BOX(row),t->next);
	return row;
}

// Tray controls rest bare on the glass; play keeps the cyan glyph.
static GtkWidget *tray_button(const char *icon,const char *name,int w,GCallback callback,gpointer data) {
	GtkWidget *button=icon_button(icon,name,w,34,callback,data);
	analog_button_bare(button);
	gtk_widget_set_valign(button,GTK_ALIGN_CENTER);
	return button;
}

static GtkWidget *tray_play(void) {
	GtkWidget *button=tray_button(PLAY_ICON,"Play",38,G_CALLBACK(toggle_play),NULL);
	gtk_widget_add_css_class(button,"media-play-glyph");
	return button;
}

static GtkWidget *make_tray_transport(struct transport *t) {
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,2);
	t->previous=tray_button("media-skip-backward-symbolic","Previous track",32,
		G_CALLBACK(run_command),GINT_TO_POINTER(MEDIA_PREVIOUS));
	t->play=tray_play();
	t->next=tray_button("media-skip-forward-symbolic","Next track",32,
		G_CALLBACK(run_command),GINT_TO_POINTER(MEDIA_NEXT));
	gtk_box_append(GTK_BOX(row),t->previous);gtk_box_append(GTK_BOX(row),t->play);gtk_box_append(GTK_BOX(row),t->next);
	gtk_widget_set_valign(row,GTK_ALIGN_CENTER);
	return row;
}

static void paint_seek(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;
	struct transport *t=data;
	if(w<8 || h<8)return;
	GtkRange *range=GTK_RANGE(t->seek);
	GtkAdjustment *adjustment=gtk_range_get_adjustment(range);
	double upper=gtk_adjustment_get_upper(adjustment);
	double fraction=upper>0?CLAMP(gtk_range_get_value(range)/upper,0.,1.):0.;
	const double x=round(3+(w-7)*fraction),baseline=floor(h*.5);
	GtkStateFlags flags=gtk_widget_get_state_flags(t->seek);
	if(t->tray)cairo_set_source_rgb(cr,.137,.243,.282);
	else cairo_set_source_rgb(cr,.216,.341,.388);
	cairo_rectangle(cr,0,baseline-1,w,2);cairo_fill(cr);
	cairo_set_source_rgb(cr,.55,.86,.89);
	cairo_rectangle(cr,0,baseline-1,x,2);cairo_fill(cr);
	if(!(flags&GTK_STATE_FLAG_INSENSITIVE)) {
		cairo_set_source_rgb(cr,.72,.94,.94);
		// The tray marks the playhead with a 45° diamond.
		if(t->tray) {
			cairo_move_to(cr,x+.5,baseline-4);cairo_line_to(cr,x+4.5,baseline);
			cairo_line_to(cr,x+.5,baseline+4);cairo_line_to(cr,x-3.5,baseline);cairo_close_path(cr);
		} else cairo_rectangle(cr,x-3,baseline-4,7,8);
		cairo_fill(cr);
	}
	if(flags&GTK_STATE_FLAG_FOCUS_VISIBLE) {
		cairo_rectangle(cr,.5,.5,w-1,h-1);
		cairo_set_source_rgb(cr,.57,.82,.85);
		cairo_set_line_width(cr,1);cairo_stroke(cr);
	}
}

static GtkWidget *make_seek(struct transport *t) {
	t->seek=gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL,0.,1.,1.);
	gtk_scale_set_draw_value(GTK_SCALE(t->seek),FALSE);
	gtk_widget_add_css_class(t->seek,"media-seek");
	if(t->tray)gtk_widget_add_css_class(t->seek,"media-tray-seek");
	gtk_accessible_update_property(GTK_ACCESSIBLE(t->seek),GTK_ACCESSIBLE_PROPERTY_LABEL,"Playback position",-1);
	GtkWidget *seek_overlay=gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(seek_overlay),t->seek);
	t->seek_ink=gtk_drawing_area_new();
	gtk_widget_set_can_target(t->seek_ink,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(t->seek_ink),paint_seek,t,NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(seek_overlay),t->seek_ink);
	gtk_widget_set_hexpand(seek_overlay,TRUE);
	g_signal_connect(t->seek,"value-changed",G_CALLBACK(seek_moved),t);
	g_signal_connect_object(t->seek,"state-flags-changed",G_CALLBACK(refresh_face),t->seek_ink,0);
	GtkEventController *events=gtk_event_controller_legacy_new();
	gtk_event_controller_set_propagation_phase(events,GTK_PHASE_CAPTURE);
	g_signal_connect(events,"event",G_CALLBACK(seek_event),t);
	gtk_widget_add_controller(t->seek,events);
	return seek_overlay;
}

static GtkWidget *make_timeline(struct transport *t) {
	GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
	gtk_widget_set_hexpand(box,TRUE);
	t->scope=make_scope(paint_scope,64);
	gtk_box_append(GTK_BOX(box),t->scope);
	gtk_box_append(GTK_BOX(box),make_seek(t));
	GtkWidget *times=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
	t->elapsed=label("","media-time",0);
	t->duration=label("","media-time",0);
	gtk_widget_set_hexpand(t->elapsed,TRUE);
	gtk_box_append(GTK_BOX(times),t->elapsed);gtk_box_append(GTK_BOX(times),t->duration);
	gtk_box_append(GTK_BOX(box),times);
	return box;
}

// The opener holds the artwork, track and artist. It rests bare and opens
// the expanded player.
static GtkWidget *make_art_label(GtkWidget **button,GtkWidget **image,GtkWidget **main,GtkWidget **secondary) {
	GtkWidget *line=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,10);
	*button=gtk_button_new();*image=make_art(TRAY_ART,TRAY_ART,FALSE);
	GtkWidget *texts=gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
	*main=label("","media-tray-track",40);*secondary=label("","media-tray-app",40);
	gtk_box_append(GTK_BOX(texts),*main);gtk_box_append(GTK_BOX(texts),*secondary);
	gtk_box_append(GTK_BOX(line),*image);gtk_box_append(GTK_BOX(line),texts);
	gtk_widget_set_valign(texts,GTK_ALIGN_CENTER);
	gtk_button_set_child(GTK_BUTTON(*button),line);analog_button_style(*button,3,0);
	analog_button_bare(*button);
	gtk_widget_set_size_request(*button,TRAY_ART+6,TRAY_ROW_HEIGHT);
	gtk_widget_set_valign(*button,GTK_ALIGN_CENTER);
	gtk_widget_set_hexpand(*button,TRUE);
	gtk_widget_set_focus_on_click(*button,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(*button),GTK_ACCESSIBLE_PROPERTY_LABEL,"Now Playing",-1);
	g_signal_connect(*button,"clicked",G_CALLBACK(toggle_clicked),NULL);
	return texts;
}

// The row clears the seek strip on the lower edge of the display.
static GtkWidget *tray_row(GtkWidget *strip) {
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
	gtk_widget_set_margin_start(row,TRAY_INSET);gtk_widget_set_margin_end(row,TRAY_END);
	gtk_widget_set_margin_bottom(row,TRAY_HEIGHT-TRAY_ROW_HEIGHT);
	gtk_overlay_add_overlay(GTK_OVERLAY(strip),row);
	return row;
}

static GtkWidget *tray_strip(GtkFixed *dock,GtkWidget *backdrop) {
	GtkWidget *strip=gtk_overlay_new();
	gtk_widget_add_css_class(strip,"media-tray");
	gtk_overlay_set_child(GTK_OVERLAY(strip),backdrop);
	gtk_fixed_put(dock,strip,0,0);
	gtk_widget_set_visible(strip,FALSE);
	return strip;
}

static void tray_strip_seek(GtkWidget *strip,GtkWidget *seek) {
	gtk_widget_set_valign(seek,GTK_ALIGN_END);
	gtk_widget_set_margin_start(seek,TRAY_TEXT_X);gtk_widget_set_margin_end(seek,TRAY_END);
	gtk_overlay_add_overlay(GTK_OVERLAY(strip),seek);
}

static void strip_mapping(GtkWidget *w,gpointer data) {
	(void)w;(void)data;refresh_monitor(FALSE);refresh_clock();
}

static void animation_setting(GObject *object,GParamSpec *spec,gpointer data) {
	(void)spec;(void)data;
	g_object_get(object,"gtk-enable-animations",&animations,NULL);
	if(!animations && close_timer) {
		g_clear_handle_id(&close_timer,g_source_remove);end_close(NULL);
	}
	refresh_monitor(TRUE);
}

void media_player_init(GtkOverlay *root,GtkFixed *dock,void (*toggle)(void),void (*changed)(void)) {
	on_toggle=toggle;on_changed=changed;spectrum_clock=GTK_WIDGET(root);
	// Compact tray: artwork, labels and play, with progress under the labels.
	compact=tray_strip(dock,gtk_drawing_area_new());
	GtkWidget *row=tray_row(compact);
	compact_label=make_art_label(&compact_open,&compact_cover,&compact_title,&compact_artist);
	gtk_box_append(GTK_BOX(row),compact_open);
	compact_play=tray_play();
	gtk_widget_set_focus_on_click(compact_play,FALSE);
	gtk_widget_set_margin_start(compact_play,4);
	gtk_box_append(GTK_BOX(row),compact_play);
	progress=gtk_progress_bar_new();
	gtk_widget_set_can_target(progress,FALSE);
	gtk_widget_set_margin_bottom(progress,(TRAY_SEEK_HEIGHT-2)/2);
	tray_strip_seek(compact,progress);

	// Full tray: the spectrum behind the glass, the row, and the seek strip.
	wide_controls.tray=TRUE;
	wide_controls.scope=make_scope(paint_backdrop,-1);
	wide=tray_strip(dock,wide_controls.scope);
	row=tray_row(wide);
	make_art_label(&wide_open,&wide_cover,&wide_title,&wide_artist);
	gtk_box_append(GTK_BOX(row),wide_open);
	GtkWidget *controls=make_tray_transport(&wide_controls);
	gtk_widget_set_margin_start(controls,8);
	gtk_box_append(GTK_BOX(row),controls);
	GtkWidget *clock=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
	gtk_widget_add_css_class(clock,"media-clock");
	wide_controls.elapsed=label("","media-clock-elapsed",0);
	wide_controls.duration=label("","media-clock-total",0);
	gtk_box_append(GTK_BOX(clock),wide_controls.elapsed);
	gtk_box_append(GTK_BOX(clock),label("/","media-clock-divider",0));
	gtk_box_append(GTK_BOX(clock),wide_controls.duration);
	gtk_widget_set_valign(clock,GTK_ALIGN_CENTER);
	gtk_widget_set_margin_start(clock,10);
	gtk_box_append(GTK_BOX(row),clock);
	tray_strip_seek(wide,make_seek(&wide_controls));

	pane=gtk_overlay_new();
	gtk_widget_set_halign(pane,GTK_ALIGN_START);gtk_widget_set_valign(pane,GTK_ALIGN_END);
	glass=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(glass),paint_glass,NULL,NULL);
	gtk_widget_set_can_target(glass,FALSE);
	gtk_overlay_set_child(GTK_OVERLAY(pane),glass);
	gtk_overlay_add_overlay(root,pane);
	gtk_widget_set_visible(pane,FALSE);

	scroller=gtk_scrolled_window_new();
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroller),TRUE);
	gtk_overlay_add_overlay(GTK_OVERLAY(pane),scroller);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(pane),scroller,TRUE);
	body=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
	gtk_widget_add_css_class(body,"media-body");
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller),body);
	GtkWidget *header=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
	GtkWidget *heading=label("Now Playing","media-heading",0);
	gtk_widget_add_css_class(heading,"shell-system-title");
	gtk_widget_set_hexpand(heading,TRUE);
	gtk_box_append(GTK_BOX(header),heading);
	gtk_box_append(GTK_BOX(header),icon_button("window-close-symbolic","Close Now Playing",28,27,G_CALLBACK(close_clicked),NULL));
	gtk_box_append(GTK_BOX(body),header);

	hero=gtk_overlay_new();
	gtk_widget_set_size_request(hero,-1,116);
	cover=make_art(191,116,TRUE);
	gtk_widget_set_halign(cover,GTK_ALIGN_END);
	gtk_overlay_add_overlay(GTK_OVERLAY(hero),cover);
	metadata=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
	gtk_widget_set_valign(metadata,GTK_ALIGN_CENTER);
	state=label("","media-state",0);title=label("","media-title",23);artist=label("","media-artist",28);
	gtk_label_set_wrap(GTK_LABEL(title),TRUE);
	gtk_label_set_wrap_mode(GTK_LABEL(title),PANGO_WRAP_WORD_CHAR);
	gtk_label_set_lines(GTK_LABEL(title),2);
	gtk_box_append(GTK_BOX(metadata),state);gtk_box_append(GTK_BOX(metadata),title);gtk_box_append(GTK_BOX(metadata),artist);
	gtk_overlay_set_child(GTK_OVERLAY(hero),metadata);
	gtk_widget_set_can_target(metadata,FALSE);
	gtk_box_append(GTK_BOX(body),hero);
	gtk_box_append(GTK_BOX(body),make_timeline(&board_controls));
	limited=label("Seeking unavailable","media-time",0);
	gtk_box_append(GTK_BOX(body),limited);

	footer=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	gtk_widget_add_css_class(footer,"media-footer");
	gtk_box_append(GTK_BOX(footer),make_transport(&board_controls));
	source_scroll=gtk_scrolled_window_new();
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(source_scroll),GTK_POLICY_AUTOMATIC,GTK_POLICY_NEVER);
	gtk_scrolled_window_set_max_content_width(GTK_SCROLLED_WINDOW(source_scroll),205);
	gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(source_scroll),TRUE);
	gtk_widget_set_halign(source_scroll,GTK_ALIGN_END);gtk_widget_set_hexpand(source_scroll,TRUE);
	source_list=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(source_scroll),source_list);
	gtk_box_append(GTK_BOX(footer),source_scroll);
	gtk_box_append(GTK_BOX(body),footer);
	notice=label("The player did not accept the request.","media-time",0);
	gtk_widget_set_visible(notice,FALSE);
	gtk_box_append(GTK_BOX(body),notice);

	GtkCssProvider *skin=gtk_css_provider_new();
	gtk_css_provider_load_from_string(skin,
		".media-body { padding: 13px 20px 15px; color: #d9e9ed; }"
		".media-heading { color: #bbced6; font-size: 15px; }"
		".media-state { color: #9cdfe3; font-size: 10px; letter-spacing: 1.2px; }"
		".media-title { color: #f0fafb; font-size: 32px; font-weight: bold; }"
		".media-narrow .media-title { font-size: 25px; }"
		".media-artist { color: #acc4cf; font-size: 13px; }"
		".media-time { color: #adc7d0; font-size: 10px; }"
		".media-footer { margin-top: 10px; }"
		".media-tray { color: #d9e9ed; border-left: 1px solid #28434d; }"
		".media-tray-track { color: #eef8fa; font-size: 12px; font-weight: bold; }"
		".media-tray-app { color: #9db6c1; font-size: 10px; }"
		".media-tray-track, .media-tray-app, .media-clock { text-shadow: 0 0 3px #0b161d, 0 0 6px #0b161d; }"
		".media-clock { font-size: 10px; font-feature-settings: \"tnum\"; }"
		".media-clock-elapsed { color: #d4e6ec; font-weight: 600; }"
		".media-clock-divider { color: #4f6a75; }"
		".media-clock-total { color: #87a1ac; }"
		"button.analog-button.media-play-glyph { color: #a3f2f1; }"
		"button.analog-button.media-play-glyph:hover, button.analog-button.media-play-glyph:active,"
		" button.analog-button.media-play-glyph:focus-visible { color: #d8fbfa; }"
		"button.analog-button.media-play-glyph:disabled { color: #728693; }"
		".media-tray progressbar trough, .media-tray progressbar progress { min-height: 2px; min-width: 0; border: 0; margin: 0; padding: 0; }"
		".media-tray progressbar trough { background: #233e48; }"
		".media-tray progressbar progress { background: #8cdce2; }"
		"button.media-source { min-width: 0; min-height: 26px; color: #abc4ce; background: transparent; border: 0; "
		"border-radius: 0; padding: 0 6px; box-shadow: none; font-size: 11px; }"
		"button.media-source:checked { color: #c1eff1; box-shadow: inset 0 -1px #75c8d0; }"
		"button.media-source:hover { background: #18323e; }"
		"button.media-primary { color: #0c2631; background: transparent; border-radius: 0; border: 0; padding: 0; box-shadow: none; outline: none; }"
		"scale.media-seek { padding: 0; min-height: 14px; }"
		"scale.media-seek trough, scale.media-seek highlight, scale.media-seek slider { background: transparent; background-image: none; border: 0; margin: 0; padding: 0; box-shadow: none; }"
		"scale.media-seek trough, scale.media-seek highlight { min-height: 2px; min-width: 0; }"
		"scale.media-seek slider { min-width: 7px; min-height: 8px; }"
		"scale.media-seek.media-tray-seek { min-height: 12px; }"
		"@keyframes media-reveal { from { opacity: 0; transform: translateY(12px); } to { opacity: 1; transform: translateY(0); } }"
		"@keyframes media-reveal-again { from { opacity: 0; transform: translateY(12px); } to { opacity: 1; transform: translateY(0); } }"
		"@keyframes media-dismiss { from { opacity: 1; transform: translateY(0); } to { opacity: 0; transform: translateY(12px); } }"
		".media-reveal { animation: media-reveal 165ms ease-out; }"
		".media-reveal-again { animation: media-reveal-again 165ms ease-out; }"
		".media-dismiss { animation: media-dismiss 165ms ease-out; }"
	);
	gtk_style_context_add_provider_for_display(gtk_widget_get_display(pane),GTK_STYLE_PROVIDER(skin),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION+2);
	g_object_unref(skin);
	GtkWidget *mounts[]={wide,compact};
	for(guint i=0;i<G_N_ELEMENTS(mounts);i++) {
		g_signal_connect(mounts[i],"map",G_CALLBACK(strip_mapping),NULL);
		g_signal_connect(mounts[i],"unmap",G_CALLBACK(strip_mapping),NULL);
	}
	GtkSettings *settings=gtk_widget_get_settings(pane);
	g_object_get(settings,"gtk-enable-animations",&animations,NULL);
	g_signal_connect(settings,"notify::gtk-enable-animations",G_CALLBACK(animation_setting),NULL);
}

GtkWidget *media_player_widget(void) {return pane;}
GtkWidget *media_player_opener(void) {return strip_width>=MEDIA_FULL_WIDTH?wide_open:compact_open;}
GtkWidget *media_player_strip(void) {return strip_width>=MEDIA_FULL_WIDTH?wide:compact;}
gboolean media_player_visible(void) {return showing;}

static void reset_motion(void) {
	g_clear_handle_id(&close_timer,g_source_remove);
	gtk_widget_remove_css_class(pane,"media-reveal");
	gtk_widget_remove_css_class(pane,"media-reveal-again");
	gtk_widget_remove_css_class(pane,"media-dismiss");
}

static void set_board_input(gboolean active) {
	gtk_widget_set_can_target(pane,active);
	gtk_widget_set_sensitive(body,active);
}

gboolean media_player_open(void) {
	if(showing || !strip_width || !source_in_scope(current()))return FALSE;
	showing=TRUE;
	reset_motion();
	if(animations) {
		alternate=!alternate;
		gtk_widget_add_css_class(pane,alternate?"media-reveal":"media-reveal-again");
	}
	set_board_input(TRUE);
	gtk_widget_set_visible(pane,TRUE);
	analog_button_on(media_player_opener(),TRUE);
	gtk_widget_set_visible(notice,FALSE);
	refresh_monitor(FALSE);refresh_clock();on_changed();
	return TRUE;
}

gboolean media_player_close(void) {
	if(!showing)return FALSE;
	showing=FALSE;reset_motion();set_board_input(FALSE);
	analog_button_on(media_player_opener(),FALSE);
	forget_seek(&board_controls);board_controls.tracking=FALSE;
	if(animations && current()) {
		gtk_widget_add_css_class(pane,"media-dismiss");
		close_timer=g_timeout_add(PLAYER_MOTION_MS,end_close,NULL);
	} else gtk_widget_set_visible(pane,FALSE);
	refresh_monitor(FALSE);refresh_clock();on_changed();
	return TRUE;
}

int media_player_tray_width(void) {return strip_width;}

int media_player_width(gboolean node,int output,int spare,int shareable) {
	if(!media_count || (node?!node_scope:!home_scope))return 0;
	const int full_room=spare+MIN(72,shareable);
	if(full_room>=MEDIA_FULL_WIDTH)
		return MIN(full_room,MEDIA_FULL_WIDTH+CLAMP((output-1280)/16,0,40));
	const int compact_room=MAX(spare,MIN(214,shareable));
	if(compact_room>=TRAY_PLAY_MIN)return MIN(260,compact_room);
	// The narrowest tray keeps only the artwork, which opens the player.
	const int opener=TRAY_INSET+TRAY_ART+6+TRAY_END;
	return compact_room>=opener?opener:0;
}

void media_player_place(int x,int width) {
	if(!compact)return;
	if(strip_width!=width && showing)analog_button_on(media_player_opener(),FALSE);
	strip_width=width;
	gboolean full=width>=MEDIA_FULL_WIDTH;
	GtkWidget *strip=full?wide:compact;
	GtkWidget *other=full?compact:wide;
	if(other==wide && gtk_widget_get_visible(wide)) {
		forget_seek(&wide_controls);wide_controls.tracking=FALSE;
	}
	gtk_widget_set_visible(other,FALSE);
	if(!width) {
		gtk_widget_set_visible(strip,FALSE);
		media_player_close();
		if(close_timer) {
			reset_motion();
			gtk_widget_set_visible(pane,FALSE);
		}
		return;
	}
	if(!full) {
		struct media_source *s=current();
		const gboolean labels=width>=TRAY_LABELS_MIN;
		gtk_widget_set_visible(compact_label,labels);
		gtk_widget_set_visible(compact_play,width>=TRAY_PLAY_MIN);
		gtk_widget_set_visible(progress,labels && s && s->length>0);
	}
	gtk_widget_set_size_request(strip,width,TRAY_HEIGHT);
	gtk_fixed_move(GTK_FIXED(gtk_widget_get_parent(strip)),strip,x,HOME_DISPLAY_TOP);
	gtk_widget_set_visible(strip,TRUE);
	if(showing)analog_button_on(media_player_opener(),TRUE);
}

void media_player_layout(int output_width,int output_height,int center,int bottom) {
	if(!pane)return;
	const int width=MIN(PLAYER_WIDTH,MAX(1,output_width-24));
	const int height=MIN(PLAYER_HEIGHT+42,MAX(72,output_height-bottom-12));
	gtk_widget_set_margin_start(pane,CLAMP(center-width/2,12,MAX(12,output_width-width-12)));
	gtk_widget_set_margin_bottom(pane,bottom);
	gtk_widget_set_size_request(pane,width,-1);
	gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroller),height);
	gtk_orientable_set_orientation(GTK_ORIENTABLE(footer),width<350?GTK_ORIENTATION_VERTICAL:GTK_ORIENTATION_HORIZONTAL);
	gtk_widget_set_halign(source_scroll,width<350?GTK_ALIGN_CENTER:GTK_ALIGN_END);
	gtk_widget_set_size_request(cover,CLAMP(width/2-32,64,194),116);
	gtk_widget_set_margin_end(metadata,MAX(0,width/3-18));
	if(width<350)gtk_widget_add_css_class(body,"media-narrow");
	else gtk_widget_remove_css_class(body,"media-narrow");
}
