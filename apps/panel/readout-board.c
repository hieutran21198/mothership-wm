//go:build linux && cgo && panel

#include "readout-board.h"
#include "analog-glass.h"
#include "home-panel.h"
#include "load-bay.h"
#include "map-guide.h"
#include "overlay-unfold.h"
#include "shell-type.h"
#include "../../internal/shellpaint/paint.h"
#include <math.h>
#include <string.h>

extern int panelCalendarPage(int,int *,char *,int);

enum { HISTORY=60, LOAD_WIDTH=320, CALENDAR_WIDTH=258,
	STRIP_HEAD=16, STRIP_HEIGHT=46, STRIP_AXIS=14, STRIP_GAP=10, MARK_GUTTER=30,
	WEEK_ROW=18, DAY_ROW=23 };

/* ---------- unfold container ---------- */
#define READOUT_TYPE_FRAME (readout_frame_get_type())
G_DECLARE_FINAL_TYPE(ReadoutFrame,readout_frame,READOUT,FRAME,GtkWidget)
struct _ReadoutFrame { GtkWidget parent; GtkWidget *child; };
G_DEFINE_TYPE(ReadoutFrame,readout_frame,GTK_TYPE_WIDGET)

static struct overlay_unfold unfold;
static int unfold_anchor_x;

static void frame_dispose(GObject *o) {
	ReadoutFrame *f=READOUT_FRAME(o);
	g_clear_pointer(&f->child,gtk_widget_unparent);
	G_OBJECT_CLASS(readout_frame_parent_class)->dispose(o);
}
static void frame_measure(GtkWidget *w,GtkOrientation o,int for_size,int *min,int *nat,int *minb,int *natb) {
	ReadoutFrame *f=READOUT_FRAME(w);
	if(f->child) gtk_widget_measure(f->child,o,for_size,min,nat,minb,natb);
}
static void frame_allocate(GtkWidget *w,int width,int height,int baseline) {
	ReadoutFrame *f=READOUT_FRAME(w);
	if(f->child) gtk_widget_allocate(f->child,width,height,baseline,NULL);
}
static void frame_snapshot(GtkWidget *w,GtkSnapshot *s) {
	ReadoutFrame *f=READOUT_FRAME(w);
	if(!f->child) return;
	if(unfold.progress>=1.) {gtk_widget_snapshot_child(w,f->child,s);return;}
	if(gtk_widget_get_width(w)<=0 || gtk_widget_get_height(w)<=0) return;
	overlay_unfold_clip(s,w,unfold_anchor_x,unfold.progress);
	gtk_widget_snapshot_child(w,f->child,s);
	gtk_snapshot_pop(s);
}
static void readout_frame_class_init(ReadoutFrameClass *k) {
	G_OBJECT_CLASS(k)->dispose=frame_dispose;
	GtkWidgetClass *wk=GTK_WIDGET_CLASS(k);
	wk->measure=frame_measure;
	wk->size_allocate=frame_allocate;
	wk->snapshot=frame_snapshot;
}
static void readout_frame_init(ReadoutFrame *f) {(void)f;}

/* ---------- state ---------- */
static GtkWidget *pane,*title,*meta,*canvas,*keys_area;
static void (*on_region)(void);
static enum readout_board_kind kind=READOUT_BOARD_LOAD;
static gboolean open;
static guint tick_id;
static int output_width=1280,board_bottom,anchors[3]={-1,-1,-1};
// Load: the Panel sampler's ring, oldest first; -1 is a gap.
static double cpu_history[HISTORY],ram_history[HISTORY];
static char cpu_text[64]="Now — · Peak — · Avg —",ram_text[64]="Now — · Peak —",day_text[48];
// Calendar: the page shown, always opened on today's month.
static int month_offset,month_cells[42],month_today=-1;
static char month_title[32];

static gboolean motion_on(void) {
	gboolean allowed=TRUE;
	if(pane) g_object_get(gtk_widget_get_settings(pane),"gtk-enable-animations",&allowed,NULL);
	return allowed;
}

