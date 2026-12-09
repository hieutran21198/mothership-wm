//go:build linux && cgo && panel

#include "load-bay.h"
#include "analog-button.h"
#include "home-panel.h"
#include "map-guide.h"
#include "map_hud.h"
#include "shell-type.h"
#include "../../internal/shellpaint/paint.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern void panelLoadBayView(int mode,int sort);
extern void panelLoadBayTerminal(void);
extern void panelLoadBayOpened(void);

// The Comms case, mirrored: the flange is on the outer right edge.
enum { CASE_FLANGE=32, CASE_EDGE=14, CASE_FOOT=16, ROW_H=28, HISTORY=60,
	STRIP_H=30, STRIPS_H=78, OPEN_MS=220, CLOSE_MS=180, MOVE_MS=160 };
enum { MODE_APPS, MODE_PROCESSES };
enum { SORT_CPU, SORT_RAM };

struct row {
	char id[48],name[96],sub[24],owner[64],node[64];
	char kind; // a app, s shell, y system
	double cpu;
	guint64 ram;
	int count;
	double from,to;
	gint64 moved;
};

static GtkWidget *slide,*pane,*content,*head,*close_button,*strips,*apps_button,*procs_button,
	*cpu_button,*ram_button,*list,*guide,*selection_label,*selection_hint,*terminal_button;
static void (*on_closed)(void),(*on_region)(void),(*on_keys)(gboolean);
// A pinned bay stays open in Home; Esc hands the keys back instead of closing.
static gboolean shown,pinned;
static volatile gint sampling;
static double progress,from_progress;
static gint64 slide_started;
static guint slide_tick,move_tick;
static int bay_x,bay_y,bay_w,bay_h;
static int mode=MODE_APPS,sort_key=SORT_CPU,count_apps,count_processes,scroll;
static GArray *rows;
static char selected[48];
static double cpu_history[HISTORY],ram_history[HISTORY];
static char cpu_text[64]="Now — · Peak — · Avg —",ram_text[64]="Now — · Peak —";

static gboolean motion_on(void) {
	gboolean allowed=TRUE;
	if(pane) g_object_get(gtk_widget_get_settings(pane),"gtk-enable-animations",&allowed,NULL);
	return allowed;
}
static double ease(double k) {k=CLAMP(k,0.,1.);return k<.5?2*k*k:1-pow(-2*k+2,2)/2;}

/* ---------- slide container ---------- */
typedef struct { GtkWidget parent; } LoadSlide;
typedef struct { GtkWidgetClass parent; } LoadSlideClass;
G_DEFINE_TYPE(LoadSlide,load_slide,GTK_TYPE_WIDGET)
static void load_slide_dispose(GObject *object) {
	GtkWidget *child=gtk_widget_get_first_child(GTK_WIDGET(object));
	if(child) gtk_widget_unparent(child);
	G_OBJECT_CLASS(load_slide_parent_class)->dispose(object);
}
static void load_slide_measure(GtkWidget *w,GtkOrientation o,int for_size,int *min,int *nat,int *minb,int *natb) {
	gtk_widget_measure(gtk_widget_get_first_child(w),o,for_size,min,nat,minb,natb);
}
// The case slides in from the right edge of the opening.
static void load_slide_allocate(GtkWidget *w,int width,int height,int baseline) {
	GskTransform *at=NULL;
	if(progress<1.) at=gsk_transform_translate(NULL,&GRAPHENE_POINT_INIT(round(width*(1.-ease(progress))),0));
	gtk_widget_allocate(gtk_widget_get_first_child(w),width,height,baseline,at);
}
static void load_slide_snapshot(GtkWidget *w,GtkSnapshot *s) {
	gtk_widget_snapshot_child(w,gtk_widget_get_first_child(w),s);
}
static void load_slide_class_init(LoadSlideClass *k) {
	G_OBJECT_CLASS(k)->dispose=load_slide_dispose;
	GtkWidgetClass *wk=GTK_WIDGET_CLASS(k);
	wk->measure=load_slide_measure;
	wk->size_allocate=load_slide_allocate;
	wk->snapshot=load_slide_snapshot;
}
static void load_slide_init(LoadSlide *self) {gtk_widget_set_overflow(GTK_WIDGET(self),GTK_OVERFLOW_HIDDEN);}

