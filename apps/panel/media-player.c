//go:build linux && cgo && panel

#include "media-player.h"
#include "media-bus.h"
#include "analog-button.h"
#include <math.h>
#include <string.h>

extern void panelMediaMonitor(int,unsigned int);
extern void panelMediaArtwork(char *,unsigned int);

#define PLAYER_WIDTH 452
#define PLAYER_HEIGHT 315
#define PLAYER_MOTION_MS 165
#define PLAY_ICON "media-playback-start-symbolic"
#define PAUSE_ICON "media-playback-pause-symbolic"

struct transport {
	GtkWidget *play,*previous,*next,*seek,*seek_ink,*scope,*elapsed,*duration;
	guint seek_source,seek_commit;
	char *seek_track;
	gboolean tracking,updating,seek_dirty;
};

static GtkWidget *pane,*glass,*body,*scroller,*hero,*cover,*metadata,*title,*artist,*state,*limited,*notice;
static GtkWidget *footer,*source_scroll,*source_list;
static GtkWidget *compact,*compact_open,*compact_play,*compact_cover,*compact_label,*compact_title,*compact_app,*progress;
static GtkWidget *wide,*wide_open,*wide_cover,*wide_title,*wide_artist,*wide_source,*wide_source_label;
static struct transport board_controls,wide_controls;
static void (*on_toggle)(void),(*on_changed)(void);
static gboolean showing,source_selected,alternate,animations=TRUE,frozen_sample;
static int strip_width;
static guint selected,media_count,monitor_generation,art_generation,clock_timer,close_timer,decay_timer;
static gint monitor_pid;
static char *art_uri,*shown_track;
static cairo_surface_t *artwork;
static gint64 level_time;
static double levels[MEDIA_BANDS],peaks[MEDIA_BANDS];

static struct media_source *current(void) {return media_bus_find(selected);}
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
	const double pitch=w/(double)columns,width=MAX(1,round(pitch*.45));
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

static void redraw_scopes(void) {
	if(showing)gtk_widget_queue_draw(board_controls.scope);
	if(wide_visible())gtk_widget_queue_draw(wide_controls.scope);
}

static void clear_levels(void) {
	memset(levels,0,sizeof levels);memset(peaks,0,sizeof peaks);level_time=0;
	redraw_scopes();
}

static gboolean settle_levels(gpointer data) {
	(void)data;
	gboolean remaining=FALSE;
	for(int i=0;i<MEDIA_BANDS;i++) {
		levels[i]=MAX(0.,levels[i]-.10);peaks[i]=MAX(0.,peaks[i]-.13);
		remaining|=peaks[i]>0.;
	}
	redraw_scopes();
	if(remaining)return G_SOURCE_CONTINUE;
	decay_timer=0;
	return G_SOURCE_REMOVE;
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
	g_clear_handle_id(&decay_timer,g_source_remove);
	if(changed_source || !visible || (!animations && !frozen_sample) || (s && s->playing && !pid && !frozen_sample))clear_levels();
	else if(!pid && level_time)decay_timer=g_timeout_add(32,settle_levels,NULL);
}

void media_player_levels(guint generation,const double *sample) {
	if(generation!=monitor_generation || !monitor_pid || (!showing && !wide_visible()))return;
	if(!sample) {clear_levels();return;}
	// Reduced motion keeps a level sample until the source or play state changes.
	if(!animations && level_time)return;
	gint64 now=g_get_monotonic_time();
	double dt=level_time?CLAMP((now-level_time)/1000000.,0.,.15):.032;
	level_time=now;
	for(int i=0;i<MEDIA_BANDS;i++) {
		levels[i]=MAX(CLAMP(sample[i],0.,1.),levels[i]-dt*2.6);
		peaks[i]=MAX(levels[i],peaks[i]-dt*.86);
	}
	redraw_scopes();
	if(!animations) {
		frozen_sample=TRUE;
		monitor_pid=0;
		panelMediaMonitor(0,++monitor_generation);
	}
}

static const char *source_title(struct media_source *s) {return *s->title?s->title:s->label;}
static void update_toggle(GtkWidget *button,struct media_source *s) {
	gtk_widget_set_sensitive(button,s && (s->playing?s->pause:s->play));
	const char *icon=s && s->playing?PAUSE_ICON:PLAY_ICON;
	GtkWidget *primary=g_object_get_data(G_OBJECT(button),"media-primary-icon");
	if(primary)gtk_image_set_from_icon_name(GTK_IMAGE(primary),icon);
	else analog_button_icon(button,icon);
	gtk_accessible_update_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_LABEL,s && s->playing?"Pause":"Play",-1);
}

static void run_command(GtkButton *button,gpointer data) {
	(void)button;
	struct media_source *s=current();
	if(s)media_bus_command(s->id,GPOINTER_TO_INT(data),NULL,0);
}