static void ink(cairo_t *cr,unsigned rgb,double alpha) {
	cairo_set_source_rgba(cr,((rgb>>16)&255)/255.,((rgb>>8)&255)/255.,(rgb&255)/255.,alpha);
}
// Quieter lettering is the caption ink faded toward the glass.
static unsigned quiet_ink(double fade) {return shell_mix(shell.header_ink,shell.glass,fade);}
// Draws text with its anchor (0 left, .5 center, 1 right) at x and its top at y.
static void text_at(cairo_t *cr,PangoLayout *l,const char *s,double x,double y,double size,
		PangoWeight weight,unsigned rgb,double anchor) {
	PangoFontDescription *f=shell_font_description(NULL,size,weight);
	pango_layout_set_font_description(l,f);pango_font_description_free(f);
	pango_layout_set_text(l,s,-1);
	int w;pango_layout_get_pixel_size(l,&w,NULL);
	ink(cr,rgb,1);
	cairo_move_to(cr,x-w*anchor,y);
	pango_cairo_show_layout(cr,l);
}

/* ---------- Load ---------- */
// One strip: the last 60 samples as a stepped line, newest at the right.
static void draw_strip(cairo_t *cr,PangoLayout *l,const char *label,const char *summary,
		const double *v,double warn,double y,double w) {
	text_at(cr,l,label,0,y,9,PANGO_WEIGHT_SEMIBOLD,quiet_ink(.13),0);
	text_at(cr,l,summary,w,y-1,10,PANGO_WEIGHT_SEMIBOLD,shell.text,1);
	const double x0=MARK_GUTTER,top=y+STRIP_HEAD,pw=MAX(10.,w-x0),ph=STRIP_HEIGHT,step=pw/HISTORY;
	const unsigned axis=quiet_ink(.28),trace=shell_mix(shell.focus,shell.edge,.6);
	ink(cr,shell_mix(shell.edge,shell.glass,.75),.35);cairo_rectangle(cr,x0,top,pw,ph);cairo_fill(cr);
	for(int i=1;i<4;i++) {
		ink(cr,shell_mix(shell.edge,shell.glass,.52),.25);
		cairo_rectangle(cr,x0,floor(top+ph*i/4.),pw,1);cairo_fill(cr);
	}
	// The Health amber threshold, faint and dashed.
	double wy=floor(top+ph*(1-warn/100.))+.5;
	cairo_save(cr);
	ink(cr,shell_mix(shell.warn,shell.glass,.1),.55);cairo_set_line_width(cr,1);
	cairo_set_dash(cr,(double[]){3,3},2,0);
	cairo_move_to(cr,x0,wy);cairo_line_to(cr,x0+pw,wy);cairo_stroke(cr);
	cairo_restore(cr);
	text_at(cr,l,"100%",x0-4,top-5,8,PANGO_WEIGHT_MEDIUM,axis,1);
	text_at(cr,l,"0",x0-4,top+ph-9,8,PANGO_WEIGHT_MEDIUM,axis,1);
	text_at(cr,l,"60 s",x0,top+ph+2,8,PANGO_WEIGHT_MEDIUM,axis,0);
	text_at(cr,l,"now",x0+pw,top+ph+2,8,PANGO_WEIGHT_MEDIUM,axis,1);
	// Each run of known samples is one path; a missing sample is a gap.
	cairo_new_path(cr);
	for(int pass=0;pass<2;pass++) {
		gboolean run=FALSE;
		double start=0,last=0;
		for(int i=0;i<=HISTORY;i++) {
			gboolean known=i<HISTORY && v[i]>=0;
			if(!known) {
				if(run) {
					if(pass==0) {
						cairo_line_to(cr,last,top+ph);cairo_line_to(cr,start,top+ph);cairo_close_path(cr);
						ink(cr,trace,.12);cairo_fill(cr);
					} else {
						ink(cr,trace,1);cairo_set_line_width(cr,1.2);cairo_stroke(cr);
					}
				}
				run=FALSE;
				continue;
			}
			double x=x0+i*step,py=top+ph*(1-CLAMP(v[i],0.,100.)/100.);
			if(!run) {cairo_move_to(cr,x,py);start=x;} else cairo_line_to(cr,x,py);
			cairo_line_to(cr,x+step,py);
			last=x+step;run=TRUE;
		}
	}
}
static void draw_load(cairo_t *cr,int w) {
	PangoLayout *l=pango_cairo_create_layout(cr);
	draw_strip(cr,l,"CPU",cpu_text,cpu_history,95,0,w);
	draw_strip(cr,l,"RAM",ram_text,ram_history,90,STRIP_HEAD+STRIP_HEIGHT+STRIP_AXIS+STRIP_GAP,w);
	g_object_unref(l);
}