/* ---------- case surface ---------- */
static void glass_shape(cairo_t *cr,double x,double y,double w,double h,double cut) {
	cairo_move_to(cr,x,y);
	cairo_line_to(cr,x+w-cut,y);
	cairo_line_to(cr,x+w,y+cut);
	cairo_line_to(cr,x+w,y+h);
	cairo_line_to(cr,x+cut,y+h);
	cairo_line_to(cr,x,y+h-cut);
	cairo_close_path(cr);
}
static void draw_surface(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer unused) {
	(void)unused;
	if(shell.machined) {
		double crown=46;
		graphene_rect_t r;
		if(head && gtk_widget_compute_bounds(head,GTK_WIDGET(area),&r)) crown=r.origin.y+r.size.height+4;
		if(w<CASE_FLANGE+CASE_EDGE+60 || h<crown+CASE_FOOT+40) return;
		// Comms' plate mirrored: the large cut faces the fleet on the left.
		const struct shell_point plate[]={{22,0},{w-12,0},{w,12},{w,h-12},{w-12,h},{12,h},{0,h-12},{0,22}};
		shell_metal(cr,plate,G_N_ELEMENTS(plate),NULL,0,shell.metal,0,0);
		shell_fastener(cr,w-21,crown*.5,4.6,TRUE);
		const double slot=MIN(130,(h-crown)*.26),gx=w-23;
		struct shell_point grip[8],display[8];
		shell_octagon(grip,gx,crown+18,13,slot,4);
		shell_well(cr,grip,8,shell_mix(shell.metal,SHELL_BLACK,.4),TRUE,TRUE);
		cairo_save(cr);
		shell_contour(cr,grip,8,1);
		cairo_clip(cr);
		shell_ink(cr,shell_mix(shell.metal,SHELL_BLACK,.66),1);
		for(int j=0;j*3<slot;j++) for(int i=0;i<4;i++)
			cairo_rectangle(cr,gx+1.5+i*3+(j%2?1.5:0),crown+19.5+j*3,1.4,1.4);
		cairo_fill(cr);
		cairo_restore(cr);
		shell_fastener(cr,w-16,h-17,3.8,TRUE);
		shell_octagon(display,CASE_EDGE,crown,w-CASE_FLANGE-CASE_EDGE,h-crown-CASE_FOOT,11);
		shell_well(cr,display,8,shell.glass,FALSE,TRUE);
		return;
	}
	const double cut=16;
	if(MIN(w,h)<2*cut) return;
	cairo_pattern_t *fill=cairo_pattern_create_linear(w*.88,0,w*.15,h);
	shell_stop(fill,0,shell.header,.98);
	shell_stop(fill,.47,shell.glass,.98);
	shell_stop(fill,1,shell.well,.98);
	glass_shape(cr,0,0,w,h,cut);
	cairo_set_source(cr,fill);cairo_fill(cr);cairo_pattern_destroy(fill);
	cairo_pattern_t *seam=cairo_pattern_create_linear(w,0,0,h);
	shell_stop(seam,0,shell.member_edge,.94);
	shell_stop(seam,.44,shell.header,.86);
	shell_stop(seam,1,shell.edge,.82);
	glass_shape(cr,.5,.5,w-1,h-1,cut-(2-sqrt(2))*.5);
	cairo_set_source(cr,seam);cairo_set_line_width(cr,1);cairo_stroke(cr);
	cairo_pattern_destroy(seam);
}

/* ---------- text ---------- */
static unsigned quiet(double fade) {return shell_mix(shell.text,shell.glass,fade);}
static int text_at(cairo_t *cr,PangoLayout *l,const char *s,double x,double y,double size,
		PangoWeight weight,unsigned rgb,double alpha,double anchor) {
	PangoFontDescription *f=shell_font_description(NULL,size,weight);
	pango_layout_set_font_description(l,f);pango_font_description_free(f);
	pango_layout_set_text(l,s,-1);
	int w;pango_layout_get_pixel_size(l,&w,NULL);
	shell_ink(cr,rgb,alpha);
	cairo_move_to(cr,x-w*anchor,y);
	pango_cairo_show_layout(cr,l);
	return w;
}
// Ellipsizes text to max px.
static int text_fit(cairo_t *cr,PangoLayout *l,const char *s,double x,double y,double size,
		PangoWeight weight,unsigned rgb,double max) {
	PangoFontDescription *f=shell_font_description(NULL,size,weight);
	pango_layout_set_font_description(l,f);pango_font_description_free(f);
	pango_layout_set_text(l,s,-1);
	pango_layout_set_width(l,(int)(MAX(1,max)*PANGO_SCALE));
	pango_layout_set_ellipsize(l,PANGO_ELLIPSIZE_END);
	int w;pango_layout_get_pixel_size(l,&w,NULL);
	shell_ink(cr,rgb,1);
	cairo_move_to(cr,x,y);
	pango_cairo_show_layout(cr,l);
	pango_layout_set_width(l,-1);
	pango_layout_set_ellipsize(l,PANGO_ELLIPSIZE_NONE);
	return w;
}
static void format_ram(char *out,size_t n,guint64 bytes) {
	if(bytes>=(1ull<<30)) g_snprintf(out,n,"%.1f GiB",bytes/(double)(1ull<<30));
	else g_snprintf(out,n,"%d MiB",(int)round(bytes/(double)(1ull<<20)));
}
static void format_cpu(char *out,size_t n,double cpu) {
	if(cpu<.1) g_strlcpy(out,"<0.1%",n); else g_snprintf(out,n,"%.1f%%",cpu);
}