static void toggle_play(GtkButton *button,gpointer data) {
	(void)button;(void)data;
	struct media_source *s=current();
	if(s)media_bus_command(s->id,s->playing?MEDIA_PAUSE:MEDIA_PLAY,NULL,0);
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
	if(t->seek_source==selected && t->seek_dirty)media_bus_command(t->seek_source,MEDIA_SEEK,t->seek_track,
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
	if(!s || !s->available)return;
	source_selected=TRUE;selected=id;
	gtk_widget_set_visible(notice,FALSE);
	refresh_monitor(TRUE);
	media_player_changed();
}

static void cycle_source(GtkButton *button,gpointer data) {
	(void)button;(void)data;
	GPtrArray *sources=media_bus_sources();
	struct media_source *first=NULL;
	gboolean following=FALSE;
	for(guint i=0;sources && i<sources->len;i++) {
		struct media_source *s=g_ptr_array_index(sources,i);
		if(!s->available)continue;
		if(!first)first=s;
		if(following) {select_source(NULL,GUINT_TO_POINTER(s->id));return;}
		following=s->id==selected;
	}
	if(first)select_source(NULL,GUINT_TO_POINTER(first->id));
}

static void sync_sources(GPtrArray *sources) {
	GtkWidget *button=gtk_widget_get_first_child(source_list);
	for(guint i=0;sources && i<sources->len;i++) {
		struct media_source *s=g_ptr_array_index(sources,i);
		if(!s->available)continue;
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
	struct media_source *choice=current(),*first=NULL,*playing=NULL;
	const guint old_count=media_count,old_id=selected;
	media_count=0;
	for(guint i=0;sources && i<sources->len;i++) {
		struct media_source *s=g_ptr_array_index(sources,i);
		if(!s->available)continue;
		media_count++;
		if(!first)first=s;
		if(!playing && s->playing)playing=s;
	}
	if(!choice || !choice->available) {source_selected=FALSE;choice=playing?playing:first;}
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
	gtk_label_set_text(GTK_LABEL(artist),*choice->artist?choice->artist:choice->label);
	gtk_label_set_text(GTK_LABEL(wide_artist),*choice->artist?choice->artist:choice->label);
	gtk_label_set_text(GTK_LABEL(compact_app),choice->label);
	gtk_label_set_text(GTK_LABEL(state),choice->playing?"PLAYING":choice->paused?"PAUSED":"STOPPED");
	gtk_label_set_text(GTK_LABEL(wide_source_label),choice->label);
	gtk_widget_set_sensitive(wide_source,media_count>1);
	g_autofree char *description=g_strdup_printf("%s, %s",source_title(choice),choice->label);
	gtk_accessible_update_property(GTK_ACCESSIBLE(compact_open),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,description,-1);
	gtk_accessible_update_property(GTK_ACCESSIBLE(wide_open),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,description,-1);
	gtk_accessible_update_property(GTK_ACCESSIBLE(wide_source),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,choice->label,-1);
	gtk_widget_set_visible(progress,choice->length>0);
	gtk_widget_set_visible(gtk_widget_get_parent(board_controls.seek),choice->length>0);
	update_toggle(compact_play,choice);
	sync_transport(&board_controls,choice,TRUE);sync_transport(&wide_controls,choice,FALSE);
	sync_sources(sources);
	set_art(choice->art && *choice->art?choice->art:NULL);
	refresh_monitor(track_changed);refresh_clock();
	if(!old_count)on_changed();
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

static GtkWidget *make_scope(int width,int height) {
	GtkWidget *scope=gtk_drawing_area_new();
	gtk_widget_set_size_request(scope,width,height);
	gtk_widget_set_can_target(scope,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(scope),paint_scope,NULL,NULL);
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

static GtkWidget *make_transport(struct transport *t,gboolean expanded) {
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,expanded?4:0);
	t->previous=icon_button("media-skip-backward-symbolic","Previous track",expanded?36:26,34,
		G_CALLBACK(run_command),GINT_TO_POINTER(MEDIA_PREVIOUS));
	t->play=expanded?primary_play():icon_button(PLAY_ICON,"Play",27,34,G_CALLBACK(toggle_play),NULL);
	t->next=icon_button("media-skip-forward-symbolic","Next track",expanded?36:26,34,
		G_CALLBACK(run_command),GINT_TO_POINTER(MEDIA_NEXT));
	gtk_box_append(GTK_BOX(row),t->previous);gtk_box_append(GTK_BOX(row),t->play);gtk_box_append(GTK_BOX(row),t->next);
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
	cairo_set_source_rgb(cr,.216,.341,.388);
	cairo_rectangle(cr,0,baseline-1,w,2);cairo_fill(cr);
	cairo_set_source_rgb(cr,.55,.86,.89);
	cairo_rectangle(cr,0,baseline-1,x,2);cairo_fill(cr);
	if(!(flags&GTK_STATE_FLAG_INSENSITIVE)) {
		cairo_set_source_rgb(cr,.72,.94,.94);
		cairo_rectangle(cr,x-3,baseline-4,7,8);cairo_fill(cr);
	}
	if(flags&GTK_STATE_FLAG_FOCUS_VISIBLE) {
		cairo_rectangle(cr,.5,.5,w-1,h-1);
		cairo_set_source_rgb(cr,.57,.82,.85);
		cairo_set_line_width(cr,1);cairo_stroke(cr);
	}
}

static GtkWidget *make_timeline(struct transport *t,gboolean expanded) {
	GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
	gtk_widget_set_hexpand(box,TRUE);
	t->scope=make_scope(expanded?-1:94,expanded?64:18);
	gtk_box_append(GTK_BOX(box),t->scope);
	t->seek=gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL,0.,1.,1.);
	gtk_scale_set_draw_value(GTK_SCALE(t->seek),FALSE);
	gtk_widget_add_css_class(t->seek,"media-seek");
	gtk_accessible_update_property(GTK_ACCESSIBLE(t->seek),GTK_ACCESSIBLE_PROPERTY_LABEL,"Playback position",-1);
	GtkWidget *seek_overlay=gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(seek_overlay),t->seek);
	t->seek_ink=gtk_drawing_area_new();
	gtk_widget_set_can_target(t->seek_ink,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(t->seek_ink),paint_seek,t,NULL);
	gtk_overlay_add_overlay(GTK_OVERLAY(seek_overlay),t->seek_ink);
	gtk_widget_set_hexpand(seek_overlay,TRUE);
	gtk_box_append(GTK_BOX(box),seek_overlay);
	g_signal_connect(t->seek,"value-changed",G_CALLBACK(seek_moved),t);
	g_signal_connect_object(t->seek,"state-flags-changed",G_CALLBACK(refresh_face),t->seek_ink,0);
	GtkEventController *events=gtk_event_controller_legacy_new();
	gtk_event_controller_set_propagation_phase(events,GTK_PHASE_CAPTURE);
	g_signal_connect(events,"event",G_CALLBACK(seek_event),t);
	gtk_widget_add_controller(t->seek,events);
	GtkWidget *times=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
	t->elapsed=label("",expanded?"media-time":"media-inline-time",0);
	t->duration=label("",expanded?"media-time":"media-inline-time",0);
	gtk_widget_set_hexpand(t->elapsed,TRUE);
	gtk_box_append(GTK_BOX(times),t->elapsed);gtk_box_append(GTK_BOX(times),t->duration);
	gtk_box_append(GTK_BOX(box),times);
	return box;
}

static GtkWidget *make_art_label(GtkWidget **button,GtkWidget **image,GtkWidget **main,GtkWidget **secondary) {
	GtkWidget *line=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	*button=gtk_button_new();*image=make_art(27,27,FALSE);
	GtkWidget *texts=gtk_box_new(GTK_ORIENTATION_VERTICAL,1);
	*main=label("","media-tray-track",13);*secondary=label("","media-tray-app",13);
	gtk_box_append(GTK_BOX(texts),*main);gtk_box_append(GTK_BOX(texts),*secondary);
	gtk_box_append(GTK_BOX(line),*image);gtk_box_append(GTK_BOX(line),texts);
	gtk_widget_set_valign(texts,GTK_ALIGN_CENTER);
	gtk_button_set_child(GTK_BUTTON(*button),line);analog_button_style(*button,3,0);
	gtk_widget_set_size_request(*button,30,38);
	gtk_widget_set_focus_on_click(*button,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(*button),GTK_ACCESSIBLE_PROPERTY_LABEL,"Now Playing",-1);
	g_signal_connect(*button,"clicked",G_CALLBACK(toggle_clicked),NULL);
	return texts;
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
	on_toggle=toggle;on_changed=changed;
	compact=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
	gtk_widget_add_css_class(compact,"media-tray");
	compact_label=make_art_label(&compact_open,&compact_cover,&compact_title,&compact_app);
	GtkWidget *tile=gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(tile),compact_open);
	progress=gtk_progress_bar_new();
	gtk_widget_set_valign(progress,GTK_ALIGN_END);
	gtk_widget_set_margin_start(progress,5);gtk_widget_set_margin_end(progress,5);
	gtk_widget_set_can_target(progress,FALSE);
	gtk_overlay_add_overlay(GTK_OVERLAY(tile),progress);
	gtk_widget_set_hexpand(tile,TRUE);
	gtk_box_append(GTK_BOX(compact),tile);
	compact_play=icon_button(PLAY_ICON,"Play",30,38,G_CALLBACK(toggle_play),NULL);
	gtk_widget_set_focus_on_click(compact_play,FALSE);
	gtk_box_append(GTK_BOX(compact),compact_play);
	gtk_fixed_put(dock,compact,0,0);
	gtk_widget_set_visible(compact,FALSE);

	wide=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,5);
	gtk_widget_add_css_class(wide,"media-tray");
	make_art_label(&wide_open,&wide_cover,&wide_title,&wide_artist);
	gtk_widget_set_size_request(wide_open,114,38);
	gtk_box_append(GTK_BOX(wide),wide_open);
	gtk_box_append(GTK_BOX(wide),make_transport(&wide_controls,FALSE));
	GtkWidget *timeline=make_timeline(&wide_controls,FALSE);
	gtk_widget_set_valign(timeline,GTK_ALIGN_CENTER);
	gtk_box_append(GTK_BOX(wide),timeline);
	wide_source=gtk_button_new_with_label("");
	wide_source_label=gtk_button_get_child(GTK_BUTTON(wide_source));
	gtk_label_set_max_width_chars(GTK_LABEL(wide_source_label),8);
	gtk_label_set_ellipsize(GTK_LABEL(wide_source_label),PANGO_ELLIPSIZE_END);
	gtk_widget_add_css_class(wide_source,"media-source");
	gtk_widget_set_size_request(wide_source,65,30);
	gtk_widget_set_valign(wide_source,GTK_ALIGN_CENTER);
	gtk_widget_set_focus_on_click(wide_source,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(wide_source),GTK_ACCESSIBLE_PROPERTY_LABEL,"Switch media player",-1);
	g_signal_connect(wide_source,"clicked",G_CALLBACK(cycle_source),NULL);
	gtk_box_append(GTK_BOX(wide),wide_source);
	gtk_fixed_put(dock,wide,0,0);
	gtk_widget_set_visible(wide,FALSE);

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
	gtk_box_append(GTK_BOX(body),make_timeline(&board_controls,TRUE));
	limited=label("Seeking unavailable","media-time",0);
	gtk_box_append(GTK_BOX(body),limited);

	footer=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	gtk_widget_add_css_class(footer,"media-footer");
	gtk_box_append(GTK_BOX(footer),make_transport(&board_controls,TRUE));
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
		".media-inline-time { color: #9cb6c1; font-size: 8px; }"
		".media-footer { margin-top: 10px; }"
		".media-tray { color: #d9e9ed; border-left: 1px solid #28434d; }"
		".media-tray-track { font-size: 11px; font-weight: bold; }"
		".media-tray-app { font-size: 9px; color: #a2bbc6; }"
		".media-tray progressbar trough, .media-tray progressbar progress { min-height: 1px; min-width: 0; border: 0; margin: 0; padding: 0; }"
		".media-tray progressbar trough { background: #28434d; }"
		".media-tray progressbar progress { background: #77c9d0; }"
		"button.media-source { min-width: 0; min-height: 26px; color: #abc4ce; background: transparent; border: 0; "
		"border-radius: 0; padding: 0 6px; box-shadow: none; font-size: 11px; }"
		"button.media-source:checked { color: #c1eff1; box-shadow: inset 0 -1px #75c8d0; }"
		"button.media-source:hover { background: #18323e; }"
		"button.media-primary { color: #0c2631; background: transparent; border-radius: 0; border: 0; padding: 0; box-shadow: none; outline: none; }"
		"scale.media-seek { padding: 0; min-height: 14px; }"
		"scale.media-seek trough, scale.media-seek highlight, scale.media-seek slider { background: transparent; background-image: none; border: 0; margin: 0; padding: 0; box-shadow: none; }"
		"scale.media-seek trough, scale.media-seek highlight { min-height: 2px; min-width: 0; }"
		"scale.media-seek slider { min-width: 7px; min-height: 8px; }"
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
	if(showing || !current() || !strip_width)return FALSE;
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

int media_player_width(int room,int reserve,gboolean full) {
	if(!media_count || room<34)return 0;
	const int free=room-reserve;
	if(full && free>=MEDIA_FULL_WIDTH)return MEDIA_FULL_WIDTH;
	if(free>=125)return MIN(174,free);
	if(free>=72)return 72;
	return MIN(room,38);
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
		return;
	}
	if(!full) {
		gtk_widget_set_visible(compact_label,width>=125);
		gtk_widget_set_visible(compact_play,width>=72);
	}
	gtk_widget_set_size_request(strip,width,full?44:40);
	gtk_fixed_move(GTK_FIXED(gtk_widget_get_parent(strip)),strip,x,full?8:10);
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