/* ---------- Calendar ---------- */
static void corners(cairo_t *cr,double x,double y,double w,double h,double arm) {
	cairo_move_to(cr,x,y+arm);cairo_line_to(cr,x,y);cairo_line_to(cr,x+arm,y);
	cairo_move_to(cr,x+w-arm,y);cairo_line_to(cr,x+w,y);cairo_line_to(cr,x+w,y+arm);
	cairo_move_to(cr,x+w,y+h-arm);cairo_line_to(cr,x+w,y+h);cairo_line_to(cr,x+w-arm,y+h);
	cairo_move_to(cr,x+arm,y+h);cairo_line_to(cr,x,y+h);cairo_line_to(cr,x,y+h-arm);
}
static void draw_calendar(cairo_t *cr,int w) {
	static const char *const week[]={"Mo","Tu","We","Th","Fr","Sa","Su"};
	PangoLayout *l=pango_cairo_create_layout(cr);
	double cw=w/7.;
	for(int i=0;i<7;i++)
		text_at(cr,l,week[i],cw*i+cw/2,0,9,PANGO_WEIGHT_SEMIBOLD,quiet_ink(i>4?.37:.13),.5);
	for(int i=0;i<42;i++) {
		int day=month_cells[i];
		if(!day) continue;
		double x=(i%7)*cw,y=WEEK_ROW+(i/7)*DAY_ROW;
		char label[4];g_snprintf(label,sizeof label,"%d",ABS(day));
		gboolean today=i==month_today;
		text_at(cr,l,label,x+cw/2,y+3,11,today?PANGO_WEIGHT_BOLD:PANGO_WEIGHT_MEDIUM,
			day<0?quiet_ink(.63):today?shell.text:shell.header_ink,.5);
		if(today) {
			corners(cr,floor(x+3)+.5,floor(y)+.5,floor(cw-6),20,4);
			ink(cr,shell.focus,1);cairo_set_line_width(cr,1.2);cairo_stroke(cr);
		}
	}
	g_object_unref(l);
}

static void draw_canvas(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer unused) {
	(void)area;(void)h;(void)unused;
	if(kind==READOUT_BOARD_CALENDAR) draw_calendar(cr,w); else draw_load(cr,w);
}
static void draw_keys(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer unused) {
	(void)area;(void)h;(void)unused;
	readout_board_guide_draw(cr,w,kind==READOUT_BOARD_CALENDAR);
}

/* ---------- state changes ---------- */
static void describe(void) {
	if(kind==READOUT_BOARD_CALENDAR) {
		g_autofree char *name=g_strdup_printf("Calendar, %s",month_title);
		gtk_accessible_update_property(GTK_ACCESSIBLE(canvas),GTK_ACCESSIBLE_PROPERTY_LABEL,name,
			GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"A and D change the month",-1);
	} else {
		g_autofree char *text=g_strdup_printf("CPU %s. RAM %s.",cpu_text,ram_text);
		gtk_accessible_update_property(GTK_ACCESSIBLE(canvas),GTK_ACCESSIBLE_PROPERTY_LABEL,"CPU and memory history",
			GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,text,-1);
	}
}
static void load_month(void) {
	month_today=panelCalendarPage(month_offset,month_cells,month_title,sizeof month_title);
	if(kind!=READOUT_BOARD_CALENDAR) return;
	gtk_label_set_text(GTK_LABEL(title),month_title);
	describe();
	gtk_widget_queue_draw(canvas);
}
static void place(void) {
	if(!pane) return;
	int width=MIN(kind==READOUT_BOARD_CALENDAR?CALENDAR_WIDTH:LOAD_WIDTH,MAX(1,output_width-24));
	int anchor=anchors[kind];
	if(anchor<0) anchor=output_width/2;
	int left=CLAMP(anchor-width/2,12,MAX(12,output_width-width-12));
	unfold_anchor_x=anchor-left;
	gtk_widget_set_size_request(pane,width,-1);
	gtk_widget_set_margin_start(pane,left);
	gtk_widget_set_margin_bottom(pane,board_bottom);
}
static void show_kind(void) {
	gboolean calendar=kind==READOUT_BOARD_CALENDAR;
	gtk_label_set_text(GTK_LABEL(title),calendar?month_title:"Load");
	gtk_label_set_text(GTK_LABEL(meta),calendar?"":"last 60 s · 1 sample/s");
	gtk_widget_set_visible(meta,!calendar);
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(canvas),calendar?WEEK_ROW+6*DAY_ROW:
		2*(STRIP_HEAD+STRIP_HEIGHT+STRIP_AXIS)+STRIP_GAP);
	describe();
	place();
	gtk_widget_queue_draw(canvas);
	gtk_widget_queue_draw(keys_area);
}