/* ---------- strips ---------- */
static void strip(cairo_t *cr,PangoLayout *l,double x,double w,const char *label,const char *now,
		const char *summary,const double *v,double warn) {
	text_at(cr,l,label,x,0,9,PANGO_WEIGHT_SEMIBOLD,quiet(.3),1,0);
	text_at(cr,l,now,x+w,-1,11,PANGO_WEIGHT_SEMIBOLD,shell.text,1,1);
	const double top=15,step=w/HISTORY;
	const unsigned trace=shell_mix(shell.focus,shell.edge,.6);
	shell_ink(cr,shell.text,.06);cairo_rectangle(cr,x,top,w,STRIP_H);cairo_fill(cr);
	cairo_save(cr);
	shell_ink(cr,shell.warn,.5);cairo_set_line_width(cr,1);
	cairo_set_dash(cr,(double[]){3,3},2,0);
	double wy=floor(top+STRIP_H*(1-warn/100.))+.5;
	cairo_move_to(cr,x,wy);cairo_line_to(cr,x+w,wy);cairo_stroke(cr);
	cairo_restore(cr);
	// Each run of known samples is one stepped path; a missing sample is a gap.
	gboolean run=FALSE;
	cairo_new_path(cr);
	for(int i=0;i<HISTORY;i++) {
		if(v[i]<0) {run=FALSE;continue;}
		double px=x+i*step,py=top+STRIP_H*(1-CLAMP(v[i],0.,100.)/100.);
		if(!run) cairo_move_to(cr,px,py); else cairo_line_to(cr,px,py);
		cairo_line_to(cr,px+step,py);
		run=TRUE;
	}
	shell_ink(cr,trace,1);cairo_set_line_width(cr,1.2);cairo_stroke(cr);
	text_at(cr,l,"60 s",x,top+STRIP_H+3,8,PANGO_WEIGHT_MEDIUM,quiet(.45),1,0);
	text_at(cr,l,"now",x+w,top+STRIP_H+3,8,PANGO_WEIGHT_MEDIUM,quiet(.45),1,1);
	text_at(cr,l,summary,x,top+STRIP_H+16,9,PANGO_WEIGHT_MEDIUM,quiet(.25),1,0);
}
// "Now 12% · Peak 48% · Avg 20%" → "12%" and "Peak 48% · Avg 20%".
static void split_summary(const char *text,char *now,size_t n,const char **rest) {
	const char *dot=strstr(text," · ");
	const char *start=g_str_has_prefix(text,"Now ")?text+4:text;
	size_t len=dot?(size_t)(dot-start):strlen(start);
	g_strlcpy(now,start,MIN(n,len+1));
	*rest=dot?dot+strlen(" · "):"";
}
static void draw_strips(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer unused) {
	(void)area;(void)h;(void)unused;
	PangoLayout *l=pango_cairo_create_layout(cr);
	const double sw=(w-16)/2.;
	char cpu_now[24],ram_now[24];const char *cpu_rest,*ram_rest;
	split_summary(cpu_text,cpu_now,sizeof cpu_now,&cpu_rest);
	split_summary(ram_text,ram_now,sizeof ram_now,&ram_rest);
	strip(cr,l,0,sw,"CPU",cpu_now,cpu_rest,cpu_history,95);
	strip(cr,l,sw+16,sw,"RAM",ram_now,ram_rest,ram_history,90);
	g_object_unref(l);
}

/* ---------- list ---------- */
static struct row *row_at(guint i) {return &g_array_index(rows,struct row,i);}
static int selected_index(void) {
	for(guint i=0;rows && i<rows->len;i++) if(strcmp(row_at(i)->id,selected)==0) return (int)i;
	return -1;
}
static int visible_rows(void) {
	int h=list?gtk_widget_get_height(list):0;
	return MAX(1,(h-18)/ROW_H);
}
static double row_position(const struct row *r,gint64 now) {
	double k=r->moved?(now-r->moved)/(MOVE_MS*1000.):1.;
	return r->from+(r->to-r->from)*ease(k);
}
static void clamp_scroll(void) {
	int n=rows?(int)rows->len:0,vis=visible_rows(),sel=selected_index();
	if(sel>=0) {if(sel<scroll) scroll=sel; if(sel>=scroll+vis) scroll=sel-vis+1;}
	scroll=CLAMP(scroll,0,MAX(0,n-vis));
}
static void draw_list(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer unused) {
	(void)area;(void)unused;
	PangoLayout *l=pango_cairo_create_layout(cr);
	const double R=w-8,col_ram=R,col_cpu=R-62,col_node=R-186,bar=44;
	const unsigned head_ink=quiet(.5);
	text_at(cr,l,"#",0,0,9,PANGO_WEIGHT_SEMIBOLD,head_ink,1,0);
	text_at(cr,l,"NAME",38,0,9,PANGO_WEIGHT_SEMIBOLD,head_ink,1,0);
	text_at(cr,l,mode==MODE_APPS?"NODE":"APP",col_node,0,9,PANGO_WEIGHT_SEMIBOLD,head_ink,1,0);
	text_at(cr,l,sort_key==SORT_CPU?"CPU ▾":"CPU",col_cpu,0,9,PANGO_WEIGHT_BOLD,sort_key==SORT_CPU?shell.accent:head_ink,1,1);
	text_at(cr,l,sort_key==SORT_RAM?"RAM ▾":"RAM",col_ram,0,9,PANGO_WEIGHT_BOLD,sort_key==SORT_RAM?shell.accent:head_ink,1,1);
	const double top=18;
	int n=rows?(int)rows->len:0;
	if(!n) {
		text_at(cr,l,"Reading processes…",38,top+8,12,PANGO_WEIGHT_MEDIUM,quiet(.4),1,0);
		g_object_unref(l);
		return;
	}
	double max_cpu=.1,max_ram=1;
	for(int i=0;i<n;i++) {max_cpu=MAX(max_cpu,row_at(i)->cpu);max_ram=MAX(max_ram,(double)row_at(i)->ram);}
	gint64 now=g_get_monotonic_time();
	cairo_save(cr);
	cairo_rectangle(cr,-8,top,w+8,h-top);cairo_clip(cr);
	for(int i=0;i<n;i++) {
		struct row *r=row_at(i);
		double y=top+(row_position(r,now)-scroll)*ROW_H;
		if(y<top-ROW_H || y>h) continue;
		gboolean sel=strcmp(r->id,selected)==0,muted=r->kind!='a';
		if(sel) {
			// Analog item highlight: a tint and four small separated corners.
			shell_ink(cr,shell.accent,.14);cairo_rectangle(cr,-6,y+1,w-6+6,ROW_H-2);cairo_fill(cr);
			shell_ink(cr,shell.accent,1);cairo_set_line_width(cr,1);
			double x0=-5.5,y0=y+1.5,x1=w-6.5,y1=y+ROW_H-1.5,a=4;
			cairo_move_to(cr,x0,y0+a);cairo_line_to(cr,x0+a,y0);
			cairo_move_to(cr,x1-a,y0);cairo_line_to(cr,x1,y0+a);
			cairo_move_to(cr,x1,y1-a);cairo_line_to(cr,x1-a,y1);
			cairo_move_to(cr,x0+a,y1);cairo_line_to(cr,x0,y1-a);
			cairo_stroke(cr);
		}
		char rank[8];g_snprintf(rank,sizeof rank,"%d",i+1);
		text_at(cr,l,rank,0,y+8,10,PANGO_WEIGHT_SEMIBOLD,quiet(.5),1,0);
		struct shell_point tile[8];
		shell_octagon(tile,16,y+6,16,16,3);
		shell_contour(cr,tile,8,.5);
		shell_ink(cr,r->kind=='a'?shell_mix(shell.glass,shell.focus,.25):shell_mix(shell.glass,shell.text,.1),1);cairo_fill(cr);
		char initial[8]={0};
		gunichar c=g_unichar_toupper(g_utf8_get_char_validated(r->name,-1));
		if(c!=(gunichar)-1 && c!=(gunichar)-2) g_unichar_to_utf8(c,initial);
		text_at(cr,l,initial,24,y+8,9,PANGO_WEIGHT_BOLD,muted?quiet(.35):shell.text,1,.5);
		double sub_w=r->sub[0]?34:0;
		int nw=text_fit(cr,l,r->name,38,y+6,12,PANGO_WEIGHT_SEMIBOLD,muted?quiet(.25):shell.text,col_node-38-10-sub_w);
		if(r->sub[0]) text_at(cr,l,r->sub,38+nw+6,y+8,9,PANGO_WEIGHT_MEDIUM,quiet(.5),1,0);
		const char *owner=mode==MODE_APPS?r->node:r->owner;
		if(mode==MODE_APPS && r->kind=='a') {
			gboolean inbox=strcmp(owner,"Inbox")==0;
			unsigned chip=inbox?shell.warn:shell.focus;
			PangoFontDescription *f=shell_font_description(NULL,10,PANGO_WEIGHT_SEMIBOLD);
			pango_layout_set_font_description(l,f);pango_font_description_free(f);
			pango_layout_set_text(l,owner,-1);
			int tw;pango_layout_get_pixel_size(l,&tw,NULL);
			double cw=MIN(tw+12,col_cpu-bar-8-col_node);
			struct shell_point box[8];
			shell_octagon(box,col_node,y+6,cw,16,3);
			shell_contour(cr,box,8,.5);
			shell_ink(cr,chip,.7);cairo_set_line_width(cr,1);cairo_stroke(cr);
			text_fit(cr,l,owner,col_node+6,y+7,10,PANGO_WEIGHT_SEMIBOLD,chip,cw-12);
		} else text_fit(cr,l,owner,col_node,y+8,10,PANGO_WEIGHT_MEDIUM,quiet(.4),col_cpu-bar-8-col_node);
		char cpu[16],ram[24];
		format_cpu(cpu,sizeof cpu,r->cpu);format_ram(ram,sizeof ram,r->ram);
		text_at(cr,l,cpu,col_cpu,y+6,11,PANGO_WEIGHT_SEMIBOLD,sort_key==SORT_CPU?shell.text:quiet(.2),1,1);
		text_at(cr,l,ram,col_ram,y+6,11,PANGO_WEIGHT_SEMIBOLD,sort_key==SORT_RAM?shell.text:quiet(.2),1,1);
		// Micro bars relative to the largest row in each column.
		double fc=r->cpu/max_cpu,fr=r->ram/max_ram;
		shell_ink(cr,shell.text,.1);
		cairo_rectangle(cr,col_cpu-bar,y+22,bar,2);cairo_rectangle(cr,col_ram-bar,y+22,bar,2);cairo_fill(cr);
		shell_ink(cr,sort_key==SORT_CPU?shell.accent:shell.focus,sort_key==SORT_CPU?1:.6);
		cairo_rectangle(cr,col_cpu-bar,y+22,MAX(1,bar*fc),2);cairo_fill(cr);
		shell_ink(cr,sort_key==SORT_RAM?shell.accent:shell.focus,sort_key==SORT_RAM?1:.6);
		cairo_rectangle(cr,col_ram-bar,y+22,MAX(1,bar*fr),2);cairo_fill(cr);
	}
	cairo_restore(cr);
	int vis=visible_rows();
	if(n>vis) {
		double th=vis*ROW_H;
		shell_ink(cr,shell.text,.1);cairo_rectangle(cr,w-2,top,2,th);cairo_fill(cr);
		shell_ink(cr,shell.text,.45);cairo_rectangle(cr,w-2,top+th*scroll/n,2,MAX(6,th*vis/n));cairo_fill(cr);
	}
	g_object_unref(l);
}
static void draw_guide(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer unused) {
	(void)area;(void)h;(void)unused;
	load_bay_guide_draw(cr,w-64,mode==MODE_APPS);
	int n=rows?(int)rows->len:0,vis=visible_rows();
	if(!n) return;
	char counter[48];g_snprintf(counter,sizeof counter,"%d–%d of %d",scroll+1,MIN(n,scroll+vis),n);
	PangoLayout *l=pango_cairo_create_layout(cr);
	text_at(cr,l,counter,w,3,9,PANGO_WEIGHT_MEDIUM,quiet(.45),1,1);
	g_object_unref(l);
}