static gboolean unfold_tick(GtkWidget *w,GdkFrameClock *clock,gpointer data) {
	(void)w;(void)data;
	overlay_unfold_advance(&unfold,gdk_frame_clock_get_frame_time(clock),motion_on());
	gtk_widget_queue_draw(pane);
	if(unfold.progress!=unfold.target) return G_SOURCE_CONTINUE;
	if(unfold.progress==0. && !open) gtk_widget_set_visible(pane,FALSE);
	tick_id=0;
	return G_SOURCE_REMOVE;
}
static void run_unfold(gboolean opening) {
	overlay_unfold_start(&unfold,opening);
	if(!motion_on()) {
		unfold.progress=unfold.target;
		if(tick_id) gtk_widget_remove_tick_callback(pane,tick_id);
		tick_id=0;
		if(!opening) gtk_widget_set_visible(pane,FALSE);
		gtk_widget_queue_draw(pane);
		return;
	}
	if(!tick_id) tick_id=gtk_widget_add_tick_callback(pane,unfold_tick,NULL,NULL);
}

static gboolean pane_key(GtkEventControllerKey *keys,guint key,guint code,GdkModifierType mods,gpointer unused) {
	(void)keys;(void)code;(void)unused;
	if(!open || (mods&(GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK|GDK_META_MASK))) return FALSE;
	guint lower=gdk_keyval_to_lower(key);
	if(key==GDK_KEY_Escape) {readout_board_close();return TRUE;}
	if(kind!=READOUT_BOARD_CALENDAR) return FALSE;
	// A / D step one month and redraw at once, without a slide.
	if(lower==GDK_KEY_a || key==GDK_KEY_Left) {month_offset--;load_month();return TRUE;}
	if(lower==GDK_KEY_d || key==GDK_KEY_Right) {month_offset++;load_month();return TRUE;}
	return FALSE;
}

/* ---------- public ---------- */
void readout_board_init(GtkOverlay *root,void (*region)(void)) {
	on_region=region;
	for(int i=0;i<HISTORY;i++) cpu_history[i]=ram_history[i]=-1;
	pane=g_object_new(READOUT_TYPE_FRAME,NULL);
	GtkWidget *stack=gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(stack),analog_glass_new());
	GtkWidget *body=gtk_box_new(GTK_ORIENTATION_VERTICAL,8);
	gtk_widget_add_css_class(body,"notification-content");
	gtk_overlay_add_overlay(GTK_OVERLAY(stack),body);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(stack),body,TRUE);
	GtkWidget *head=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	title=gtk_label_new("");
	gtk_widget_add_css_class(title,"notification-title");
	gtk_widget_add_css_class(title,"shell-system-title");
	gtk_label_set_xalign(GTK_LABEL(title),0);
	gtk_widget_set_hexpand(title,TRUE);
	gtk_box_append(GTK_BOX(head),title);
	meta=gtk_label_new("");
	gtk_widget_add_css_class(meta,"notification-meta");
	gtk_box_append(GTK_BOX(head),meta);
	gtk_box_append(GTK_BOX(body),head);
	canvas=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(canvas),draw_canvas,NULL,NULL);
	gtk_widget_set_focusable(canvas,TRUE);
	gtk_box_append(GTK_BOX(body),canvas);
	keys_area=gtk_drawing_area_new();
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(keys_area),20);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(keys_area),draw_keys,NULL,NULL);
	gtk_widget_set_can_target(keys_area,FALSE);
	gtk_box_append(GTK_BOX(body),keys_area);
	READOUT_FRAME(pane)->child=stack;
	gtk_widget_set_parent(stack,pane);
	gtk_widget_set_halign(pane,GTK_ALIGN_START);
	gtk_widget_set_valign(pane,GTK_ALIGN_END);
	GtkEventController *keys=gtk_event_controller_key_new();
	gtk_event_controller_set_propagation_phase(keys,GTK_PHASE_CAPTURE);
	g_signal_connect(keys,"key-pressed",G_CALLBACK(pane_key),NULL);
	gtk_widget_add_controller(pane,keys);
	gtk_widget_set_visible(pane,FALSE);
	gtk_overlay_add_overlay(root,pane);
}