/* ---------- state ---------- */
static void describe(void) {
	int i=selected_index();
	g_autofree char *text=NULL;
	if(i>=0) {
		struct row *r=row_at(i);
		char cpu[16],ram[24];format_cpu(cpu,sizeof cpu,r->cpu);format_ram(ram,sizeof ram,r->ram);
		const char *owner=mode==MODE_APPS?r->node:r->owner;
		if(mode==MODE_APPS) text=g_strdup_printf("%s, %s, CPU %s, RAM %s, %d process%s",r->name,owner,cpu,ram,r->count,r->count==1?"":"es");
		else text=g_strdup_printf("%s, PID %s, %s, CPU %s, RAM %s",r->name,r->sub,owner,cpu,ram);
		g_autofree char *line=mode==MODE_APPS && r->count>1?g_strdup_printf("%s · %d processes",r->name,r->count):
			mode==MODE_PROCESSES?g_strdup_printf("%s · PID %s",r->name,r->sub):g_strdup(r->name);
		gtk_label_set_text(GTK_LABEL(selection_label),line);
	} else {
		text=g_strdup_printf("%d %s, sorted by %s",mode==MODE_APPS?count_apps:count_processes,
			mode==MODE_APPS?"apps":"processes",sort_key==SORT_CPU?"CPU":"RAM");
		gtk_label_set_text(GTK_LABEL(selection_label),"No row selected");
	}
	gtk_accessible_update_property(GTK_ACCESSIBLE(list),GTK_ACCESSIBLE_PROPERTY_LABEL,"Load list",
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,text,-1);
	g_autofree char *desc=g_strdup_printf("CPU %s. RAM %s.",cpu_text,ram_text);
	gtk_accessible_update_property(GTK_ACCESSIBLE(strips),GTK_ACCESSIBLE_PROPERTY_LABEL,"Load",
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,desc,-1);
}
static void sync_buttons(void) {
	g_autofree char *apps=g_strdup_printf("Apps %d",count_apps);
	g_autofree char *procs=g_strdup_printf("Processes %d",count_processes);
	analog_button_label(apps_button,apps);
	analog_button_label(procs_button,procs);
	analog_button_on(apps_button,mode==MODE_APPS);
	analog_button_on(procs_button,mode==MODE_PROCESSES);
	analog_button_on(cpu_button,sort_key==SORT_CPU);
	analog_button_on(ram_button,sort_key==SORT_RAM);
}
static gboolean move_step(GtkWidget *w,GdkFrameClock *clock,gpointer data) {
	(void)w;(void)clock;(void)data;
	gtk_widget_queue_draw(list);
	gint64 now=g_get_monotonic_time();
	for(guint i=0;rows && i<rows->len;i++)
		if(row_at(i)->moved && now-row_at(i)->moved<MOVE_MS*1000) return G_SOURCE_CONTINUE;
	move_tick=0;
	return G_SOURCE_REMOVE;
}
static void redraw(void) {
	clamp_scroll();
	describe();
	gtk_widget_queue_draw(list);
	gtk_widget_queue_draw(guide);
}
// Marks the selected app's ship on the fleet, without Detail or Connect.
static void locate(void) {
	int i=selected_index();
	if(i<0) return;
	struct row *r=row_at(i);
	if(r->kind=='a' && r->node[0] && strcmp(r->node,"Inbox")!=0) map_hud_mark_contact(r->node);
}
static void select_index(int i) {
	int n=rows?(int)rows->len:0;
	if(!n) return;
	i=CLAMP(i,0,n-1);
	g_strlcpy(selected,row_at(i)->id,sizeof selected);
	redraw();
	locate();
}
static void set_view(int next_mode,int next_sort) {
	gboolean mode_changed=next_mode!=mode;
	mode=next_mode;sort_key=next_sort;
	if(mode_changed) {selected[0]=0;scroll=0;g_array_set_size(rows,0);}
	sync_buttons();
	redraw();
	panelLoadBayView(mode,sort_key);
}

/* ---------- input ---------- */
static void view_clicked(GtkButton *button,gpointer data) {
	(void)button;
	int v=GPOINTER_TO_INT(data);
	if(v<2) set_view(v,sort_key); else set_view(mode,v-2);
}
static void terminal_clicked(GtkButton *button,gpointer unused) {(void)button;(void)unused;panelLoadBayTerminal();}
static void close_clicked(GtkButton *button,gpointer unused) {(void)button;(void)unused;load_bay_close();}
static void list_pressed(GtkGestureClick *click,int count,double x,double y,gpointer unused) {
	(void)click;(void)count;(void)x;(void)unused;
	if(on_keys) on_keys(TRUE);
	gtk_widget_grab_focus(list);
	if(y<18 || !rows || !rows->len) return;
	int i=scroll+(int)((y-18)/ROW_H);
	if(i>=(int)rows->len) return;
	if(strcmp(row_at(i)->id,selected)==0) {selected[0]=0;redraw();}
	else select_index(i);
}
static gboolean list_scrolled(GtkEventControllerScroll *s,double dx,double dy,gpointer unused) {
	(void)s;(void)dx;(void)unused;
	int n=rows?(int)rows->len:0;
	scroll=CLAMP(scroll+(dy>0?1:dy<0?-1:0),0,MAX(0,n-visible_rows()));
	gtk_widget_queue_draw(list);gtk_widget_queue_draw(guide);
	return TRUE;
}
static gboolean pane_key(GtkEventControllerKey *keys,guint key,guint code,GdkModifierType mods,gpointer unused) {
	(void)keys;(void)code;(void)unused;
	if(!shown || (mods&(GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK|GDK_META_MASK))) return FALSE;
	guint lower=gdk_keyval_to_lower(key);
	if(key==GDK_KEY_Escape) {
		if(selected[0]) {selected[0]=0;redraw();}
		else if(pinned) {if(on_keys) on_keys(FALSE);}
		else load_bay_close();
		return TRUE;
	}
	int i=selected_index();
	if(lower==GDK_KEY_w || key==GDK_KEY_Up) {select_index(i<0?(int)(rows?rows->len:1)-1:i-1);return TRUE;}
	if(lower==GDK_KEY_s || key==GDK_KEY_Down) {select_index(i<0?0:i+1);return TRUE;}
	if(lower==GDK_KEY_a || lower==GDK_KEY_d || key==GDK_KEY_Left || key==GDK_KEY_Right) {
		set_view(mode,sort_key==SORT_CPU?SORT_RAM:SORT_CPU);return TRUE;
	}
	// Space toggles the mode unless a button has focus and would press.
	GtkWidget *focus=gtk_root_get_focus(gtk_widget_get_root(pane));
	if(key==GDK_KEY_space && !(focus && GTK_IS_BUTTON(focus))) {
		set_view(mode==MODE_APPS?MODE_PROCESSES:MODE_APPS,sort_key);return TRUE;
	}
	if(lower==GDK_KEY_t) {panelLoadBayTerminal();return TRUE;}
	return FALSE;
}

/* ---------- slide ---------- */
static gboolean slide_step(GtkWidget *w,GdkFrameClock *clock,gpointer data) {
	(void)w;(void)data;
	double span=(shown?OPEN_MS:CLOSE_MS)*1000.;
	double k=MIN(1.,(gdk_frame_clock_get_frame_time(clock)-slide_started)/span);
	double target=shown?1.:0.;
	progress=from_progress+(target-from_progress)*k;
	gtk_widget_queue_allocate(slide);
	if(k<1.) return G_SOURCE_CONTINUE;
	slide_tick=0;
	if(!shown) gtk_widget_set_visible(slide,FALSE);
	return G_SOURCE_REMOVE;
}
static void run_slide(void) {
	if(!motion_on()) {
		progress=shown?1.:0.;
		if(slide_tick) gtk_widget_remove_tick_callback(slide,slide_tick);
		slide_tick=0;
		gtk_widget_set_visible(slide,shown);
		gtk_widget_queue_allocate(slide);
		return;
	}
	from_progress=progress;
	slide_started=g_get_monotonic_time();
	if(!slide_tick) slide_tick=gtk_widget_add_tick_callback(slide,slide_step,NULL,NULL);
}