GtkWidget *readout_board_widget(void) {return pane;}
enum readout_board_kind readout_board_shown(void) {return pane && open?kind:READOUT_BOARD_NONE;}

void readout_board_open(enum readout_board_kind next) {
	if(!pane || next==READOUT_BOARD_NONE) return;
	gboolean fresh=!open || kind!=next;
	if(!fresh) return;
	// Switching boards projects the new one from its own opener.
	if(open) unfold.progress=0.;
	kind=next;
	open=TRUE;
	if(kind==READOUT_BOARD_CALENDAR) {month_offset=0;load_month();}
	show_kind();
	gtk_widget_set_can_target(pane,TRUE);
	gtk_widget_set_visible(pane,TRUE);
	run_unfold(TRUE);
	gtk_widget_grab_focus(canvas);
	if(on_region) on_region();
}

gboolean readout_board_close(void) {
	if(!pane || !open) return FALSE;
	open=FALSE;
	// Input is released at once; the fold-back plays without it.
	gtk_widget_set_can_target(pane,FALSE);
	if(unfold.progress==0.) {
		if(tick_id) gtk_widget_remove_tick_callback(pane,tick_id);
		tick_id=0;
		gtk_widget_set_visible(pane,FALSE);
	} else run_unfold(FALSE);
	if(on_region) on_region();
	return TRUE;
}

void readout_board_layout(int width,int bottom,int load_anchor,int calendar_anchor) {
	output_width=width;board_bottom=bottom;
	anchors[READOUT_BOARD_LOAD]=load_anchor;
	anchors[READOUT_BOARD_CALENDAR]=calendar_anchor;
	place();
}

struct readout_post { double cpu[HISTORY],ram[HISTORY]; char cpu_text[64],ram_text[64],day[48]; };
static gboolean apply_post(gpointer data) {
	struct readout_post *p=data;
	memcpy(cpu_history,p->cpu,sizeof cpu_history);
	memcpy(ram_history,p->ram,sizeof ram_history);
	g_strlcpy(cpu_text,p->cpu_text,sizeof cpu_text);
	g_strlcpy(ram_text,p->ram_text,sizeof ram_text);
	gboolean new_day=strcmp(day_text,p->day)!=0;
	g_strlcpy(day_text,p->day,sizeof day_text);
	home_dock_readout_day(day_text);
	load_bay_history(cpu_history,ram_history,cpu_text,ram_text);
	if(!pane) return G_SOURCE_REMOVE;
	// Only the open board repaints, once per sample: the line steps once.
	if(open && kind==READOUT_BOARD_LOAD) {describe();gtk_widget_queue_draw(canvas);}
	if(open && kind==READOUT_BOARD_CALENDAR && new_day) load_month();
	return G_SOURCE_REMOVE;
}
void readout_board_post(const double *cpu,const double *ram,int n,
		const char *cpu_summary,const char *ram_summary,const char *day) {
	struct readout_post *p=g_new(struct readout_post,1);
	for(int i=0;i<HISTORY;i++) {
		int j=i-(HISTORY-CLAMP(n,0,HISTORY));
		p->cpu[i]=j>=0?cpu[j]:-1;
		p->ram[i]=j>=0?ram[j]:-1;
	}
	g_strlcpy(p->cpu_text,cpu_summary?cpu_summary:"",sizeof p->cpu_text);
	g_strlcpy(p->ram_text,ram_summary?ram_summary:"",sizeof p->ram_text);
	g_strlcpy(p->day,day?day:"",sizeof p->day);
	g_idle_add_full(G_PRIORITY_DEFAULT,apply_post,p,g_free);
}