/* ---------- build ---------- */
static GtkWidget *view_button(const char *label,int value) {
	GtkWidget *b=gtk_button_new_with_label(label);
	analog_button_style(b,8,3);
	g_signal_connect(b,"clicked",G_CALLBACK(view_clicked),GINT_TO_POINTER(value));
	return b;
}
void load_bay_init(GtkOverlay *root,void (*closed)(void),void (*wants_keys)(gboolean),void (*region)(void)) {
	on_closed=closed;on_keys=wants_keys;on_region=region;
	rows=g_array_new(FALSE,TRUE,sizeof(struct row));
	for(int i=0;i<HISTORY;i++) cpu_history[i]=ram_history[i]=-1;
	slide=g_object_new(load_slide_get_type(),NULL);
	pane=gtk_overlay_new();
	gtk_widget_set_parent(pane,slide);
	GtkWidget *surface=gtk_drawing_area_new();
	gtk_widget_set_can_target(surface,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(surface),draw_surface,NULL,NULL);
	gtk_overlay_set_child(GTK_OVERLAY(pane),surface);

	content=gtk_box_new(GTK_ORIENTATION_VERTICAL,8);
	gtk_widget_add_css_class(content,"coordinator-content");
	if(shell.machined) {gtk_widget_add_css_class(content,"comms-case");gtk_widget_add_css_class(content,"load-case");}
	gtk_overlay_add_overlay(GTK_OVERLAY(pane),content);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(pane),content,TRUE);

	head=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,10);
	gtk_widget_add_css_class(head,shell.machined?"case-head":"coordinator-rule");
	GtkWidget *title=gtk_label_new("Load");
	gtk_widget_add_css_class(title,"coordinator-title");
	gtk_widget_add_css_class(title,"shell-system-title");
	gtk_widget_set_valign(title,GTK_ALIGN_CENTER);
	gtk_box_append(GTK_BOX(head),title);
	GtkWidget *rule=gtk_separator_new(GTK_ORIENTATION_VERTICAL);
	gtk_widget_set_valign(rule,GTK_ALIGN_CENTER);
	gtk_widget_set_size_request(rule,1,18);
	gtk_box_append(GTK_BOX(head),rule);
	GtkWidget *scope=gtk_label_new("Mothership");
	gtk_widget_add_css_class(scope,"coordinator-meta");
	gtk_widget_set_hexpand(scope,TRUE);
	gtk_label_set_xalign(GTK_LABEL(scope),0);
	gtk_widget_set_valign(scope,GTK_ALIGN_CENTER);
	gtk_box_append(GTK_BOX(head),scope);
	close_button=gtk_button_new_with_label("|›");
	if(shell.machined) home_mechanical_button(close_button,FALSE); else analog_button_style(close_button,8,4);
	gtk_widget_set_valign(close_button,GTK_ALIGN_CENTER);
	gtk_accessible_update_property(GTK_ACCESSIBLE(close_button),GTK_ACCESSIBLE_PROPERTY_LABEL,"Close Load",
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Escape",-1);
	g_signal_connect(close_button,"clicked",G_CALLBACK(close_clicked),NULL);
	gtk_box_append(GTK_BOX(head),close_button);
	gtk_box_append(GTK_BOX(content),head);

	strips=gtk_drawing_area_new();
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(strips),STRIPS_H);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(strips),draw_strips,NULL,NULL);
	gtk_widget_set_margin_top(strips,6);
	gtk_box_append(GTK_BOX(content),strips);

	GtkWidget *controls=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
	apps_button=view_button("Apps",MODE_APPS);
	procs_button=view_button("Processes",MODE_PROCESSES);
	gtk_box_append(GTK_BOX(controls),apps_button);
	gtk_box_append(GTK_BOX(controls),procs_button);
	GtkWidget *sort_label=gtk_label_new("Sort");
	gtk_widget_add_css_class(sort_label,"coordinator-meta");
	gtk_widget_set_hexpand(sort_label,TRUE);
	gtk_label_set_xalign(GTK_LABEL(sort_label),1);
	gtk_widget_set_margin_end(sort_label,4);
	gtk_box_append(GTK_BOX(controls),sort_label);
	cpu_button=view_button("CPU",2+SORT_CPU);
	ram_button=view_button("RAM",2+SORT_RAM);
	gtk_box_append(GTK_BOX(controls),cpu_button);
	gtk_box_append(GTK_BOX(controls),ram_button);
	gtk_box_append(GTK_BOX(content),controls);

	list=gtk_drawing_area_new();
	gtk_widget_set_vexpand(list,TRUE);
	gtk_widget_set_focusable(list,TRUE);
	gtk_widget_set_margin_start(list,8);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(list),draw_list,NULL,NULL);
	GtkGesture *click=gtk_gesture_click_new();
	g_signal_connect(click,"pressed",G_CALLBACK(list_pressed),NULL);
	gtk_widget_add_controller(list,GTK_EVENT_CONTROLLER(click));
	GtkEventController *wheel=gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL|GTK_EVENT_CONTROLLER_SCROLL_DISCRETE);
	g_signal_connect(wheel,"scroll",G_CALLBACK(list_scrolled),NULL);
	gtk_widget_add_controller(list,wheel);
	gtk_box_append(GTK_BOX(content),list);

	guide=gtk_drawing_area_new();
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(guide),20);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(guide),draw_guide,NULL,NULL);
	gtk_widget_set_can_target(guide,FALSE);
	gtk_box_append(GTK_BOX(content),guide);

	GtkWidget *footer=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	GtkWidget *lines=gtk_box_new(GTK_ORIENTATION_VERTICAL,1);
	gtk_widget_set_hexpand(lines,TRUE);
	gtk_widget_set_valign(lines,GTK_ALIGN_CENTER);
	selection_label=gtk_label_new("No row selected");
	gtk_widget_add_css_class(selection_label,"notification-title");
	gtk_label_set_xalign(GTK_LABEL(selection_label),0);
	gtk_label_set_ellipsize(GTK_LABEL(selection_label),PANGO_ELLIPSIZE_END);
	gtk_box_append(GTK_BOX(lines),selection_label);
	selection_hint=gtk_label_new("Terminal opens btop");
	gtk_widget_add_css_class(selection_hint,"notification-meta");
	gtk_label_set_xalign(GTK_LABEL(selection_hint),0);
	gtk_box_append(GTK_BOX(lines),selection_hint);
	gtk_box_append(GTK_BOX(footer),lines);
	terminal_button=gtk_button_new_with_label("Terminal");
	if(shell.machined) home_mechanical_button(terminal_button,TRUE); else analog_button_style(terminal_button,12,5);
	gtk_widget_set_valign(terminal_button,GTK_ALIGN_CENTER);
	gtk_accessible_update_property(GTK_ACCESSIBLE(terminal_button),GTK_ACCESSIBLE_PROPERTY_LABEL,
		"Open system monitor in a terminal",GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"T",-1);
	g_signal_connect(terminal_button,"clicked",G_CALLBACK(terminal_clicked),NULL);
	gtk_box_append(GTK_BOX(footer),terminal_button);
	gtk_box_append(GTK_BOX(content),footer);

	GtkEventController *keys=gtk_event_controller_key_new();
	gtk_event_controller_set_propagation_phase(keys,GTK_PHASE_CAPTURE);
	g_signal_connect(keys,"key-pressed",G_CALLBACK(pane_key),NULL);
	gtk_widget_add_controller(pane,keys);

	gtk_widget_set_halign(slide,GTK_ALIGN_START);
	gtk_widget_set_valign(slide,GTK_ALIGN_START);
	gtk_widget_set_visible(slide,FALSE);
	sync_buttons();
	describe();
	gtk_overlay_add_overlay(root,slide);
}

/* ---------- public ---------- */
GtkWidget *load_bay_widget(void) {return slide;}
gboolean load_bay_visible(void) {return slide && shown;}
int load_bay_sampling(void) {return g_atomic_int_get(&sampling);}

void load_bay_focus(void) {if(shown) gtk_widget_grab_focus(list);}

gboolean load_bay_open(gboolean take_keys) {
	if(!slide || shown || bay_w<=0) return FALSE;
	shown=TRUE;
	g_atomic_int_set(&sampling,1);
	gtk_widget_set_visible(slide,TRUE);
	gtk_widget_set_can_target(slide,TRUE);
	run_slide();
	panelLoadBayOpened();
	if(take_keys) gtk_widget_grab_focus(list);
	if(on_region) on_region();
	return TRUE;
}

gboolean load_bay_close(void) {
	if(!slide || !shown) return FALSE;
	shown=FALSE;
	g_atomic_int_set(&sampling,0);
	gtk_widget_set_can_target(slide,FALSE);
	run_slide();
	if(on_closed) on_closed();
	if(on_region) on_region();
	return TRUE;
}

void load_bay_layout(int x,int y,int width,int height) {
	bay_x=x;bay_y=y;bay_w=width;bay_h=height;
	if(!slide || width<=0 || height<=0) return;
	gtk_widget_set_margin_start(slide,x);
	gtk_widget_set_margin_top(slide,y);
	gtk_widget_set_size_request(slide,width,height);
	gtk_widget_set_size_request(pane,width,height);
}

void load_bay_set_pinned(gboolean enabled) {
	pinned=enabled;
	if(close_button) gtk_widget_set_visible(close_button,!pinned);
}
gboolean load_bay_pinned(void) {return pinned;}

int load_bay_reserved_left(void) {return shown && bay_w>0?bay_x-14:0;}

void load_bay_history(const double *cpu,const double *ram,const char *cpu_summary,const char *ram_summary) {
	memcpy(cpu_history,cpu,sizeof cpu_history);
	memcpy(ram_history,ram,sizeof ram_history);
	g_strlcpy(cpu_text,cpu_summary?cpu_summary:"",sizeof cpu_text);
	g_strlcpy(ram_text,ram_summary?ram_summary:"",sizeof ram_text);
	if(!shown) return;
	gtk_widget_queue_draw(strips);
	describe();
}

struct post { char *rows; int apps,processes,mode,sort; };
static void post_free(gpointer data) {struct post *p=data;g_free(p->rows);g_free(p);}
static gboolean apply_post(gpointer data) {
	struct post *p=data;
	if(!slide || !shown || p->mode!=mode || p->sort!=sort_key) return G_SOURCE_REMOVE;
	count_apps=p->apps;count_processes=p->processes;
	// Keep each row's drawn position so a changed rank slides from there.
	gint64 now=g_get_monotonic_time();
	GHashTable *before=g_hash_table_new(g_str_hash,g_str_equal);
	double *positions=g_new(double,MAX(1,rows->len));
	for(guint i=0;i<rows->len;i++) {
		positions[i]=row_position(row_at(i),now);
		g_hash_table_insert(before,row_at(i)->id,&positions[i]);
	}
	GArray *next=g_array_new(FALSE,TRUE,sizeof(struct row));
	gchar **lines=g_strsplit(p->rows,"\n",-1);
	gboolean moving=FALSE;
	for(int i=0;lines[i];i++) {
		gchar **f=g_strsplit(lines[i],"\t",-1);
		if(g_strv_length(f)>=9) {
			struct row r={0};
			g_strlcpy(r.id,f[0],sizeof r.id);g_strlcpy(r.name,f[1],sizeof r.name);
			g_strlcpy(r.sub,f[2],sizeof r.sub);g_strlcpy(r.owner,f[3],sizeof r.owner);
			g_strlcpy(r.node,f[4],sizeof r.node);r.kind=f[5][0];
			r.cpu=g_ascii_strtod(f[6],NULL);r.ram=g_ascii_strtoull(f[7],NULL,10);r.count=atoi(f[8]);
			double index=next->len;
			double *was=g_hash_table_lookup(before,r.id);
			r.to=index;
			if(was && fabs(*was-index)>.01 && motion_on()) {r.from=*was;r.moved=now;moving=TRUE;}
			else {r.from=index;r.moved=0;}
			g_array_append_val(next,r);
		}
		g_strfreev(f);
	}
	g_strfreev(lines);
	g_hash_table_destroy(before);
	g_free(positions);
	g_array_free(rows,TRUE);
	rows=next;
	if(selected[0] && selected_index()<0) selected[0]=0;
	sync_buttons();
	redraw();
	if(moving && !move_tick) move_tick=gtk_widget_add_tick_callback(list,move_step,NULL,NULL);
	return G_SOURCE_REMOVE;
}
void load_bay_post(const char *text,int apps,int processes,int m,int s) {
	struct post *p=g_new0(struct post,1);
	p->rows=g_strdup(text?text:"");
	p->apps=apps;p->processes=processes;p->mode=m;p->sort=s;
	g_idle_add_full(G_PRIORITY_DEFAULT,apply_post,p,post_free);
}
