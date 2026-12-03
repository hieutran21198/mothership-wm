//go:build linux && cgo && panel

#include "systems-board.h"
#include "systems-bluetooth.h"
#include "systems-wifi.h"
#include "systems-power.h"
#include "transmit-picker.h"
#include "analog-button.h"
#include "analog-glass.h"
#include "home-panel.h"
#include "overlay-unfold.h"
#include "shell-type.h"
#include "../../internal/shellpaint/paint.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern void panelSystemsWatch(int);
extern void panelSystemsSound(int,char *,int);
extern void panelTransmitStopAll(void);

enum { OP_SINK, OP_SINK_VOLUME, OP_SINK_MUTE, OP_SOURCE, OP_SOURCE_VOLUME, OP_SOURCE_MUTE };
enum { BOARD_WIDTH=560, BOARD_MIN_HEIGHT=480, HEADER=50, FOOTER=50, GUT=30, ROW=38, BT_ROW=44,
	MAX_SINKS=6, MAX_SOURCES=5, MAX_PAIRED=5, RADAR_HEIGHT=200, MAX_ITEMS=96,
	MODULES=4, MAX_NETS=7, NET_ERR_H=14, NET_PW_H=34, NET_CONFIRM_H=50, PW_MAX_CHARS=128 };
#define FADE_IN_MS 150.
#define FADE_OUT_MS 180.
#define HEAD_MS 200.
#define RESIZE_MS 200.
#define NEEDLE_MS 220.
#define SWITCH_TIMEOUT_S 3

/* ---------- unfold container ---------- */
#define SYSTEMS_TYPE_FRAME (systems_frame_get_type())
G_DECLARE_FINAL_TYPE(SystemsFrame,systems_frame,SYSTEMS,FRAME,GtkWidget)
struct _SystemsFrame { GtkWidget parent; GtkWidget *child; };
G_DEFINE_TYPE(SystemsFrame,systems_frame,GTK_TYPE_WIDGET)

static struct overlay_unfold unfold;
static int unfold_anchor_x;

static void frame_dispose(GObject *o) {
	SystemsFrame *f=SYSTEMS_FRAME(o);
	g_clear_pointer(&f->child,gtk_widget_unparent);
	G_OBJECT_CLASS(systems_frame_parent_class)->dispose(o);
}
static void frame_measure(GtkWidget *w,GtkOrientation o,int for_size,int *min,int *nat,int *minb,int *natb) {
	SystemsFrame *f=SYSTEMS_FRAME(w);
	if(f->child) gtk_widget_measure(f->child,o,for_size,min,nat,minb,natb);
}
static void frame_allocate(GtkWidget *w,int width,int height,int baseline) {
	SystemsFrame *f=SYSTEMS_FRAME(w);
	if(f->child) gtk_widget_allocate(f->child,width,height,baseline,NULL);
}
static double ease(double t) {t=CLAMP(t,0,1);return t<.5?4*t*t*t:1-pow(-2*t+2,3)/2;}
static void frame_snapshot(GtkWidget *w,GtkSnapshot *s) {
	SystemsFrame *f=SYSTEMS_FRAME(w);
	if(!f->child) return;
	if(unfold.progress>=1.) {gtk_widget_snapshot_child(w,f->child,s);return;}
	if(gtk_widget_get_width(w)<=0 || gtk_widget_get_height(w)<=0) return;
	overlay_unfold_clip(s,w,unfold_anchor_x,unfold.progress);
	gtk_widget_snapshot_child(w,f->child,s);
	gtk_snapshot_pop(s);
}
static void systems_frame_class_init(SystemsFrameClass *k) {
	G_OBJECT_CLASS(k)->dispose=frame_dispose;
	GtkWidgetClass *wk=GTK_WIDGET_CLASS(k);
	wk->measure=frame_measure;
	wk->size_allocate=frame_allocate;
	wk->snapshot=frame_snapshot;
}
static void systems_frame_init(SystemsFrame *f) {(void)f;}

/* ---------- state ---------- */
struct snd { char *name,*desc,*kind,*icon; int percent; gboolean muted,def; };
enum item_kind { IT_CLOSE=1, IT_MODULE, IT_SINK, IT_SOURCE, IT_OUT_MUTE, IT_OUT_LEVEL, IT_IN_MUTE, IT_IN_LEVEL,
	IT_TX_STOP, IT_POWER, IT_PAIRED, IT_PAIRED_ACT, IT_SCAN, IT_NEAR, IT_CONFIRM, IT_REJECT, IT_WPOWER, IT_WSCAN,
	// Network rows and their parts; every kind from IT_NET on belongs to one row.
	IT_NET, IT_NET_ACT, IT_NET_FORGET, IT_NET_PORTAL, IT_NET_PASS, IT_NET_SHOW, IT_NET_KEEP, IT_NET_FORGET_OK,
	// Power: profile labels and Night watch keys, then the focusable rows.
	IT_PROFILE, IT_NIGHT, IT_NIGHT_RETRY, IT_PROFILE_ROW, IT_BRIGHT_ROW, IT_NIGHT_ROW, IT_KELVIN_ROW };
struct item { int kind,index; double x,y,w,h; gboolean focusable; };
struct glow { int key; double a; };

static GtkWidget *pane,*canvas;
static void (*on_region)(void);
static gboolean open,motion=TRUE;
static int module=SYSTEMS_SOUND,width=BOARD_WIDTH,height=BOARD_MIN_HEIGHT,avail_height=900;
static int output_height,board_left,board_bottom;
static GArray *sinks,*sources;
static char *sound_error,*row_error_name,*row_error;
static gboolean sound_known;
// The privacy watch's note beside Input: apps in use, or why it cannot run.
static char *capture_line;
static gboolean capture_in_use;
static char *pending[2];
static guint pending_timer[2];
static int local_level[2]={-1,-1};
static double shown_level[2]={-1,-1};
static int drag_level=-1;
static guint level_commit[2];
static gint64 level_hold[2];
static double head_t=1;
static int head_level=-1;
static double content_fade=1;
// A module change that needs another board size eases the frame to it; the
// new content fades in once the size settles.
static double size_from_w,size_from_h,size_to_w,size_to_h,shown_w=-1,shown_h=-1;
static gint64 size_start;
static gboolean resizing;
// The profile needle eases to a new detent; Power rows show their focus
// highlight only once the keyboard moves in the module.
static double needle_shown=-100,needle_from,needle_to;
static gint64 needle_t0;
static gboolean needle_run,power_keys;
static void apply_size(double w,double h);
static double card_alpha;
static struct item items[MAX_ITEMS];
static int n_items;
static int focus_kind,focus_index,hover_key=-1;
static struct glow glows[MAX_ITEMS];
static int n_glows;
static guint tick_id;
static gint64 last_frame;
static double sweep;
static char *forget_armed;
static guint forget_timer;
static char entry[8];
static GHashTable *dot_radius;
static gboolean scan_on_ready;
static void (*opener)(enum systems_module);
// Network: first listed row, the row asking for a password, a submitted
// password waiting for NetworkManager, a row to focus when it appears, and a
// row confirming Forget. The typed password lives only in pw.
static int net_first;
static char *pw_key,*pw_wait,*net_want,*confirm_key,*pw_error;
static char pw[PW_MAX_CHARS*4+4];
static size_t pw_caret;
static gboolean pw_show,wifi_scan_ready;

static int key_of(int kind,int index) {return kind*256+index;}
static void snd_clear(GArray *a) {
	for(guint i=0;i<a->len;i++) {
		struct snd *s=&g_array_index(a,struct snd,i);
		g_free(s->name);g_free(s->desc);g_free(s->kind);g_free(s->icon);
	}
	g_array_set_size(a,0);
}
static struct snd *snd_default(GArray *a) {
	for(guint i=0;i<a->len;i++) if(g_array_index(a,struct snd,i).def) return &g_array_index(a,struct snd,i);
	return NULL;
}
static int snd_index(GArray *a,const char *name) {
	for(guint i=0;i<a->len;i++) if(g_strcmp0(g_array_index(a,struct snd,i).name,name)==0) return (int)i;
	return -1;
}
static void motion_refresh(void) {
	gboolean allowed=TRUE;
	if(pane) g_object_get(gtk_widget_get_settings(pane),"gtk-enable-animations",&allowed,NULL);
	motion=allowed;
}
static void ensure_tick(void);
static void resize(void);
// Network rows grow for an error, the password field or a confirmation, so
// every redraw also fits the board to its content.
static void redraw(void) {resize();if(canvas) gtk_widget_queue_draw(canvas);ensure_tick();}

/* ---------- drawing helpers ---------- */
static void rgba(cairo_t *cr,unsigned rgb,double a) {
	cairo_set_source_rgba(cr,(rgb>>16)/255.,((rgb>>8)&255)/255.,(rgb&255)/255.,a);
}
// Board inks come from the pack palette. Captions fade toward the glass,
// line work is steel sunk into it, and a lit mark is the signal at its core.
static unsigned dim_ink(void) {return shell_mix(shell.header_ink,shell.glass,.2);}
static unsigned faint_ink(void) {return shell_mix(shell.header_ink,shell.glass,.57);}
static unsigned lit_ink(void) {return shell_mix(shell.focus,shell.text,.5);}
static unsigned steel(double sunk) {return shell_mix(shell.edge,shell.glass,sunk);}
static void chamfer(cairo_t *cr,double x,double y,double w,double h,double c) {
	cairo_move_to(cr,x+c,y);cairo_line_to(cr,x+w-c,y);cairo_line_to(cr,x+w,y+c);
	cairo_line_to(cr,x+w,y+h-c);cairo_line_to(cr,x+w-c,y+h);cairo_line_to(cr,x+c,y+h);
	cairo_line_to(cr,x,y+h-c);cairo_line_to(cr,x,y+c);cairo_close_path(cr);
}
// Text centered on y; align 0 left, 1 right, 2 center. Returns the width.
static double text(cairo_t *cr,const char *s,double x,double y,double max,double size,PangoWeight weight,
		unsigned rgb,double a,int align,gboolean title) {
	if(!s || !*s) return 0;
	// One layout and a few font descriptions serve every label; creating
	// them per call dominated the redraw cost.
	static PangoLayout *l;
	static struct {gboolean title;int size,weight;PangoFontDescription *f;} fonts[16];
	if(!l) l=pango_cairo_create_layout(cr); else pango_cairo_update_layout(cr,l);
	PangoFontDescription *f=NULL,*spare=NULL;
	int key=(int)lround(size*10);
	for(int i=0;i<16 && fonts[i].f;i++)
		if(fonts[i].title==title && fonts[i].size==key && fonts[i].weight==(int)weight) {f=fonts[i].f;break;}
	if(!f) {
		f=shell_font_description(title?shell_display_font:NULL,size,weight);
		spare=f;
		for(int i=0;i<16;i++) if(!fonts[i].f) {fonts[i].title=title;fonts[i].size=key;fonts[i].weight=weight;fonts[i].f=f;spare=NULL;break;}
	}
	pango_layout_set_font_description(l,f);
	pango_layout_set_text(l,s,-1);
	pango_layout_set_single_paragraph_mode(l,TRUE);
	pango_layout_set_alignment(l,PANGO_ALIGN_LEFT);
	if(max>0) {pango_layout_set_width(l,(int)(max*PANGO_SCALE));pango_layout_set_ellipsize(l,PANGO_ELLIPSIZE_END);}
	else {pango_layout_set_width(l,-1);pango_layout_set_ellipsize(l,PANGO_ELLIPSIZE_NONE);}
	int tw,th;pango_layout_get_pixel_size(l,&tw,&th);
	double left=align==1?x-tw:align==2?x-tw/2.:x;
	if(max>0 && align==1) {pango_layout_set_alignment(l,PANGO_ALIGN_RIGHT);left=x-max;}
	rgba(cr,rgb,a);
	cairo_move_to(cr,left,y-th/2.);
	pango_cairo_show_layout(cr,l);
	if(spare) pango_font_description_free(spare);
	return tw;
}
static void corners(cairo_t *cr,double x,double y,double w,double h,double len,double k,unsigned rgb,double a,double lw) {
	double pts[4][4][2]={{{x,y+len},{x,y+k},{x+k,y},{x+len,y}},{{x+w-len,y},{x+w-k,y},{x+w,y+k},{x+w,y+len}},
		{{x+w,y+h-len},{x+w,y+h-k},{x+w-k,y+h},{x+w-len,y+h}},{{x+len,y+h},{x+k,y+h},{x,y+h-k},{x,y+h-len}}};
	for(int i=0;i<4;i++) {
		cairo_move_to(cr,pts[i][0][0],pts[i][0][1]);
		for(int j=1;j<4;j++) cairo_line_to(cr,pts[i][j][0],pts[i][j][1]);
	}
	rgba(cr,rgb,a);cairo_set_line_width(cr,lw);cairo_set_line_cap(cr,CAIRO_LINE_CAP_SQUARE);cairo_stroke(cr);
}
// Shared Slash / Notification Log item treatment, faded by alpha.
static void item_highlight(cairo_t *cr,double x,double y,double w,double h,double a) {
	if(a<=.01) return;
	cairo_rectangle(cr,x,y,w,h);rgba(cr,shell.well,.65*a);cairo_fill(cr);
	corners(cr,x,y,w,h,9,3,shell.focus,a,1.2);
}
static void glyph_path(cairo_t *cr,const char *g) {
	if(!g) return;
	if(!strcmp(g,"speaker")||!strcmp(g,"speaker-muted")) {
		cairo_move_to(cr,3.5,8);cairo_line_to(cr,6.5,8);cairo_line_to(cr,10.5,4.5);cairo_line_to(cr,10.5,15.5);
		cairo_line_to(cr,6.5,12);cairo_line_to(cr,3.5,12);cairo_close_path(cr);
		if(g[7]) {cairo_move_to(cr,13,7.5);cairo_line_to(cr,17.5,12.5);cairo_move_to(cr,17.5,7.5);cairo_line_to(cr,13,12.5);}
		else {cairo_new_sub_path(cr);cairo_arc(cr,10.5,10,3.5,-.9,.9);cairo_new_sub_path(cr);cairo_arc(cr,10.5,10,6.5,-.8,.8);}
	} else if(!strcmp(g,"mic")||!strcmp(g,"mic-muted")) {
		cairo_move_to(cr,7.5,5);cairo_arc(cr,10,5,2.5,G_PI,0);cairo_line_to(cr,12.5,9);cairo_arc(cr,10,9,2.5,0,G_PI);cairo_close_path(cr);
		cairo_move_to(cr,4.5,9.5);cairo_arc_negative(cr,10,9.5,5.5,G_PI,0);cairo_move_to(cr,10,15);cairo_line_to(cr,10,17.5);
		if(g[3]) {cairo_move_to(cr,4,16.5);cairo_line_to(cr,16,3.5);}
	} else if(!strcmp(g,"headphones")) {
		cairo_move_to(cr,3.5,13);cairo_line_to(cr,3.5,10.5);cairo_arc(cr,10,10.5,6.5,G_PI,2*G_PI);cairo_line_to(cr,16.5,13);
		cairo_rectangle(cr,3,12,3.5,5);cairo_rectangle(cr,13.5,12,3.5,5);
	} else if(!strcmp(g,"monitor")) {
		cairo_rectangle(cr,2.5,4,15,10);cairo_move_to(cr,7,17);cairo_line_to(cr,13,17);cairo_move_to(cr,10,14);cairo_line_to(cr,10,17);
	} else if(!strcmp(g,"speaker-box")) {
		cairo_rectangle(cr,5,2.5,10,15);cairo_new_sub_path(cr);cairo_arc(cr,10,12,3,0,2*G_PI);cairo_new_sub_path(cr);cairo_arc(cr,10,6,1,0,2*G_PI);
	} else if(!strcmp(g,"mouse")) {
		cairo_move_to(cr,6,7);cairo_arc(cr,10,7,4,G_PI,0);cairo_line_to(cr,14,13);cairo_arc(cr,10,13,4,0,G_PI);cairo_close_path(cr);
		cairo_move_to(cr,10,3);cairo_line_to(cr,10,8);
	} else if(!strcmp(g,"keyboard")) {
		cairo_rectangle(cr,2.5,6,15,9);
		for(int i=0;i<4;i++) {cairo_move_to(cr,5+3*i,9);cairo_line_to(cr,6+3*i,9);}
		cairo_move_to(cr,6,12);cairo_line_to(cr,14,12);
	} else if(!strcmp(g,"phone")) {
		cairo_rectangle(cr,6,2.5,8,15);cairo_move_to(cr,9,15);cairo_line_to(cr,11,15);
	} else if(!strcmp(g,"bt")) {
		cairo_move_to(cr,6,6.5);cairo_line_to(cr,14,13.5);cairo_line_to(cr,10,17);cairo_line_to(cr,10,3);
		cairo_line_to(cr,14,6.5);cairo_line_to(cr,6,13.5);
	} else if(!strcmp(g,"wifi")) {
		// Three arcs over a dot.
		for(int i=0;i<3;i++) {cairo_new_sub_path(cr);cairo_arc(cr,10,15.5,3.8+i*3.6,-.75*G_PI,-.25*G_PI);}
		cairo_new_sub_path(cr);cairo_arc(cr,10,15.5,.6,0,2*G_PI);
	} else if(!strcmp(g,"battery")) {
		cairo_rectangle(cr,2.5,6,13,8);cairo_move_to(cr,17.5,8.5);cairo_line_to(cr,17.5,11.5);
		cairo_move_to(cr,5.5,9);cairo_line_to(cr,5.5,11);cairo_move_to(cr,8.5,9);cairo_line_to(cr,8.5,11);
	} else if(!strcmp(g,"plug")) {
		cairo_move_to(cr,7,2.5);cairo_line_to(cr,7,6.5);cairo_move_to(cr,13,2.5);cairo_line_to(cr,13,6.5);
		cairo_move_to(cr,4.5,6.5);cairo_line_to(cr,15.5,6.5);cairo_line_to(cr,15.5,10);
		cairo_arc(cr,10,10,5.5,0,G_PI);cairo_close_path(cr);cairo_move_to(cr,10,15.5);cairo_line_to(cr,10,18);
	} else if(!strcmp(g,"sun")) {
		cairo_new_sub_path(cr);cairo_arc(cr,10,10,3,0,2*G_PI);
		for(int i=0;i<8;i++) {double a=i*G_PI/4;cairo_move_to(cr,10+cos(a)*5.5,10+sin(a)*5.5);cairo_line_to(cr,10+cos(a)*7.5,10+sin(a)*7.5);}
	} else if(!strcmp(g,"moon")) {
		cairo_new_sub_path(cr);cairo_arc(cr,10,10,6.5,.9,5.2);cairo_arc_negative(cr,13.4,8,5.2,4.55,1.55);cairo_close_path(cr);
	} else if(!strcmp(g,"close")) {
		cairo_move_to(cr,5.5,5.5);cairo_line_to(cr,14.5,14.5);cairo_move_to(cr,14.5,5.5);cairo_line_to(cr,5.5,14.5);
	} else {
		cairo_new_sub_path(cr);cairo_arc(cr,10,10,6,0,2*G_PI);cairo_move_to(cr,10,7);cairo_line_to(cr,10,13);
	}
}
static void glyph(cairo_t *cr,const char *g,double x,double y,double k,unsigned rgb,double a) {
	cairo_save(cr);
	cairo_translate(cr,x,y);cairo_scale(cr,k,k);
	glyph_path(cr,g);
	cairo_restore(cr);
	rgba(cr,rgb,a);cairo_set_line_width(cr,1.45);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);cairo_set_line_join(cr,CAIRO_LINE_JOIN_ROUND);cairo_stroke(cr);
}
static const char *bt_glyph(const char *icon) {
	if(!icon) return "bt";
	if(g_str_has_prefix(icon,"audio-head")) return "headphones";
	if(g_str_has_prefix(icon,"audio")) return "speaker-box";
	if(g_str_has_prefix(icon,"input-mouse")) return "mouse";
	if(g_str_has_prefix(icon,"input-keyboard")) return "keyboard";
	if(g_str_has_prefix(icon,"phone")) return "phone";
	if(g_str_has_prefix(icon,"computer")||g_str_has_prefix(icon,"video-display")) return "monitor";
	return "bt";
}
void systems_glyph_path(cairo_t *cr,const char *glyph) {glyph_path(cr,glyph);}
const char *systems_bt_glyph(const char *icon) {return bt_glyph(icon);}
// Top-down Mothership mark, 140 × 110 units.
void systems_ship_mark_path(cairo_t *cr,double cx,double cy,double k) {
	static const double hull[][2]={{70,0},{88,26},{92,54},{136,78},{136,96},{104,92},{98,104},{84,104},{80,94},
		{60,94},{56,104},{42,104},{36,92},{4,96},{4,78},{48,54},{52,26}};
	cairo_save(cr);
	cairo_translate(cr,cx-70*k,cy-55*k);cairo_scale(cr,k,k);
	cairo_move_to(cr,hull[0][0],hull[0][1]);
	for(size_t i=1;i<G_N_ELEMENTS(hull);i++) cairo_line_to(cr,hull[i][0],hull[i][1]);
	cairo_close_path(cr);
	cairo_restore(cr);
}
static void ship(cairo_t *cr,double cx,double cy,double k) {
	systems_ship_mark_path(cr,cx,cy,k);
	rgba(cr,shell.header,1);cairo_fill_preserve(cr);
	rgba(cr,shell_mix(shell.focus,shell.edge,.2),1);cairo_set_line_width(cr,1.2);cairo_set_line_join(cr,CAIRO_LINE_JOIN_MITER);cairo_stroke(cr);
}
static void radio(cairo_t *cr,double x,double y,gboolean on,gboolean pending) {
	chamfer(cr,x,y,12,12,3);
	rgba(cr,on||pending?shell.focus:steel(.25),1);cairo_set_line_width(cr,1.2);cairo_stroke(cr);
	if(on) {chamfer(cr,x+3,y+3,6,6,1.5);rgba(cr,shell.focus,1);cairo_fill(cr);}
}
static void button(cairo_t *cr,double x,double y,double w,double h,const char *label,const char *g,
		gboolean on,gboolean focused,gboolean hovered,gboolean disabled) {
	GtkStateFlags f=(on?GTK_STATE_FLAG_CHECKED:0)|(focused?GTK_STATE_FLAG_FOCUS_VISIBLE:0)|
		(hovered?GTK_STATE_FLAG_PRELIGHT:0)|(disabled?GTK_STATE_FLAG_INSENSITIVE:0);
	analog_button_paint(cr,x,y,w,h,f);
	unsigned ink=disabled?faint_ink():on?lit_ink():shell.text;
	if(g) glyph(cr,g,x+w/2-8,y+h/2-8,.8,ink,1);
	else text(cr,label,x+w/2,y+h/2,0,11,PANGO_WEIGHT_SEMIBOLD,ink,1,2,FALSE);
}
static void keycap(cairo_t *cr,double x,double y,const char *label,double *w) {
	double kw=MAX(20,strlen(label)*6.4+12);
	chamfer(cr,x,y,kw,20,3);rgba(cr,shell_mix(shell.well,shell.glass,.55),1);cairo_fill_preserve(cr);
	rgba(cr,steel(.44),1);cairo_set_line_width(cr,1);cairo_stroke(cr);
	text(cr,label,x+kw/2,y+10,0,10,PANGO_WEIGHT_SEMIBOLD,dim_ink(),1,2,FALSE);
	*w=kw;
}
static void slider(cairo_t *cr,double x,double y,double w,double v,gboolean muted) {
	cairo_rectangle(cr,x,y,w,4);rgba(cr,shell.header,1);cairo_fill(cr);
	cairo_rectangle(cr,x,y,w*v,4);rgba(cr,muted?steel(.58):shell_mix(shell.focus,shell.glass,.18),1);cairo_fill(cr);
	for(int i=1;i<4;i++) {cairo_rectangle(cr,floor(x+w*i/4.),y+7,1,3);rgba(cr,steel(.7),1);cairo_fill(cr);}
	cairo_rectangle(cr,x+w*v-1.5,y-6,3,16);rgba(cr,muted?dim_ink():lit_ink(),1);cairo_fill(cr);
}

/* ---------- layout ---------- */
static int rail_width(void) {return width<500?118:140;}
static double CX(void) {return 12+rail_width()+28;}
static double CW(void) {return width-CX()-20;}
static void add_item(int kind,int index,double x,double y,double w,double h,gboolean focusable) {
	if(n_items>=MAX_ITEMS) return;
	items[n_items++]=(struct item){kind,index,x,y,w,h,focusable};
}
struct sound_rows { double out_label,out_rows,out_level,in_label,in_rows,in_level,bottom; int ns,nr; };
// While anything is transmitted, a Transmitting row with Stop all sits on top.
static double tx_row_height(void) {return transmit_session_count()?52:0;}
static struct sound_rows sound_rows(void) {
	struct sound_rows r={0};
	double y0=HEADER+12+tx_row_height();
	r.ns=MIN((int)sinks->len,MAX_SINKS);r.nr=MIN((int)sources->len,MAX_SOURCES);
	r.out_label=y0+8;r.out_rows=y0+22;
	r.out_level=r.out_rows+MAX(1,r.ns)*ROW+6;
	r.in_label=r.out_level+50;r.in_rows=r.in_label+14;
	r.in_level=r.in_rows+MAX(1,r.nr)*ROW+6;
	r.bottom=r.in_level+36;
	return r;
}
struct bt_rows { double adapter,paired_label,paired,near_label,near,bottom; int np; };
static struct bt_rows bt_rows(void) {
	struct bt_rows r={0};
	double y0=HEADER+12;
	GPtrArray *p=bt_paired();
	r.np=MIN((int)p->len,MAX_PAIRED);
	r.adapter=y0;
	r.paired_label=y0+(bt_adapter_error()?78:62);
	r.paired=r.paired_label+12;
	r.near_label=r.paired+MAX(1,r.np)*BT_ROW+24;
	r.near=r.near_label+22;
	r.bottom=r.near+RADAR_HEIGHT;
	return r;
}
static void radar_geometry(double ny,double *ax,double *ay,double *R) {
	*R=MIN(150,CW()/2-24);*ax=CX()+CW()/2;*ay=ny+*R+30;
}
static void radar_point(int index,const struct bt_device *d,double ax,double ay,double R,double *x,double *y) {
	// Distance follows the signal; the angle is only a stable spot per device.
	double target=d->has_rssi?CLAMP((-40.-d->rssi)/55.,0,1)*.72+.25:1;
	double *r=dot_radius?g_hash_table_lookup(dot_radius,d->path):NULL;
	double t=r?*r:target;
	guint h=g_str_hash(d->path);
	double deg=-158+(h%137)*1.0+(index%2)*3;
	*x=ax+R*t*cos(deg*G_PI/180);*y=ay+R*t*sin(deg*G_PI/180);
}
static gboolean card_shown(void) {
	const struct bt_pairing *p=bt_pairing();
	return p->path!=NULL;
}
static GPtrArray *net_list(int *hidden) {
	if(hidden) *hidden=0;
	return wifi_state()==WIFI_ON?wifi_networks(hidden):NULL;
}
static int net_total(void) {GPtrArray *l=net_list(NULL);return l?(int)MIN(l->len,200):0;}
static const struct wifi_network *net_at(int i) {
	GPtrArray *l=net_list(NULL);
	return l && i>=0 && i<net_total()?g_ptr_array_index(l,i):NULL;
}
static int net_index(const char *key) {
	for(int i=0;i<net_total();i++) if(!g_strcmp0(net_at(i)->key,key)) return i;
	return -1;
}
static gboolean net_connecting(const struct wifi_network *n) {
	return !n->connected && n->stage>=WIFI_STAGE_ASSOCIATING && n->stage<=WIFI_STAGE_ADDRESS;
}
static gboolean net_portal(const struct wifi_network *n) {return n->connected && wifi_connectivity()==WIFI_NET_PORTAL;}
static const char *net_message(const struct wifi_network *n) {
	return pw_error && !g_strcmp0(pw_key,n->key)?pw_error:n->error;
}
static gboolean net_asks(const struct wifi_network *n) {return pw_key && !strcmp(pw_key,n->key);}
static gboolean net_confirming(const struct wifi_network *n) {return confirm_key && !strcmp(confirm_key,n->key);}
// A row is 44 px; its error line, password field and Forget confirmation
// follow it in that order.
static double net_height(const struct wifi_network *n) {
	return BT_ROW+(net_message(n)?NET_ERR_H:0)+(net_asks(n)?NET_PW_H:0)+(net_confirming(n)?NET_CONFIRM_H:0);
}
static const char *net_act(const struct wifi_network *n,gboolean *off) {
	*off=n->busy && !net_connecting(n);
	return n->connected?"Disconnect":net_connecting(n)?"Cancel":"Connect";
}
static double label_width(const char *s) {return g_utf8_strlen(s,-1)*7.2+22;}
struct net_rows { double radio,label,rows,tail; int first,count,total,hidden; };
// The rows that fit, starting at net_first; at most MAX_NETS.
static struct net_rows net_rows(void) {
	struct net_rows r={0};
	r.radio=HEADER+12;
	r.label=r.radio+(wifi_adapter_error()?78:62);
	r.rows=r.label+16;
	net_list(&r.hidden);
	r.total=net_total();
	double room=avail_height-FOOTER-24-r.rows,used=0;
	net_first=CLAMP(net_first,0,MAX(0,r.total-1));
	for(int i=net_first;i<r.total && r.count<MAX_NETS;i++) {
		double h=net_height(net_at(i));
		if(r.count && used+h>room) break;
		used+=h;r.count++;
	}
	while(net_first>0 && r.count<MAX_NETS) {
		double h=net_height(net_at(net_first-1));
		if(used+h>room) break;
		net_first--;used+=h;r.count++;
	}
	r.first=net_first;
	r.tail=r.rows+MAX(used,BT_ROW)+8;
	return r;
}
// Scroll the list so row i shows.
static void net_reveal(int i) {
	if(i<0) return;
	if(i<net_first) net_first=i;
	for(int guard=0;guard<256;guard++) {
		struct net_rows r=net_rows();
		if(i<r.first+r.count || r.first>=i) break;
		net_first++;
	}
}
static gboolean net_hot(int i) {
	return (focus_kind>=IT_NET && focus_index==i) || (hover_key>=0 && hover_key/256>=IT_NET && hover_key%256==i);
}
static void layout_network(void) {
	double cx=CX(),cw=CW();
	enum wifi_state st=wifi_state();
	if(st==WIFI_LOADING || st==WIFI_NO_SERVICE || st==WIFI_NO_ADAPTER) return;
	struct net_rows r=net_rows();
	if(st!=WIFI_BLOCKED) {
		add_item(IT_WPOWER,0,cx+cw-104,r.radio+6,48,26,FALSE);
		add_item(IT_WPOWER,1,cx+cw-50,r.radio+6,48,26,FALSE);
		add_item(IT_WPOWER,2,cx-6,r.radio-2,cw+12,40,TRUE);
	}
	if(st!=WIFI_ON) return;
	add_item(IT_WSCAN,0,cx+cw-64,r.label-13,64,26,TRUE);
	double y=r.rows;
	for(int i=r.first;i<r.first+r.count;i++) {
		const struct wifi_network *n=net_at(i);
		gboolean off;
		const char *act=net_act(n,&off);
		double right=cx+cw,bw=label_width(act),p=y+40;
		add_item(IT_NET,i,cx-6,y-3,cw+12,40,TRUE);
		add_item(IT_NET_ACT,i,right-bw,y+4,bw,26,FALSE);right-=bw+6;
		if(net_portal(n)) {bw=label_width("Sign in…");add_item(IT_NET_PORTAL,i,right-bw,y+4,bw,26,TRUE);right-=bw+6;}
		// Forget… shows on the row in use; Backspace reaches it when Sign in… takes the room.
		if(n->saved && !n->busy && !net_confirming(n) && net_hot(i) && !net_portal(n)) {
			bw=label_width("Forget…");
			add_item(IT_NET_FORGET,i,right-bw,y+4,bw,26,FALSE);
		}
		if(net_message(n)) p+=NET_ERR_H;
		if(net_asks(n)) {
			add_item(IT_NET_PASS,i,cx+30,p,cw-30-66,26,TRUE);
			add_item(IT_NET_SHOW,i,cx+cw-58,p,58,26,TRUE);
			p+=NET_PW_H;
		}
		if(net_confirming(n)) {
			add_item(IT_NET_KEEP,i,cx+cw-210,p+18,76,26,TRUE);
			add_item(IT_NET_FORGET_OK,i,cx+cw-128,p+18,128,26,TRUE);
		}
		y+=net_height(n);
	}
}
/* ---------- power layout ---------- */
// Power has two arrangements. Wide (large outputs): the approved preview's
// two columns, cells and the profile dial on the left, the history, brightness
// and Night watch on the right. Narrow (the 560 px board): one column.
enum { LADDER=20, POWER_BOARD_WIDTH=860, POWER_WIDE_MIN=760 };
struct power_geo {
	gboolean wide;
	double x0,w,title,cells,chart_x,chart_y,chart_w,chart_h;
	double prof,prof_w,dial_x,dial_y,R;
	double right_x,right_w,bright,night,warmth,band,bottom;
};
static struct power_geo power_geo(void) {
	struct power_geo g={0};
	g.x0=CX();g.w=CW();g.wide=width>=POWER_WIDE_MIN;
	double y0=HEADER+12;
	g.title=y0+12;g.cells=y0+40;
	if(g.wide) {
		g.right_x=g.x0+MAX(240,floor(g.w*.38));g.right_w=g.x0+g.w-g.right_x;
		g.chart_x=g.right_x;g.chart_y=g.cells+14;g.chart_w=g.right_w;g.chart_h=142;
		g.prof=g.cells+196;g.prof_w=g.right_x-g.x0-28;
		g.R=48;g.dial_x=g.x0+g.prof_w/2-12;g.dial_y=g.prof+100;
		g.bright=g.prof;
	} else {
		g.right_x=g.x0;g.right_w=g.w;
		g.chart_x=g.x0+170;g.chart_y=g.cells+14;g.chart_w=g.w-170;g.chart_h=112;
		g.prof=g.cells+152;g.prof_w=g.w;
		g.R=36;g.dial_x=g.x0+g.w/2;g.dial_y=g.prof+76;
		g.bright=g.prof+132;
	}
	g.night=g.bright+58;g.warmth=g.night+18;g.band=g.night+52;
	g.bottom=MAX(g.band+50,g.wide?g.dial_y+60:0);
	return g;
}
static const char *const profile_names[3]={"power-saver","balanced","performance"};
static const char *const profile_labels[3]={"SAVER","BALANCED","PERFORMANCE"};
static const double profile_angle[3]={-2.4,-G_PI/2,-.74};
static double ladder_x(void) {return power_geo().right_x+26;}
static double ladder_w(void) {return power_geo().right_w-52;}
static int ladder_cell(double x) {return CLAMP((int)floor((x-ladder_x())/(ladder_w()/LADDER)),0,LADDER-1);}
static int kelvin_of(int i) {return (int)lround((6500-i*3100./(LADDER-1))/100.)*100;}
static int kelvin_cell(int k) {return CLAMP((int)lround((6500-k)*(LADDER-1)/3100.),0,LADDER-1);}
// Labels sit beyond the arc: Saver ends at its detent, Performance starts at its own.
static void profile_box(int i,double *x,double *y,double *w,double *h) {
	struct power_geo g=power_geo();
	double off=g.R+16,lx=g.dial_x+cos(profile_angle[i])*off,ly=g.dial_y+sin(profile_angle[i])*off;
	*w=label_width(profile_labels[i])-6;*h=20;
	*x=i==0?lx-*w+8:i==2?lx-8:lx-*w/2;*y=ly-*h/2-2;
}
// The focus highlight covers the dial, all three labels and the status line.
static void profile_bounds(double *x,double *y,double *w,double *h) {
	struct power_geo g=power_geo();
	double l=1e9,r=-1e9,t=1e9;
	for(int i=0;i<3;i++) {
		double bx,by,bw,bh;profile_box(i,&bx,&by,&bw,&bh);
		l=MIN(l,bx);r=MAX(r,bx+bw);t=MIN(t,by);
	}
	l=MIN(l,g.dial_x-g.prof_w/2*.8);r=MAX(r,g.dial_x+g.prof_w/2*.8);
	*x=MAX(g.x0-6,l-12);*y=t-8;*w=MIN(r+12,g.wide?g.right_x-12:g.x0+g.w+6)-*x;*h=g.dial_y+50-*y;
}
static double night_key_x(int i) {return power_geo().right_x+104+i*64;}
static void layout_power(void) {
	const struct power_info *pi=power_info();
	struct power_geo g=power_geo();
	if(pi->profiles) {
		for(int i=0;i<3;i++) {
			if(i==2 && !pi->has_performance) continue;
			double x,y,w,h;profile_box(i,&x,&y,&w,&h);
			add_item(IT_PROFILE,i,x,y,w,h,FALSE);
		}
		double bx,by,bw,bh;profile_bounds(&bx,&by,&bw,&bh);
		add_item(IT_PROFILE_ROW,0,bx,by,bw,bh,TRUE);
	}
	if(pi->backlight) add_item(IT_BRIGHT_ROW,0,g.right_x-6,g.bright-10,g.right_w+12,46,TRUE);
	if(!pi->night_available && pi->native && pi->night_refused)
		add_item(IT_NIGHT_RETRY,0,g.right_x,g.night+50,92,24,TRUE);
	if(pi->night_available) {
		for(int i=0;i<3;i++) add_item(IT_NIGHT,i,night_key_x(i),g.night-10,58,20,FALSE);
		add_item(IT_NIGHT_ROW,0,g.right_x-6,g.night-13,g.right_w+12,26,TRUE);
		add_item(IT_KELVIN_ROW,0,g.right_x-6,g.warmth-6,g.right_w+12,26,TRUE);
	}
}
static void layout_items(void) {
	n_items=0;
	add_item(IT_CLOSE,0,width-44,12,28,26,FALSE);
	for(int i=0;i<MODULES;i++) add_item(IT_MODULE,i,12,HEADER+12+i*60,rail_width(),52,FALSE);
	double cx=CX(),cw=CW();
	if(module==SYSTEMS_NETWORK) {layout_network();return;}
	if(module==SYSTEMS_POWER) {layout_power();return;}
	if(module==SYSTEMS_SOUND) {
		if(transmit_session_count()) add_item(IT_TX_STOP,0,cx+cw-104,HEADER+22,104,28,TRUE);
		if(sound_error || !sound_known) return;
		struct sound_rows r=sound_rows();
		for(int i=0;i<r.ns;i++) add_item(IT_SINK,i,cx-6,r.out_rows+i*ROW-2,cw+12,36,TRUE);
		add_item(IT_OUT_MUTE,0,cx+GUT,r.out_level,30,26,FALSE);
		add_item(IT_OUT_LEVEL,0,cx-6,r.out_level-4,cw+12,34,TRUE);
		for(int i=0;i<r.nr;i++) add_item(IT_SOURCE,i,cx-6,r.in_rows+i*ROW-2,cw+12,36,TRUE);
		add_item(IT_IN_MUTE,0,cx+GUT,r.in_level,30,26,FALSE);
		add_item(IT_IN_LEVEL,0,cx-6,r.in_level-4,cw+12,34,TRUE);
		return;
	}
	enum bt_state st=bt_state(NULL);
	if(st==BT_LOADING || st==BT_NO_ADAPTER) return;
	struct bt_rows r=bt_rows();
	if(st!=BT_BLOCKED) {
		add_item(IT_POWER,0,cx+cw-104,r.adapter+6,48,26,FALSE);
		add_item(IT_POWER,1,cx+cw-50,r.adapter+6,48,26,FALSE);
		add_item(IT_POWER,2,cx-6,r.adapter-2,cw+12,40,TRUE);
	}
	if(st!=BT_ON) return;
	GPtrArray *p=bt_paired();
	for(int i=0;i<r.np;i++) {
		add_item(IT_PAIRED_ACT,i,cx+cw-100,r.paired+i*BT_ROW+4,100,26,FALSE);
		add_item(IT_PAIRED,i,cx-6,r.paired+i*BT_ROW-3,cw+12,40,TRUE);
	}
	(void)p;
	add_item(IT_SCAN,0,cx+cw-64,r.near_label-13,64,26,TRUE);
	if(card_shown()) {
		const struct bt_pairing *pp=bt_pairing();
		double py=r.near+4;
		if(pp->prompt==BT_PROMPT_CONFIRM || pp->prompt==BT_PROMPT_PIN || pp->prompt==BT_PROMPT_PASSKEY)
			add_item(IT_CONFIRM,0,cx+cw-86,py+70,80,26,TRUE);
		add_item(IT_REJECT,0,cx+cw-170,py+70,76,26,TRUE);
		return;
	}
	int unnamed=0;
	GPtrArray *near=bt_nearby(&unnamed);
	double ax,ay,R;radar_geometry(r.near,&ax,&ay,&R);
	for(guint i=0;i<near->len && i<12;i++) {
		double x,y;radar_point(i,g_ptr_array_index(near,i),ax,ay,R,&x,&y);
		add_item(IT_NEAR,i,x-10,y-14,96,46,TRUE);
	}
}
static int needed_height(void) {
	int h=BOARD_MIN_HEIGHT;
	h=MAX(h,(int)sound_rows().bottom+FOOTER);
	h=MAX(h,(int)bt_rows().bottom+FOOTER);
	h=MAX(h,(int)net_rows().tail+24+FOOTER);
	if(module==SYSTEMS_POWER) h=MAX(h,(int)power_geo().bottom+FOOTER);
	return MIN(h,avail_height);
}
static void resize(void) {
	if(!canvas || resizing) return;
	int h=needed_height();
	int cur=-1;gtk_widget_get_size_request(canvas,NULL,&cur);
	shown_h=h;
	if(cur!=h) {gtk_widget_set_size_request(canvas,width,h);if(on_region && open) on_region();}
}
static struct item *find_item(int kind,int index) {
	for(int i=0;i<n_items;i++) if(items[i].kind==kind && items[i].index==index) return &items[i];
	return NULL;
}
static int focus_position(void) {
	int pos=-1,n=0;
	for(int i=0;i<n_items;i++) if(items[i].focusable) {
		if(items[i].kind==focus_kind && items[i].index==focus_index) pos=n;
		n++;
	}
	return pos;
}
static void focus_nth(int n) {
	int k=0;
	for(int i=0;i<n_items;i++) if(items[i].focusable) {
		if(k==n) {focus_kind=items[i].kind;focus_index=items[i].index;return;}
		k++;
	}
}
static int focus_count(void) {int n=0;for(int i=0;i<n_items;i++) n+=items[i].focusable;return n;}
// Keep focus on the same item across updates, else the nearest one.
static void focus_fix(void) {
	if(focus_position()>=0) return;
	int count=focus_count();
	if(!count) {focus_kind=0;return;}
	// Prefer the default device or the paired list on a fresh module.
	if(module==SYSTEMS_SOUND) {
		struct snd *d=snd_default(sinks);
		int idx=d?snd_index(sinks,d->name):0;
		if(find_item(IT_SINK,idx)) {focus_kind=IT_SINK;focus_index=idx;return;}
	}
	if(card_shown() && find_item(IT_CONFIRM,0)) {focus_kind=IT_CONFIRM;focus_index=0;return;}
	// Network starts on the first network row, so Enter never turns Wi-Fi off by surprise.
	if(module==SYSTEMS_NETWORK) for(int i=0;i<n_items;i++) if(items[i].kind==IT_NET) {focus_kind=IT_NET;focus_index=items[i].index;return;}
	focus_nth(0);
}

/* ---------- glow (highlight) animation ---------- */
static double *glow_slot(int key) {
	for(int i=0;i<n_glows;i++) if(glows[i].key==key) return &glows[i].a;
	if(n_glows>=MAX_ITEMS) return NULL;
	glows[n_glows]=(struct glow){key,0};
	return &glows[n_glows++].a;
}
static double glow_of(int kind,int index) {
	for(int i=0;i<n_glows;i++) if(glows[i].key==key_of(kind,index)) return glows[i].a;
	return 0;
}
static void glows_snap(void) {
	for(int i=0;i<n_items;i++) if(items[i].focusable) glow_slot(key_of(items[i].kind,items[i].index));
	for(int i=0;i<n_glows;i++) {
		int kind=glows[i].key/256,index=glows[i].key%256;
		glows[i].a=open && kind==focus_kind && index==focus_index && find_item(kind,index)?1:0;
	}
}
static gboolean glows_step(double dt) {
	gboolean moving=FALSE;
	// Drop settled glows of items that are gone (scrolled network rows).
	int kept=0;
	for(int i=0;i<n_glows;i++)
		if(glows[i].a>0 || find_item(glows[i].key/256,glows[i].key%256)) glows[kept++]=glows[i];
	n_glows=kept;
	for(int i=0;i<n_items;i++) if(items[i].focusable) glow_slot(key_of(items[i].kind,items[i].index));
	for(int i=0;i<n_glows;i++) {
		int kind=glows[i].key/256,index=glows[i].key%256;
		gboolean on=open && ((kind==focus_kind && index==focus_index) || glows[i].key==hover_key) && find_item(kind,index);
		double target=on?1:0,a=glows[i].a;
		if(!motion) a=target;
		else if(a<target) a=MIN(target,a+dt/FADE_IN_MS);
		else if(a>target) a=MAX(target,a-dt/FADE_OUT_MS);
		glows[i].a=a;
		if(a!=target) moving=TRUE;
	}
	return moving;
}

/* ---------- power drawing ---------- */
// Readings on the display: Atlas reads in amber, Classic in the lit signal.
static unsigned reading_ink(void) {return shell.machined?shell.accent:lit_ink();}
static unsigned reserve_ink(void) {return shell.machined?shell_mix(shell.danger,shell.warn,.45):shell.warn;}
static unsigned cool_ink(void) {return shell_mix(shell.text,SHELL_WHITE,.4);}
static unsigned warm_ink(void) {return shell_mix(shell.warn,shell.danger,.35);}
static char *span_text(gint64 s) {
	return s>=3600?g_strdup_printf("%d h %02d m",(int)(s/3600),(int)(s%3600/60)):g_strdup_printf("%d m",(int)MAX(1,s/60));
}
static char *clock_after(gint64 s) {
	g_autoptr(GDateTime) t=g_date_time_new_now_local(),at=g_date_time_add_seconds(t,(double)s);
	return g_date_time_format(at,"%H:%M");
}
static char *power_status_line(void) {
	const struct power_info *pi=power_info();
	if(pi->battery==POWER_LOADING) return g_strdup("Loading…");
	if(pi->battery==POWER_NO_SERVICE) return g_strdup("Unavailable");
	if(pi->battery==POWER_NO_BATTERY) return g_strdup("On AC power");
	int pct=(int)floor(pi->percent);
	if(pi->charge==POWER_FULL) return g_strdup_printf("%d%% · on AC",pct);
	if(pi->charge==POWER_CHARGING) return g_strdup_printf("Charging · %d%%",pct);
	if(pi->to_empty>0) {g_autofree char *left=span_text(pi->to_empty);return g_strdup_printf("%d%% · %s left",pct,left);}
	return g_strdup_printf("%d%% · on battery",pct);
}
static void section(cairo_t *cr,const char *label,double x,double y) {
	text(cr,label,x,y,0,10,PANGO_WEIGHT_SEMIBOLD,dim_ink(),1,0,FALSE);
}
static void cell(cairo_t *cr,double x,double y,double w,double h,unsigned rgb,double a) {
	chamfer(cr,x,y,w,h,MIN(1.5,MIN(w,h)/3));rgba(cr,rgb,a);cairo_fill(cr);
}
static void draw_title(cairo_t *cr,const struct power_info *pi,struct power_geo g) {
	text(cr,"POWER",g.x0,g.title,0,18,PANGO_WEIGHT_NORMAL,shell.text,1,0,TRUE);
	const char *state=pi->battery==POWER_BATTERY?(pi->charge==POWER_CHARGING?"On AC · charging":
		pi->charge==POWER_FULL?"On AC power":"On battery"):pi->battery==POWER_NO_BATTERY?"No system battery · AC":"";
	text(cr,state,g.x0+g.w,g.title,0,12,PANGO_WEIGHT_NORMAL,dim_ink(),1,1,FALSE);
}
static void draw_chart(cairo_t *cr,const struct power_info *pi,struct power_geo g,unsigned ink) {
	double gx=g.chart_x,gw=g.chart_w,gy=g.chart_y,gh=g.chart_h;
	if(gw<110) return;
	section(cr,"LAST 2 H · PROJECTION",gx,g.cells);
	chamfer(cr,gx,gy,gw,gh,5);rgba(cr,shell.well,.6);cairo_fill_preserve(cr);rgba(cr,steel(.6),1);cairo_set_line_width(cr,1);cairo_stroke(cr);
	for(int i=1;i<4;i++) {cairo_rectangle(cr,gx+2,floor(gy+gh*i/4.),gw-4,1);rgba(cr,steel(.85),1);cairo_fill(cr);}
	g_autoptr(GDateTime) start=g_date_time_new_now_local(),from=g_date_time_add_hours(start,-2);
	g_autofree char *t0s=g_date_time_format(from,"%H:%M");
	text(cr,t0s,gx+10,gy+gh+12,0,10,PANGO_WEIGHT_NORMAL,faint_ink(),1,0,FALSE);
	text(cr,"now",gx+10+(gw-20)*.72,gy+gh+12,0,10,PANGO_WEIGHT_NORMAL,faint_ink(),1,2,FALSE);
	if(pi->battery!=POWER_BATTERY) {
		// No battery, no history: the frame stays so the board keeps its shape.
		const char *msg=pi->battery==POWER_NO_BATTERY?"No battery history · this machine runs on AC power":
			pi->battery==POWER_NO_SERVICE?"No history · UPower is not running":"Reading the battery…";
		text(cr,msg,gx+gw/2,gy+gh/2,gw-24,11,PANGO_WEIGHT_NORMAL,dim_ink(),1,2,FALSE);
		return;
	}
	gint64 now=g_get_real_time()/G_USEC_PER_SEC,t0=now-7200;
	double span=7200/.72;
	#define PX(t) (gx+10+(gw-20)*(((t)-t0)/span))
	#define PY(v) (gy+gh-10-(gh-20)*(v)/100.)
	gboolean any=FALSE;
	for(int i=0;i<pi->history_len;i++) {
		const struct power_sample *s=&pi->history[i];
		if(s->time<t0) continue;
		if(!any) cairo_move_to(cr,PX(s->time),PY(s->percent)); else cairo_line_to(cr,PX(s->time),PY(s->percent));
		any=TRUE;
	}
	if(any) {cairo_line_to(cr,PX(now),PY(pi->percent));rgba(cr,ink,1);cairo_set_line_width(cr,2);cairo_stroke(cr);}
	cairo_arc(cr,PX(now),PY(pi->percent),3.5,0,2*G_PI);rgba(cr,ink,1);cairo_fill(cr);
	gint64 to=pi->charge==POWER_CHARGING?pi->to_full:pi->charge==POWER_DISCHARGING?pi->to_empty:0;
	if(to>0) {
		double end=pi->charge==POWER_CHARGING?100:0,tx=MIN(now+to,t0+span),v=pi->percent+(end-pi->percent)*((tx-now)/(double)to);
		double dash[]={4,4};
		cairo_save(cr);chamfer(cr,gx,gy,gw,gh,5);cairo_clip(cr);
		cairo_move_to(cr,PX(now),PY(pi->percent));cairo_line_to(cr,PX(tx),PY(v));
		cairo_set_dash(cr,dash,2,0);rgba(cr,ink,.7);cairo_set_line_width(cr,1.5);cairo_stroke(cr);cairo_restore(cr);
		g_autofree char *at=clock_after(to);
		g_autofree char *lab=g_strdup_printf(pi->charge==POWER_CHARGING?"full %s":"empty ≈ %s",at);
		text(cr,lab,gx+gw-12,pi->charge==POWER_CHARGING?gy+16:gy+gh-24,0,11,PANGO_WEIGHT_SEMIBOLD,ink,1,1,FALSE);
	}
	if(!any) text(cr,"Collecting history…",gx+gw/2,gy+gh/2,gw-24,11,PANGO_WEIGHT_NORMAL,faint_ink(),1,2,FALSE);
	#undef PX
	#undef PY
}
static void draw_battery(cairo_t *cr,const struct power_info *pi,struct power_geo g) {
	double cx=g.x0;
	section(cr,"CELLS",cx,g.cells);
	double cw=g.wide?64:46,ch=g.wide?12:9,step=g.wide?15:12;
	double tx=cx+cw+(g.wide?18:14),tw=(g.wide?g.right_x-24:g.chart_x-12)-tx;
	if(pi->battery!=POWER_BATTERY) {
		// On AC every cell reads full, as on the preview's desktop state.
		gboolean ac=pi->battery==POWER_NO_BATTERY;
		for(int i=0;i<10;i++) cell(cr,cx,g.cells+12+i*step,cw,ch,ac?reading_ink():shell_mix(shell.glass,dim_ink(),.18),1);
		if(ac) {
			glyph(cr,"plug",tx,g.cells+(g.wide?30:24),g.wide?1.3:1.1,reading_ink(),1);
			text(cr,"AC",tx+(g.wide?32:28),g.cells+(g.wide?44:36),0,g.wide?30:24,PANGO_WEIGHT_SEMIBOLD,reading_ink(),1,0,FALSE);
			text(cr,"No system battery",tx,g.cells+(g.wide?74:62),tw,12,PANGO_WEIGHT_SEMIBOLD,shell.text,1,0,FALSE);
			text(cr,"Runs on AC power",tx,g.cells+(g.wide?94:80),tw,11,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		} else {
			text(cr,pi->battery==POWER_NO_SERVICE?"Battery unavailable":"Reading the battery…",tx,g.cells+36,tw,13,
				PANGO_WEIGHT_SEMIBOLD,shell.text,1,0,FALSE);
			if(pi->battery==POWER_NO_SERVICE)
				text(cr,"UPower is not running on the system bus.",tx,g.cells+56,tw,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		}
		draw_chart(cr,pi,g,reading_ink());
		return;
	}
	int pct=(int)floor(pi->percent);
	gboolean reserve=pi->charge==POWER_DISCHARGING && pct<=POWER_RESERVE_PERCENT;
	unsigned ink=reserve?reserve_ink():reading_ink();
	// Ten cells, filled from the bottom; the next cell is dashed while charging.
	for(int i=0;i<10;i++) {
		double cy=g.cells+12+i*step;
		gboolean on=pi->charge==POWER_FULL || pct>=(10-i)*10-5;
		cell(cr,cx,cy,cw,ch,on?ink:shell_mix(shell.glass,ink,.14),1);
		if(pi->charge==POWER_CHARGING && !on && (i==9 || pct>=(10-i-1)*10-5)) {
			double dash[]={3,2};
			chamfer(cr,cx+.5,cy+.5,cw-1,ch-1,1.5);cairo_set_dash(cr,dash,2,0);rgba(cr,ink,1);cairo_set_line_width(cr,1);cairo_stroke(cr);
			cairo_set_dash(cr,NULL,0,0);
		}
	}
	g_autofree char *pc=g_strdup_printf("%d%%",pct);
	text(cr,pc,tx,g.cells+(g.wide?44:36),0,g.wide?30:24,PANGO_WEIGHT_SEMIBOLD,ink,1,0,FALSE);
	g_autofree char *line=NULL;
	if(pi->charge==POWER_FULL) line=g_strdup("Full · on AC power");
	else if(pi->charge==POWER_CHARGING) {
		g_autofree char *at=pi->to_full>0?clock_after(pi->to_full):NULL;
		line=at?g_strdup_printf("Full at %s",at):g_strdup("Charging");
	} else if(pi->to_empty>0) {g_autofree char *left=span_text(pi->to_empty);line=g_strdup_printf("%s left",left);}
	else line=g_strdup("On battery");
	double ly=g.cells+(g.wide?74:62);
	text(cr,line,tx,ly,tw,12,PANGO_WEIGHT_SEMIBOLD,reserve?ink:shell.text,1,0,FALSE);
	g_autofree char *health=pi->health>0 && pi->cycles>0?g_strdup_printf("Health %d%% · %d cycles",(int)lround(pi->health),pi->cycles):
		pi->health>0?g_strdup_printf("Health %d%%",(int)lround(pi->health)):NULL;
	if(health) {text(cr,health,tx,ly+20,tw,11,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);ly+=20;}
	if(pi->critical) {
		g_autofree char *c=g_strdup_printf("Critical action: %s",pi->critical);
		text(cr,c,tx,ly+18,tw,10,PANGO_WEIGHT_NORMAL,faint_ink(),1,0,FALSE);
	}
	draw_chart(cr,pi,g,ink);
}
static double power_glow(int kind) {return power_keys?glow_of(kind,0):0;}
static void draw_profile(cairo_t *cr,const struct power_info *pi,struct power_geo g) {
	section(cr,"PROFILE",g.x0,g.prof);
	if(pi->profiles) {double bx,by,bw,bh;profile_bounds(&bx,&by,&bw,&bh);item_highlight(cr,bx,by,bw,bh,power_glow(IT_PROFILE_ROW));}
	if(!pi->profiles) {
		text(cr,"Power profiles unavailable",g.x0,g.prof+30,g.prof_w,13,PANGO_WEIGHT_SEMIBOLD,shell.text,1,0,FALSE);
		text(cr,"power-profiles-daemon is not running.",g.x0,g.prof+48,g.prof_w,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		return;
	}
	double dx=g.dial_x,dy=g.dial_y,R=g.R;
	cairo_new_sub_path(cr);cairo_arc(cr,dx,dy,R,-2.6,-.54);rgba(cr,steel(.4),1);cairo_set_line_width(cr,1.2);cairo_stroke(cr);
	cairo_new_sub_path(cr);cairo_arc(cr,dx,dy,R-8,-2.6,-.54);rgba(cr,steel(.75),1);cairo_set_line_width(cr,1);cairo_stroke(cr);
	for(double a=-2.6;a<=-.53;a+=.1035) {
		cairo_move_to(cr,dx+cos(a)*(R-3),dy+sin(a)*(R-3));cairo_line_to(cr,dx+cos(a)*(R+3),dy+sin(a)*(R+3));
	}
	rgba(cr,steel(.6),1);cairo_set_line_width(cr,1);cairo_stroke(cr);
	int active=-1,pending=-1;
	for(int i=0;i<3;i++) {
		if(!g_strcmp0(pi->profile,profile_names[i])) active=i;
		if(!g_strcmp0(pi->pending_profile,profile_names[i])) pending=i;
	}
	for(int i=0;i<3;i++) {
		gboolean off=i==2 && !pi->has_performance;
		cairo_arc(cr,dx+cos(profile_angle[i])*R,dy+sin(profile_angle[i])*R,i==active?4.5:3,0,2*G_PI);
		rgba(cr,i==active?reading_ink():steel(.3),off?.4:1);cairo_fill(cr);
		double x,y,w,h;profile_box(i,&x,&y,&w,&h);
		if(hover_key==key_of(IT_PROFILE,i) && !off) corners(cr,x,y,w,h,6,2.5,shell.edge,1,1);
		text(cr,profile_labels[i],x+w/2,y+h/2,0,10,PANGO_WEIGHT_SEMIBOLD,
			i==active?reading_ink():i==pending?lit_ink():off?faint_ink():dim_ink(),1,2,FALSE);
	}
	if(active>=0) {
		double target=profile_angle[active];
		if(needle_shown<-10 || !motion || !open) {needle_shown=needle_to=target;needle_run=FALSE;}
		else if(target!=needle_to) {needle_from=needle_shown;needle_to=target;needle_t0=0;needle_run=TRUE;ensure_tick();}
		double na=needle_shown;
		cairo_move_to(cr,dx,dy);cairo_line_to(cr,dx+cos(na)*(R-12),dy+sin(na)*(R-12));
		rgba(cr,reading_ink(),1);cairo_set_line_width(cr,2.4);cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);cairo_stroke(cr);
		cairo_set_line_cap(cr,CAIRO_LINE_CAP_BUTT);
	}
	if(pending>=0) {
		double dash[]={3,3};
		cairo_move_to(cr,dx,dy);cairo_line_to(cr,dx+cos(profile_angle[pending])*(R-12),dy+sin(profile_angle[pending])*(R-12));
		cairo_set_dash(cr,dash,2,0);rgba(cr,lit_ink(),1);cairo_set_line_width(cr,1.5);cairo_stroke(cr);cairo_set_dash(cr,NULL,0,0);
	}
	cairo_arc(cr,dx,dy,7,0,2*G_PI);rgba(cr,shell.well,1);cairo_fill_preserve(cr);rgba(cr,steel(.3),1);cairo_set_line_width(cr,1.2);cairo_stroke(cr);
	const char *names[]={"Power saver","Balanced","Performance"};
	text(cr,pending>=0?"Switching…":active>=0?names[active]:pi->profile?pi->profile:"—",dx,dy+24,g.prof_w,13,PANGO_WEIGHT_SEMIBOLD,
		pending>=0?lit_ink():shell.text,1,2,FALSE);
	const char *note=pi->profile_error?pi->profile_error:pi->degraded;
	if(note) text(cr,note,dx,dy+40,g.prof_w,10,PANGO_WEIGHT_NORMAL,shell.warn,1,2,FALSE);
}
// Brightness and warmth share one ladder: span, cells, height, end marks and value column.
static void ladder_ends(cairo_t *cr,struct power_geo g,double yc,gboolean warm) {
	double lx=g.right_x+7,rx=g.right_x+g.right_w-7;
	if(warm) {
		cairo_arc(cr,lx,yc,3.4,0,2*G_PI);rgba(cr,cool_ink(),1);cairo_fill(cr);
		cairo_arc(cr,rx,yc,5,0,2*G_PI);rgba(cr,warm_ink(),1);cairo_fill(cr);
		return;
	}
	glyph(cr,"sun",lx-6.2,yc-6.2,.62,dim_ink(),1);
	glyph(cr,"sun",rx-9.2,yc-9.2,.92,shell.text,1);
}
static void draw_ladder(cairo_t *cr,double y,int lit,gboolean warm,double alpha) {
	double lx=ladder_x(),sw=ladder_w()/LADDER;
	for(int i=0;i<LADDER;i++) {
		unsigned c=warm?shell_mix(cool_ink(),warm_ink(),i/(double)(LADDER-1)):shell_mix(reading_ink(),SHELL_WHITE,i/(double)LADDER*.25);
		cell(cr,lx+i*sw,y,sw-3,14,i<lit?c:shell_mix(shell.glass,c,.16),i<lit?alpha:1);
	}
}
static void draw_brightness(cairo_t *cr,const struct power_info *pi,struct power_geo g) {
	g_autofree char *head=g_strdup_printf("BRIGHTNESS%s%s",pi->backlight_name?" · ":"",pi->backlight_name?pi->backlight_name:"");
	section(cr,head,g.right_x,g.bright);
	if(!pi->backlight) {
		text(cr,"No built-in display backlight",g.right_x,g.bright+22,g.right_w,12,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		return;
	}
	item_highlight(cr,g.right_x-6,g.bright-10,g.right_w+12,46,power_glow(IT_BRIGHT_ROW));
	g_autofree char *v=g_strdup_printf("%d%%",pi->brightness_percent);
	text(cr,v,g.right_x+g.right_w,g.bright,0,11,PANGO_WEIGHT_SEMIBOLD,reading_ink(),1,1,FALSE);
	draw_ladder(cr,g.bright+18,(int)lround(pi->brightness_percent/5.),FALSE,1);
	ladder_ends(cr,g,g.bright+25,FALSE);
	if(pi->backlight_error) text(cr,pi->backlight_error,g.right_x+g.right_w*.35,g.bright,g.right_w*.5,10,PANGO_WEIGHT_NORMAL,shell.warn,1,0,FALSE);
}
static void draw_night(cairo_t *cr,const struct power_info *pi,struct power_geo g) {
	double x=g.right_x,w=g.right_w;
	section(cr,"NIGHT WATCH",x,g.night);
	if(!pi->night_available) {
		const char *title=!pi->native?"Set night light in the host desktop":pi->night_refused?
			"The display refused the Night watch table":"This display has no gamma table";
		const char *body=!pi->native?"In a nested session the host desktop owns display gamma.":pi->night_refused?
			"The driver rejected the gamma table for this output. Your colours are unchanged.":
			"The output reports no gamma ramp, so Night watch cannot warm it.";
		text(cr,title,x,g.night+22,w,12,PANGO_WEIGHT_SEMIBOLD,shell.text,1,0,FALSE);
		text(cr,body,x,g.night+40,w,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		struct item *r=find_item(IT_NIGHT_RETRY,0);
		if(r) button(cr,r->x,r->y,r->w,r->h,"Try again",NULL,FALSE,focus_kind==IT_NIGHT_RETRY,hover_key==key_of(IT_NIGHT_RETRY,0),FALSE);
		return;
	}
	item_highlight(cr,x-6,g.night-13,w+12,26,power_glow(IT_NIGHT_ROW));
	item_highlight(cr,x-6,g.warmth-6,w+12,26,power_glow(IT_KELVIN_ROW));
	const char *keys[]={"Off","On","Watch"};
	for(int i=0;i<3;i++) {
		struct item *k=find_item(IT_NIGHT,i);
		if(k) button(cr,k->x,k->y,k->w,k->h,keys[i],NULL,pi->night==(enum power_night)i,FALSE,hover_key==key_of(IT_NIGHT,i),FALSE);
	}
	g_autofree char *v=g_strdup_printf("%d K",pi->kelvin);
	text(cr,v,x+w,g.night,0,11,PANGO_WEIGHT_SEMIBOLD,reading_ink(),1,1,FALSE);
	// While Off the warmth stays readable but quiet.
	draw_ladder(cr,g.warmth,kelvin_cell(pi->kelvin)+1,TRUE,pi->night==NIGHT_OFF?.45:1);
	ladder_ends(cr,g,g.warmth+7,TRUE);
	// The 24-hour band shades the watch on the same span.
	double lx=ladder_x(),lw=ladder_w()-3,by=g.band;
	#define HX(m) (lx+lw*(m)/1440.)
	cairo_rectangle(cr,lx,by,lw,10);rgba(cr,shell.well,.7);cairo_fill(cr);
	double a=pi->night==NIGHT_WATCH?.75:.3;
	if(pi->watch_start<pi->watch_end) cairo_rectangle(cr,HX(pi->watch_start),by,HX(pi->watch_end)-HX(pi->watch_start),10);
	else {cairo_rectangle(cr,HX(pi->watch_start),by,HX(1440)-HX(pi->watch_start),10);cairo_rectangle(cr,lx,by,HX(pi->watch_end)-lx,10);}
	rgba(cr,warm_ink(),a);cairo_fill(cr);
	g_autoptr(GDateTime) t=g_date_time_new_now_local();
	double nx=HX(g_date_time_get_hour(t)*60+g_date_time_get_minute(t));
	cairo_rectangle(cr,floor(nx)-1,by-4,2,18);rgba(cr,shell.text,1);cairo_fill(cr);
	text(cr,"now",nx+5,by-8,0,9,PANGO_WEIGHT_NORMAL,shell.text,1,0,FALSE);
	for(int h=0;h<=24;h+=6) {
		g_autofree char *l=g_strdup_printf("%02d",h);
		text(cr,l,HX(h*60),by+20,0,9,PANGO_WEIGHT_NORMAL,faint_ink(),1,h==0?0:h==24?1:2,FALSE);
	}
	#undef HX
	glyph(cr,"moon",x+7-5.5,by+5-5.5,.55,dim_ink(),1);
	g_autofree char *cap=g_strdup_printf("Watch %02d:%02d → %02d:%02d · 3 s ramp · captures keep true colour",
		pi->watch_start/60,pi->watch_start%60,pi->watch_end/60,pi->watch_end%60);
	text(cr,pi->night_error?pi->night_error:cap,lx,by+38,lw,10,PANGO_WEIGHT_NORMAL,pi->night_error?shell.warn:faint_ink(),1,0,FALSE);
}
static void draw_power(cairo_t *cr) {
	const struct power_info *pi=power_info();
	struct power_geo g=power_geo();
	draw_title(cr,pi,g);
	draw_battery(cr,pi,g);
	draw_profile(cr,pi,g);
	draw_brightness(cr,pi,g);
	draw_night(cr,pi,g);
}

/* ---------- drawing ---------- */
static void draw_header(cairo_t *cr) {
	text(cr,"SYSTEMS",20,28,0,15,PANGO_WEIGHT_NORMAL,shell.text,1,0,TRUE);
	struct item *c=find_item(IT_CLOSE,0);
	if(c) button(cr,c->x,c->y,c->w,c->h,NULL,"close",FALSE,FALSE,hover_key==key_of(IT_CLOSE,0),FALSE);
	cairo_rectangle(cr,14,HEADER,width-28,1);rgba(cr,steel(.75),1);cairo_fill(cr);
	const char *names[]={"Sound","Bluetooth","Network","Power"};
	for(int i=0;i<MODULES;i++) {
		double y=HEADER+12+i*60;
		gboolean sel=module==i;
		if(sel) item_highlight(cr,12,y,rail_width(),52,1);
		else if(hover_key==key_of(IT_MODULE,i)) {cairo_rectangle(cr,12,y,rail_width(),52);rgba(cr,shell.well,.4);cairo_fill(cr);}
		g_autofree char *status=NULL;
		const char *g="bt";
		if(i==SYSTEMS_POWER) {
			g="battery";
			status=power_status_line();
		} else if(i==0) {
			struct snd *d=snd_default(sinks);
			g=d && d->muted?"speaker-muted":"speaker";
			status=sound_error?g_strdup("Unavailable"):!d?g_strdup(sound_known?"No output":"Loading…"):
				d->muted?g_strdup_printf("Muted · %s",d->desc):g_strdup_printf("%d%% · %s",d->percent,d->desc);
		} else if(i==2) {
			g="wifi";
			enum wifi_state st=wifi_state();
			const struct wifi_network *n=st==WIFI_ON?net_at(0):NULL;
			status=g_strdup(st==WIFI_LOADING?"Loading…":st==WIFI_NO_SERVICE?"Unavailable":st==WIFI_NO_ADAPTER?"No adapter":
				st==WIFI_BLOCKED?"Blocked":st==WIFI_OFF?"Off":NULL);
			if(!status) status=n && n->connected?g_strdup_printf("%s · %d%%",n->ssid,n->strength):g_strdup("Not connected");
		} else {
			enum bt_state st=bt_state(NULL);
			int on=0;GPtrArray *p=bt_paired();
			for(guint k=0;k<p->len;k++) on+=((struct bt_device *)g_ptr_array_index(p,k))->connected;
			status=g_strdup(st==BT_LOADING?"Loading…":st==BT_NO_ADAPTER?"No adapter":st==BT_BLOCKED?"Blocked":
				st==BT_OFF?"Off":NULL);
			if(!status) status=on?g_strdup_printf("On · %d connected",on):g_strdup("On");
		}
		glyph(cr,g,24,y+9,.9,sel?lit_ink():shell_mix(shell.header_ink,shell.glass,.08),1);
		text(cr,names[i],50,y+18,rail_width()-44,13,PANGO_WEIGHT_SEMIBOLD,sel?shell.text:shell.header_ink,1,0,FALSE);
		text(cr,status,50,y+36,rail_width()-44,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
	}
	cairo_rectangle(cr,12+rail_width()+12,HEADER+12,1,height-HEADER-12-FOOTER);rgba(cr,steel(.86),1);cairo_fill(cr);
}
static void draw_footer(cairo_t *cr) {
	double fy=height-36;
	cairo_rectangle(cr,14,fy-8,width-28,1);rgba(cr,steel(.75),1);cairo_fill(cr);
	struct {const char *keys[2];const char *cap;} groups[]={{{"Tab",NULL},"module"},{{"W","S"},"move"},
		{{"A","D"},module==SYSTEMS_SOUND?"level":module==SYSTEMS_POWER?"adjust":"power"},{{"Enter",NULL},"choose"},
		{{"Space",NULL},module==SYSTEMS_SOUND?"mute":"toggle"},{{"Esc",NULL},NULL}};
	if(module==SYSTEMS_NETWORK && focus_kind==IT_NET_PASS) {
		// Typing: W / A / S / D are text, so the guide names the keys that still act.
		groups[0].keys[0]="↑";groups[0].keys[1]="↓";groups[0].cap="move";
		groups[1].keys[0]="Enter";groups[1].keys[1]=NULL;groups[1].cap="join";
		groups[2].keys[0]="Ctrl";groups[2].keys[1]="V";groups[2].cap="paste";
		groups[3].keys[0]="Esc";groups[3].keys[1]=NULL;groups[3].cap="cancel";
		groups[4].keys[0]=NULL;groups[5].keys[0]=NULL;
	} else if(module==SYSTEMS_NETWORK && focus_kind==IT_NET && net_at(focus_index) && net_at(focus_index)->saved) {
		groups[4].keys[0]="Bksp";groups[4].cap="forget";
	}
	double x=16;
	for(size_t g=0;g<G_N_ELEMENTS(groups);g++) {
		if(!groups[g].keys[0]) continue;
		for(int k=0;k<2 && groups[g].keys[k];k++) {double w;keycap(cr,x,fy,groups[g].keys[k],&w);x+=w+4;}
		if(groups[g].cap) x+=text(cr,groups[g].cap,x+2,fy+10,0,10,PANGO_WEIGHT_NORMAL,faint_ink(),1,0,FALSE)+14;
		else x+=6;
		if(x>width-40) break;
	}
}
static void beam(cairo_t *cr,double sy,double ty,int style,double alpha,double head) {
	double bx=CX()+10,ex=CX()+GUT-3;
	cairo_move_to(cr,bx,sy);cairo_line_to(cr,bx,ty-10);cairo_line_to(cr,bx+10,ty);cairo_line_to(cr,ex,ty);
	if(style==1) {
		double dash[]={4,4};
		cairo_set_dash(cr,dash,2,0);rgba(cr,shell.focus,alpha);cairo_set_line_width(cr,1.4);cairo_stroke(cr);
		cairo_set_dash(cr,NULL,0,0);
		return;
	}
	cairo_path_t *p=cairo_copy_path(cr);
	rgba(cr,shell.focus,.16*alpha);cairo_set_line_width(cr,5);cairo_stroke(cr);
	cairo_append_path(cr,p);cairo_path_destroy(p);
	rgba(cr,lit_ink(),alpha);cairo_set_line_width(cr,1.4);cairo_stroke(cr);
	if(head>=0 && head<1) {
		// One bright head runs down the beam when a switch is confirmed.
		double len=(ty-10-sy)+14+(ex-bx-10),d=len*head,x=bx,y=sy+d;
		if(d>ty-10-sy) {double over=d-(ty-10-sy);if(over<14){x=bx+over*.707;y=ty-10+over*.707;}else{x=bx+10+over-14;y=ty;}}
		cairo_arc(cr,x,y,3.2,0,2*G_PI);rgba(cr,lit_ink(),1-head*.4);cairo_fill(cr);
		cairo_arc(cr,x,y,7,0,2*G_PI);rgba(cr,shell.focus,.25*(1-head));cairo_fill(cr);
	}
}
static void draw_device_row(cairo_t *cr,struct snd *s,int kind,int i,double y,int set) {
	double cx=CX(),cw=CW(),X=cx+GUT;
	item_highlight(cr,cx-6,y-2,cw+12,36,glow_of(kind,i));
	gboolean is_pending=pending[set] && !g_strcmp0(pending[set],s->name);
	radio(cr,X,y+10,s->def,is_pending);
	const char *g=!strcmp(s->icon,"speaker")?"speaker":s->icon;
	glyph(cr,g,X+20,y+6,.9,s->def?lit_ink():shell_mix(shell.header_ink,shell.glass,.08),1);
	gboolean err=row_error_name && !g_strcmp0(row_error_name,s->name);
	double right=err?MIN(200,cw*.55):is_pending?80:MIN(130,cw*.35);
	text(cr,s->desc,X+46,y+16,cw-GUT-46-right-8,13,s->def?PANGO_WEIGHT_SEMIBOLD:PANGO_WEIGHT_NORMAL,s->def?shell.text:shell.header_ink,1,0,FALSE);
	if(err) text(cr,row_error,cx+cw-4,y+16,right,10,PANGO_WEIGHT_NORMAL,shell.warn,1,1,FALSE);
	else if(is_pending) text(cr,"Switching…",cx+cw-4,y+16,0,10,PANGO_WEIGHT_SEMIBOLD,lit_ink(),1,1,FALSE);
	else text(cr,s->kind,cx+cw-4,y+16,right,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,1,FALSE);
}
static void draw_level(cairo_t *cr,int set,double y) {
	double cx=CX(),cw=CW(),X=cx+GUT;
	int level_kind=set?IT_IN_LEVEL:IT_OUT_LEVEL,mute_kind=set?IT_IN_MUTE:IT_OUT_MUTE;
	item_highlight(cr,cx-6,y-4,cw+12,34,glow_of(level_kind,0));
	struct snd *d=snd_default(set?sources:sinks);
	gboolean muted=d && d->muted;
	const char *g=set?(muted?"mic-muted":"mic"):(muted?"speaker-muted":"speaker");
	button(cr,X,y,30,26,NULL,g,muted,FALSE,hover_key==key_of(mute_kind,0),!d);
	double v=shown_level[set]>=0?shown_level[set]:d?d->percent:0;
	slider(cr,X+44,y+11,cw-GUT-104,CLAMP(v/100.,0,1),muted || !d);
	g_autofree char *pct=!d?g_strdup("—"):muted?g_strdup("Muted"):g_strdup_printf("%d%%",(int)lround(v));
	text(cr,pct,cx+cw-4,y+13,0,12,PANGO_WEIGHT_SEMIBOLD,muted||!d?dim_ink():shell.text,1,1,FALSE);
}
static void draw_transmit_row(cairo_t *cr) {
	double cx=CX(),cw=CW(),y=HEADER+36;
	unsigned tx=shell.machined?shell_mix(shell.danger,shell.warn,.45):shell.warn;
	cairo_pattern_t *glow=cairo_pattern_create_radial(cx+6,y,0,cx+6,y,9);
	cairo_pattern_add_color_stop_rgba(glow,0,(tx>>16)/255.,((tx>>8)&255)/255.,(tx&255)/255.,.6);
	cairo_pattern_add_color_stop_rgba(glow,1,(tx>>16)/255.,((tx>>8)&255)/255.,(tx&255)/255.,0);
	cairo_arc(cr,cx+6,y,9,0,2*G_PI);cairo_set_source(cr,glow);cairo_fill(cr);cairo_pattern_destroy(glow);
	cairo_arc(cr,cx+6,y,3.5,0,2*G_PI);rgba(cr,tx,1);cairo_fill(cr);
	text(cr,"TRANSMITTING",cx+22,y-7,0,10,PANGO_WEIGHT_SEMIBOLD,tx,1,0,FALSE);
	text(cr,transmit_session_summary(),cx+22,y+9,cw-140,12,PANGO_WEIGHT_SEMIBOLD,shell.text,1,0,FALSE);
	struct item *b=find_item(IT_TX_STOP,0);
	if(b) button(cr,b->x,b->y,b->w,b->h,"Stop all",NULL,FALSE,focus_kind==IT_TX_STOP,hover_key==key_of(IT_TX_STOP,0),FALSE);
	cairo_rectangle(cr,cx,HEADER+12+tx_row_height()-6,cw,1);rgba(cr,steel(.8),1);cairo_fill(cr);
}
static void draw_sound(cairo_t *cr) {
	double cx=CX(),cw=CW();
	if(transmit_session_count()) draw_transmit_row(cr);
	if(sound_error || !sound_known) {
		glyph(cr,"speaker",cx,HEADER+22,.9,dim_ink(),1);
		text(cr,sound_error?"Sound unavailable":"Loading sound devices…",cx+28,HEADER+32,cw-28,13,PANGO_WEIGHT_SEMIBOLD,shell.text,1,0,FALSE);
		if(sound_error) text(cr,sound_error,cx+28,HEADER+50,cw-28,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		return;
	}
	struct sound_rows r=sound_rows();
	for(int set=0;set<2;set++) {
		GArray *a=set?sources:sinks;
		int n=set?r.nr:r.ns;
		double label=set?r.in_label:r.out_label,rows=set?r.in_rows:r.out_rows,mark=label;
		ship(cr,cx+10,mark,.14);
		text(cr,set?"INPUT":"OUTPUT",cx+GUT,label,0,10,PANGO_WEIGHT_SEMIBOLD,dim_ink(),1,0,FALSE);
		if(set && capture_line) {
			double max=cw-GUT-70,tw=MIN(max,text(cr,capture_line,cx+cw,label,max,10,PANGO_WEIGHT_SEMIBOLD,
				capture_in_use?shell_mix(shell.accent,shell.glass,.08):dim_ink(),1,1,FALSE));
			if(capture_in_use) {cairo_arc(cr,cx+cw-tw-8,label,3,0,2*G_PI);rgba(cr,shell_mix(shell.accent,shell.glass,.08),1);cairo_fill(cr);}
		}
		struct snd *d=snd_default(a);
		int di=d?snd_index(a,d->name):-1;
		gboolean waiting=pending[set]!=NULL;
		if(di>=0 && di<n) {
			double head=head_level==set?head_t:-1;
			beam(cr,mark+9,rows+di*ROW+16,0,waiting||d->muted?.3:1,head);
		}
		int pi=waiting?snd_index(a,pending[set]):-1;
		if(pi>=0 && pi<n) beam(cr,mark+9,rows+pi*ROW+16,1,1,-1);
		if(!n) text(cr,set?"No microphones":"No outputs",cx+GUT,rows+16,0,12,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		for(int i=0;i<n;i++) draw_device_row(cr,&g_array_index(a,struct snd,i),set?IT_SOURCE:IT_SINK,i,rows+i*ROW,set);
		draw_level(cr,set,set?r.in_level:r.out_level);
	}
}
static void draw_message(cairo_t *cr,const char *g,const char *title,const char *body) {
	double cx=CX(),cw=CW();
	glyph(cr,g,cx,HEADER+22,.9,dim_ink(),1);
	text(cr,title,cx+28,HEADER+32,cw-28,13,PANGO_WEIGHT_SEMIBOLD,shell.text,1,0,FALSE);
	if(body) text(cr,body,cx+28,HEADER+50,cw-28,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
}
static void draw_radar(cairo_t *cr,double ny,GPtrArray *near,int unnamed) {
	double ax,ay,R;radar_geometry(ny,&ax,&ay,&R);
	double a0=-165*G_PI/180,a1=-15*G_PI/180;
	cairo_move_to(cr,ax,ay);cairo_arc(cr,ax,ay,R,a0,a1);cairo_close_path(cr);
	rgba(cr,shell_mix(shell.focus,shell.glass,.72),.12);cairo_fill_preserve(cr);rgba(cr,steel(.52),1);cairo_set_line_width(cr,1);cairo_stroke(cr);
	for(int i=1;i<3;i++) {cairo_new_sub_path(cr);cairo_arc(cr,ax,ay,R*(i==1?.36:.68),a0,a1);}
	rgba(cr,steel(.65),1);cairo_stroke(cr);
	for(int d=-130;d<=-50;d+=40) {
		cairo_move_to(cr,ax,ay);cairo_line_to(cr,ax+R*cos(d*G_PI/180),ay+R*sin(d*G_PI/180));
	}
	rgba(cr,steel(.8),1);cairo_stroke(cr);
	text(cr,"Near",ax+R*.36*cos(a0)-4,ay+R*.36*sin(a0)+10,0,9,PANGO_WEIGHT_NORMAL,faint_ink(),1,1,FALSE);
	text(cr,"Far",ax+R*cos(a0)-4,ay+R*sin(a0)+10,0,9,PANGO_WEIGHT_NORMAL,faint_ink(),1,1,FALSE);
	if(bt_scanning()) {
		// The sweep turns only while discovery runs.
		double s=motion?sweep:.55,a=a0+(a1-a0)*s;
		for(int k=0;k<3;k++) {
			double from=a-(k+1)*8*G_PI/180,to=a-k*8*G_PI/180;
			if(to<a0) continue;
			cairo_move_to(cr,ax,ay);cairo_arc(cr,ax,ay,R,MAX(a0,from),to);cairo_close_path(cr);
			rgba(cr,shell.focus,(double[]){.15,.08,.04}[k]);cairo_fill(cr);
		}
		cairo_move_to(cr,ax,ay);cairo_line_to(cr,ax+R*cos(a),ay+R*sin(a));
		rgba(cr,lit_ink(),.85);cairo_set_line_width(cr,1.3);cairo_stroke(cr);
	}
	for(int i=0;i<unnamed && i<8;i++) {
		double deg=-150+i*17,r=R*(.82+(i%3)*.06);
		cairo_arc(cr,ax+r*cos(deg*G_PI/180),ay+r*sin(deg*G_PI/180),2,0,2*G_PI);
		rgba(cr,dim_ink(),.45);cairo_fill(cr);
	}
	for(guint i=0;i<near->len && i<12;i++) {
		struct bt_device *d=g_ptr_array_index(near,i);
		double x,y;radar_point(i,d,ax,ay,R,&x,&y);
		item_highlight(cr,x-10,y-14,96,46,glow_of(IT_NEAR,i));
		cairo_arc(cr,x,y,6,0,2*G_PI);rgba(cr,shell.focus,.5);cairo_set_line_width(cr,1);cairo_stroke(cr);
		cairo_arc(cr,x,y,3.2,0,2*G_PI);rgba(cr,lit_ink(),1);cairo_fill(cr);
		text(cr,d->name,x+12,y-2,80,11,PANGO_WEIGHT_SEMIBOLD,shell.text,1,0,FALSE);
		if(d->error) text(cr,d->error,x+12,y+11,180,9,PANGO_WEIGHT_NORMAL,shell.warn,1,0,FALSE);
		else if(d->busy) text(cr,d->status,x+12,y+11,80,9,PANGO_WEIGHT_NORMAL,lit_ink(),1,0,FALSE);
		else if(glow_of(IT_NEAR,i)>.5) {
			double w;keycap(cr,x+10,y+8,"Enter",&w);
			text(cr,"Pair",x+14+w,y+18,0,10,PANGO_WEIGHT_SEMIBOLD,lit_ink(),1,0,FALSE);
		}
	}
	ship(cr,ax,ay-8,.16);
	if(unnamed) {
		g_autofree char *count=g_strdup_printf("%d unnamed",unnamed);
		text(cr,count,CX()+CW(),ay-4,0,10,PANGO_WEIGHT_NORMAL,faint_ink(),1,1,FALSE);
	}
}
static void draw_card(cairo_t *cr,double py) {
	const struct bt_pairing *p=bt_pairing();
	double cx=CX(),cw=CW(),a=motion?card_alpha:1;
	cairo_push_group(cr);
	chamfer(cr,cx-6,py,cw+12,108,6);
	rgba(cr,shell_mix(shell.well,shell.glass,.35),.85);cairo_fill_preserve(cr);rgba(cr,shell.focus,.7);cairo_set_line_width(cr,1);cairo_stroke(cr);
	glyph(cr,"speaker-box",cx+4,py+12,.9,lit_ink(),1);
	g_autofree char *head=g_strdup_printf("Pair with %s?",p->name?p->name:"device");
	text(cr,head,cx+30,py+22,cw-80,13,PANGO_WEIGHT_SEMIBOLD,shell.text,1,0,FALSE);
	const char *line=p->prompt==BT_PROMPT_CONFIRM?"Confirm the code shows on the device.":
		p->prompt==BT_PROMPT_DISPLAY?"Type this code on the device.":
		p->prompt==BT_PROMPT_PIN?"Type the device's PIN, then Enter.":
		p->prompt==BT_PROMPT_PASSKEY?"Type the passkey shown on the device, then Enter.":"Waiting for the device…";
	text(cr,line,cx+30,py+40,cw-40,11,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
	const char *code=p->prompt==BT_PROMPT_PIN || p->prompt==BT_PROMPT_PASSKEY?entry:p->code;
	if(code && *code) {
		char spaced[24]={0};
		size_t n=strlen(code),k=0;
		for(size_t i=0;i<n && k<sizeof spaced-2;i++) {if(n==6 && i==3) spaced[k++]=' ';spaced[k++]=code[i];}
		text(cr,spaced,cx+30,py+80,0,24,PANGO_WEIGHT_SEMIBOLD,lit_ink(),1,0,FALSE);
	} else if(p->prompt==BT_PROMPT_PIN || p->prompt==BT_PROMPT_PASSKEY) {
		cairo_rectangle(cr,cx+30,py+90,2,-20);rgba(cr,lit_ink(),1);cairo_fill(cr);
	}
	if(p->deadline) {
		gint64 left=(p->deadline-g_get_monotonic_time())/G_USEC_PER_SEC;
		g_autofree char *s=g_strdup_printf("%d s",(int)MAX(0,left));
		text(cr,s,cx+cw-6,py+18,0,10,PANGO_WEIGHT_NORMAL,faint_ink(),1,1,FALSE);
	}
	struct item *c=find_item(IT_CONFIRM,0),*r=find_item(IT_REJECT,0);
	if(r) button(cr,r->x,r->y,r->w,r->h,c?"Reject":"Cancel",NULL,FALSE,focus_kind==IT_REJECT,hover_key==key_of(IT_REJECT,0),FALSE);
	if(c) button(cr,c->x,c->y,c->w,c->h,"Confirm",NULL,FALSE,focus_kind==IT_CONFIRM,hover_key==key_of(IT_CONFIRM,0),FALSE);
	cairo_pop_group_to_source(cr);
	cairo_paint_with_alpha(cr,a);
}
static void draw_bluetooth(cairo_t *cr) {
	const char *adapter=NULL;
	enum bt_state st=bt_state(&adapter);
	double cx=CX(),cw=CW();
	if(st==BT_LOADING) {draw_message(cr,"bt","Looking for Bluetooth…",NULL);return;}
	if(st==BT_NO_ADAPTER) {draw_message(cr,"bt","No Bluetooth adapter","bluetoothd is not running or no adapter is present.");return;}
	struct bt_rows r=bt_rows();
	item_highlight(cr,cx-6,r.adapter-2,cw+12,40,glow_of(IT_POWER,2));
	text(cr,"Adapter",cx,r.adapter+12,0,13,PANGO_WEIGHT_SEMIBOLD,shell.text,1,0,FALSE);
	text(cr,adapter?adapter:"Bluetooth",cx,r.adapter+28,cw-180,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
	if(st==BT_BLOCKED) {
		text(cr,"Bluetooth is blocked by the system",cx,r.adapter+50,cw,12,PANGO_WEIGHT_SEMIBOLD,shell.warn,1,0,FALSE);
		text(cr,"Airplane mode or a hardware switch.",cx,r.adapter+66,cw,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		return;
	}
	text(cr,"Power",cx+cw-112,r.adapter+19,0,10,PANGO_WEIGHT_SEMIBOLD,dim_ink(),1,1,FALSE);
	gboolean busy=bt_powering();
	for(int i=0;i<2;i++) {
		struct item *b=find_item(IT_POWER,i);
		if(b) button(cr,b->x,b->y,b->w,b->h,i?"On":"Off",NULL,(st==BT_ON)==i,FALSE,hover_key==key_of(IT_POWER,i),busy);
	}
	if(bt_adapter_error()) text(cr,bt_adapter_error(),cx,r.adapter+50,cw,10,PANGO_WEIGHT_NORMAL,shell.warn,1,0,FALSE);
	if(st!=BT_ON) {
		text(cr,"Turn Bluetooth on to see paired devices.",cx,r.paired_label+4,cw,11,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		return;
	}
	text(cr,"PAIRED",cx,r.paired_label,0,10,PANGO_WEIGHT_SEMIBOLD,dim_ink(),1,0,FALSE);
	GPtrArray *p=bt_paired();
	if(!r.np) text(cr,"No paired devices yet.",cx,r.paired+16,0,11,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
	for(int i=0;i<r.np;i++) {
		struct bt_device *d=g_ptr_array_index(p,i);
		double y=r.paired+i*BT_ROW;
		item_highlight(cr,cx-6,y-3,cw+12,40,glow_of(IT_PAIRED,i));
		glyph(cr,bt_glyph(d->icon),cx+2,y+7,.9,d->connected?lit_ink():shell_mix(shell.header_ink,shell.glass,.08),1);
		text(cr,d->name,cx+30,y+11,cw-150,13,PANGO_WEIGHT_SEMIBOLD,d->connected?shell.text:shell.header_ink,1,0,FALSE);
		const char *status=forget_armed && !g_strcmp0(forget_armed,d->path)?"Press Backspace again to forget":d->error?d->error:d->status;
		unsigned ink=d->error || (forget_armed && !g_strcmp0(forget_armed,d->path))?shell.warn:d->connected?shell.focus:dim_ink();
		double sw=text(cr,status,cx+30,y+26,cw-150,10,PANGO_WEIGHT_NORMAL,ink,1,0,FALSE);
		if(d->connected && d->battery>=0 && !d->error && !d->busy) {
			double bx=cx+30+sw+8;
			cairo_rectangle(cr,bx+.5,y+22.5,18,8);rgba(cr,steel(.25),1);cairo_set_line_width(cr,1);cairo_stroke(cr);
			cairo_rectangle(cr,bx+18.5,y+24.5,2,4);cairo_fill(cr);
			cairo_rectangle(cr,bx+2,y+24,15*d->battery/100.,5);rgba(cr,d->battery<20?shell.warn:shell_mix(shell.focus,shell.glass,.18),1);cairo_fill(cr);
		}
		struct item *b=find_item(IT_PAIRED_ACT,i);
		const char *act=d->busy?"Cancel":d->connected?"Disconnect":"Connect";
		double bw=strlen(act)*7.2+22;
		if(b) {b->x=cx+cw-bw;b->w=bw;button(cr,b->x,b->y,bw,b->h,act,NULL,FALSE,glow_of(IT_PAIRED,i)>.5,hover_key==key_of(IT_PAIRED_ACT,i),FALSE);}
	}
	text(cr,"NEARBY",cx,r.near_label,0,10,PANGO_WEIGHT_SEMIBOLD,dim_ink(),1,0,FALSE);
	struct item *scan=find_item(IT_SCAN,0);
	gboolean scanning=bt_scanning();
	if(scanning) {
		double sx=cx+76,sy=r.near_label;
		double spin=motion?sweep*2*G_PI:0;
		double dash[]={6,4};
		cairo_set_dash(cr,dash,2,spin*4);
		cairo_new_path(cr);
		cairo_arc(cr,sx,sy,4,0,2*G_PI);rgba(cr,shell.focus,1);cairo_set_line_width(cr,1.4);cairo_stroke(cr);
		cairo_set_dash(cr,NULL,0,0);
		g_autofree char *left=g_strdup_printf("Scanning · %d s",bt_scan_seconds_left());
		text(cr,left,sx+10,sy,0,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
	}
	if(scan) button(cr,scan->x,scan->y,scan->w,scan->h,scanning?"Stop":"Scan",NULL,FALSE,glow_of(IT_SCAN,0)>.5,hover_key==key_of(IT_SCAN,0),FALSE);
	if(card_shown()) {draw_card(cr,r.near+4);return;}
	int unnamed=0;
	GPtrArray *near=bt_nearby(&unnamed);
	if(!scanning && !near->len) {
		text(cr,"Scan to find nearby devices.",cx,r.near+16,0,11,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		return;
	}
	draw_radar(cr,r.near,near,unnamed);
}
static void signal_bars(cairo_t *cr,double x,double bottom,int strength,gboolean on) {
	int lit=strength>=75?4:strength>=50?3:strength>=25?2:strength>0?1:0;
	for(int b=0;b<4;b++) {
		double h=4+b*3.5;
		cairo_rectangle(cr,x+b*5,bottom-h,3,h);rgba(cr,b<lit?(on?lit_ink():shell_mix(shell.focus,shell.glass,.18)):steel(.7),1);cairo_fill(cr);
	}
}
static double text_width(cairo_t *cr,const char *s,double size) {
	return text(cr,s,0,0,0,size,PANGO_WEIGHT_NORMAL,0,0,0,FALSE);
}
// The password: bullets unless Show, scrolled so the caret stays in view.
static void draw_field(cairo_t *cr,const struct item *f,gboolean focused) {
	chamfer(cr,f->x,f->y,f->w,f->h,3);rgba(cr,shell.well,1);cairo_fill_preserve(cr);
	rgba(cr,focused?shell.focus:steel(.57),1);cairo_set_line_width(cr,1);cairo_stroke(cr);
	double x=f->x+8,y=f->y+f->h/2,max=f->w-16;
	if(!*pw && !focused) {text(cr,"Password",x,y,max,11,PANGO_WEIGHT_NORMAL,faint_ink(),1,0,FALSE);return;}
	glong n=g_utf8_strlen(pw,-1),caret=g_utf8_pointer_to_offset(pw,pw+pw_caret),from=0;
	GString *shown=g_string_new(NULL);
	if(pw_show) g_string_append(shown,pw); else for(glong i=0;i<n;i++) g_string_append(shown,"•");
	const char *at=g_utf8_offset_to_pointer(shown->str,caret);
	for(;from<caret;from++) {
		g_autofree char *before=g_strndup(g_utf8_offset_to_pointer(shown->str,from),at-g_utf8_offset_to_pointer(shown->str,from));
		if(text_width(cr,before,11)<=max-4) break;
	}
	const char *start=g_utf8_offset_to_pointer(shown->str,from);
	g_autofree char *before=g_strndup(start,at-start);
	double cw=text_width(cr,before,11);
	text(cr,start,x,y,max,11,PANGO_WEIGHT_NORMAL,shell.text,1,0,FALSE);
	if(focused) {cairo_rectangle(cr,x+cw,y-7,1.5,14);rgba(cr,lit_ink(),1);cairo_fill(cr);}
	// The shown copy holds the password too.
	memset(shown->str,0,shown->len);
	g_string_free(shown,TRUE);
}
static void draw_net_row(cairo_t *cr,int i,double y) {
	const struct wifi_network *n=net_at(i);
	double cx=CX(),cw=CW();
	item_highlight(cr,cx-6,y-3,cw+12,40,glow_of(IT_NET,i));
	signal_bars(cr,cx+2,y+24,n->strength,n->connected);
	gboolean off;
	const char *act=net_act(n,&off);
	struct item *a=find_item(IT_NET_ACT,i),*portal=find_item(IT_NET_PORTAL,i),*forget=find_item(IT_NET_FORGET,i);
	double left=forget?forget->x:portal?portal->x:a?a->x:cx+cw,tw=MAX(20,left-(cx+30)-8);
	text(cr,n->ssid,cx+30,y+11,tw,13,PANGO_WEIGHT_SEMIBOLD,n->connected?shell.text:shell.header_ink,1,0,FALSE);
	enum wifi_connectivity net=wifi_connectivity();
	unsigned ink=n->connected?(net==WIFI_NET_FULL || net==WIFI_NET_UNKNOWN?shell.focus:shell.warn):
		n->busy || net_connecting(n)?lit_ink():dim_ink();
	double sw=text(cr,n->status,cx+30,y+26,tw,10,PANGO_WEIGHT_NORMAL,ink,1,0,FALSE);
	const char *band=n->band<3?"2.4":n->band<5.9?"5":"6";
	g_autofree char *meta=n->ap_count>1?g_strdup_printf(" · %s · %s GHz · ×%d",n->security_label,band,n->ap_count):
		g_strdup_printf(" · %s · %s GHz",n->security_label,band);
	if(sw+12<tw) text(cr,meta,cx+30+sw,y+26,tw-sw,10,PANGO_WEIGHT_NORMAL,faint_ink(),1,0,FALSE);
	if(a) button(cr,a->x,a->y,a->w,a->h,act,NULL,FALSE,glow_of(IT_NET,i)>.5,hover_key==key_of(IT_NET_ACT,i),off);
	if(portal) button(cr,portal->x,portal->y,portal->w,portal->h,"Sign in…",NULL,FALSE,glow_of(IT_NET_PORTAL,i)>.5,
		hover_key==key_of(IT_NET_PORTAL,i),FALSE);
	if(forget) button(cr,forget->x,forget->y,forget->w,forget->h,"Forget…",NULL,FALSE,FALSE,hover_key==key_of(IT_NET_FORGET,i),FALSE);
	double p=y+40;
	const char *message=net_message(n);
	if(message) {text(cr,message,cx+30,p+5,cw-30,10,PANGO_WEIGHT_NORMAL,shell.warn,1,0,FALSE);p+=NET_ERR_H;}
	if(net_asks(n)) {
		struct item *f=find_item(IT_NET_PASS,i),*show=find_item(IT_NET_SHOW,i);
		if(f) draw_field(cr,f,focus_kind==IT_NET_PASS && focus_index==i);
		if(show) button(cr,show->x,show->y,show->w,show->h,pw_show?"Hide":"Show",NULL,pw_show,glow_of(IT_NET_SHOW,i)>.5,
			hover_key==key_of(IT_NET_SHOW,i),FALSE);
		p+=NET_PW_H;
	}
	if(net_confirming(n)) {
		g_autofree char *q=g_strdup_printf("Forget %s?",n->ssid);
		double qw=text(cr,q,cx+30,p+8,cw-30,11,PANGO_WEIGHT_SEMIBOLD,shell.text,1,0,FALSE);
		if(qw+60<cw-30) text(cr,"Joining again needs its password.",cx+36+qw,p+8,cw-36-qw,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		struct item *k=find_item(IT_NET_KEEP,i),*ok=find_item(IT_NET_FORGET_OK,i);
		if(k) button(cr,k->x,k->y,k->w,k->h,"Cancel",NULL,FALSE,glow_of(IT_NET_KEEP,i)>.5,hover_key==key_of(IT_NET_KEEP,i),FALSE);
		if(ok) button(cr,ok->x,ok->y,ok->w,ok->h,"Forget network",NULL,FALSE,glow_of(IT_NET_FORGET_OK,i)>.5,
			hover_key==key_of(IT_NET_FORGET_OK,i),FALSE);
	}
}
static void draw_network(cairo_t *cr) {
	enum wifi_state st=wifi_state();
	double cx=CX(),cw=CW();
	if(st==WIFI_LOADING) {draw_message(cr,"wifi","Looking for Wi-Fi…",NULL);return;}
	if(st==WIFI_NO_SERVICE) {
		draw_message(cr,"wifi","Network unavailable","NetworkManager is not running.");
		text(cr,"Sound and Bluetooth still work.",cx+28,HEADER+66,cw-28,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		return;
	}
	if(st==WIFI_NO_ADAPTER) {draw_message(cr,"wifi","No Wi-Fi adapter","NetworkManager reports no Wi-Fi device.");return;}
	struct net_rows r=net_rows();
	item_highlight(cr,cx-6,r.radio-2,cw+12,40,glow_of(IT_WPOWER,2));
	text(cr,"Wi-Fi",cx,r.radio+12,0,13,PANGO_WEIGHT_SEMIBOLD,shell.text,1,0,FALSE);
	const char *address=wifi_address();
	g_autofree char *sub=address?g_strdup_printf("Address %s",address):g_strdup("NetworkManager");
	text(cr,sub,cx,r.radio+28,cw-180,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
	if(st==WIFI_BLOCKED) {
		text(cr,"Wi-Fi is blocked by the system",cx,r.radio+50,cw,12,PANGO_WEIGHT_SEMIBOLD,shell.warn,1,0,FALSE);
		text(cr,"Airplane mode or a hardware switch.",cx,r.radio+66,cw,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		return;
	}
	gboolean toggling=wifi_toggling();
	for(int i=0;i<2;i++) {
		struct item *b=find_item(IT_WPOWER,i);
		if(b) button(cr,b->x,b->y,b->w,b->h,i?"On":"Off",NULL,(st==WIFI_ON)==i,FALSE,hover_key==key_of(IT_WPOWER,i),toggling);
	}
	const char *radio_error=wifi_adapter_error();
	// A refused scan is only a note: the list is still current.
	if(radio_error) text(cr,radio_error,cx,r.radio+50,cw,10,PANGO_WEIGHT_NORMAL,
		!strcmp(radio_error,"Scanned moments ago")?dim_ink():shell.warn,1,0,FALSE);
	if(st!=WIFI_ON) {
		text(cr,"Turn Wi-Fi on to see networks.",cx,r.label+4,cw,11,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		return;
	}
	double lw=text(cr,"NETWORKS",cx,r.label,0,10,PANGO_WEIGHT_SEMIBOLD,dim_ink(),1,0,FALSE);
	gboolean scanning=wifi_scanning();
	if(scanning) {
		double sx=cx+lw+16,sy=r.label;
		double dash[]={6,4};
		cairo_set_dash(cr,dash,2,motion?sweep*8*G_PI:0);
		// The label leaves a current point; start the ring on its own.
		cairo_new_path(cr);
		cairo_arc(cr,sx,sy,4,0,2*G_PI);rgba(cr,shell.focus,1);cairo_set_line_width(cr,1.4);cairo_stroke(cr);
		cairo_set_dash(cr,NULL,0,0);
		text(cr,"Scanning…",sx+10,sy,0,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
	}
	struct item *scan=find_item(IT_WSCAN,0);
	if(scan) button(cr,scan->x,scan->y,scan->w,scan->h,"Scan",NULL,FALSE,glow_of(IT_WSCAN,0)>.5,hover_key==key_of(IT_WSCAN,0),scanning);
	if(!r.total) text(cr,scanning?"Looking for networks…":"No networks in reach. Scan to look again.",cx,r.rows+16,cw,11,
		PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
	double y=r.rows;
	for(int i=r.first;i<r.first+r.count;i++) {draw_net_row(cr,i,y);y+=net_height(net_at(i));}
	int more=r.total-r.first-r.count;
	GString *tail=g_string_new(NULL);
	if(r.hidden) g_string_append_printf(tail,r.hidden==1?"1 hidden network":"%d hidden networks",r.hidden);
	if(r.first || more) g_string_append_printf(tail,"%s%d of %d shown · W / S to see more",tail->len?" · ":"",r.count,r.total);
	if(tail->len) text(cr,tail->str,cx,r.tail+6,cw,10,PANGO_WEIGHT_NORMAL,faint_ink(),1,0,FALSE);
	g_string_free(tail,TRUE);
}
static void draw_board(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)data;
	width=w;height=h;
	layout_items();
	focus_fix();
	draw_header(cr);
	if(content_fade<1) cairo_push_group(cr);
	if(module==SYSTEMS_SOUND) draw_sound(cr); else if(module==SYSTEMS_NETWORK) draw_network(cr);
	else if(module==SYSTEMS_POWER) draw_power(cr); else draw_bluetooth(cr);
	if(content_fade<1) {cairo_pop_group_to_source(cr);cairo_paint_with_alpha(cr,ease(content_fade));}
	draw_footer(cr);
}

/* ---------- animation ---------- */
static gboolean tick(GtkWidget *w,GdkFrameClock *clock,gpointer data) {
	(void)w;(void)data;
	gint64 now=gdk_frame_clock_get_frame_time(clock);
	double dt=last_frame?MIN(50.,(now-last_frame)/1000.):16;
	last_frame=now;
	gboolean busy=FALSE;
	if(unfold.progress!=unfold.target) {
		overlay_unfold_advance(&unfold,now,motion);
		gtk_widget_queue_draw(pane);
		if(unfold.progress==0. && !open) gtk_widget_set_visible(pane,FALSE);
		// Content animations wait: the board's pixels stay cached while
		// only the projection clip changes.
		if(unfold.progress!=unfold.target) return G_SOURCE_CONTINUE;
	}
	if(!open) {tick_id=0;last_frame=0;return G_SOURCE_REMOVE;}
	gboolean draw=FALSE;
	if(resizing) {
		if(!size_start) size_start=now;
		double t=motion?MIN(1,(now-size_start)/1000./RESIZE_MS):1,e=1-pow(1-t,3);
		apply_size(size_from_w+(size_to_w-size_from_w)*e,size_from_h+(size_to_h-size_from_h)*e);
		if(on_region) on_region();
		if(t>=1) resizing=FALSE;
		content_fade=0;
		draw=TRUE;busy=TRUE;
	} else if(content_fade<1) {content_fade=motion?MIN(1,content_fade+dt/FADE_IN_MS):1;draw=TRUE;busy|=content_fade<1;}
	if(needle_run) {
		if(!needle_t0) needle_t0=now;
		double t=motion?MIN(1,(now-needle_t0)/1000./NEEDLE_MS):1,e=1-pow(1-t,3);
		needle_shown=needle_from+(needle_to-needle_from)*e;
		if(t>=1) needle_run=FALSE; else busy=TRUE;
		draw=TRUE;
	}
	if(head_t<1) {head_t=motion?MIN(1,head_t+dt/HEAD_MS):1;draw=TRUE;busy|=head_t<1;}
	if(card_shown() && card_alpha<1) {card_alpha=motion?MIN(1,card_alpha+dt/160.):1;draw=TRUE;busy|=card_alpha<1;}
	if(!card_shown()) card_alpha=0;
	for(int s=0;s<2;s++) {
		struct snd *d=sinks && sources?snd_default(s?sources:sinks):NULL;
		double target=local_level[s]>=0?local_level[s]:d?d->percent:-1;
		if(target<0) {shown_level[s]=-1;continue;}
		if(shown_level[s]<0 || !motion) shown_level[s]=target;
		else if(fabs(shown_level[s]-target)>.3) {shown_level[s]+=(target-shown_level[s])*MIN(1,dt/70);draw=TRUE;busy=TRUE;}
		else if(shown_level[s]!=target) {shown_level[s]=target;draw=TRUE;}
	}
	if(open && module==SYSTEMS_BLUETOOTH && dot_radius) {
		GPtrArray *near=bt_nearby(NULL);
		for(guint i=0;i<near->len;i++) {
			struct bt_device *d=g_ptr_array_index(near,i);
			double target=d->has_rssi?CLAMP((-40.-d->rssi)/55.,0,1)*.72+.25:1;
			double *r=g_hash_table_lookup(dot_radius,d->path);
			if(!r) {r=g_new(double,1);*r=target;g_hash_table_insert(dot_radius,g_strdup(d->path),r);}
			if(fabs(*r-target)>.002 && motion) {*r+=(target-*r)*MIN(1,dt/300);draw=TRUE;busy=TRUE;}
			else *r=target;
		}
	}
	if(open && ((module==SYSTEMS_BLUETOOTH && (bt_scanning() || card_shown())) || (module==SYSTEMS_NETWORK && wifi_scanning()))) {
		// Sweep left to right every 2 s while scanning; also tick the
		// countdowns once per frame. Nothing runs after the scan ends.
		if(motion) sweep=fmod(sweep+dt/2000,1);
		draw=TRUE;busy=TRUE;
	}
	if(glows_step(dt)) {draw=TRUE;busy=TRUE;}
	if(draw) gtk_widget_queue_draw(canvas);
	if(!busy) {tick_id=0;last_frame=0;return G_SOURCE_REMOVE;}
	return G_SOURCE_CONTINUE;
}
static void ensure_tick(void) {
	if(!tick_id && pane && gtk_widget_get_visible(pane)) {
		last_frame=0;
		tick_id=gtk_widget_add_tick_callback(pane,tick,NULL,NULL);
	}
}

/* ---------- sound actions ---------- */
static void row_error_set(const char *name,const char *message) {
	g_free(row_error_name);g_free(row_error);
	row_error_name=g_strdup(name);row_error=g_strdup(message);
}
static gboolean pending_expired(gpointer data) {
	int set=GPOINTER_TO_INT(data);
	pending_timer[set]=0;
	if(pending[set]) {
		row_error_set(pending[set],set?"Could not switch input":"Could not switch output");
		g_clear_pointer(&pending[set],g_free);
		redraw();
	}
	return G_SOURCE_REMOVE;
}
static void choose_device(int set,int i) {
	GArray *a=set?sources:sinks;
	if(i<0 || i>=(int)a->len) return;
	struct snd *s=&g_array_index(a,struct snd,i);
	g_clear_pointer(&row_error_name,g_free);
	if(s->def) return;
	g_free(pending[set]);pending[set]=g_strdup(s->name);
	g_clear_handle_id(&pending_timer[set],g_source_remove);
	pending_timer[set]=g_timeout_add_seconds(SWITCH_TIMEOUT_S,pending_expired,GINT_TO_POINTER(set));
	panelSystemsSound(set?OP_SOURCE:OP_SINK,s->name,0);
	redraw();
}
gboolean systems_board_toggle_sound_mute(gboolean set) {
	struct snd *d=snd_default(set?sources:sinks);
	if(!d) return FALSE;
	panelSystemsSound(set?OP_SOURCE_MUTE:OP_SINK_MUTE,d->name,!d->muted);
	return TRUE;
}
static gboolean commit_level(gpointer data) {
	int set=GPOINTER_TO_INT(data);
	level_commit[set]=0;
	struct snd *d=snd_default(set?sources:sinks);
	if(d && local_level[set]>=0) panelSystemsSound(set?OP_SOURCE_VOLUME:OP_SINK_VOLUME,d->name,local_level[set]);
	return G_SOURCE_REMOVE;
}
gboolean systems_board_set_volume(gboolean set,int value) {
	struct snd *d=snd_default(set?sources:sinks);
	if(!d) return FALSE;
	local_level[set]=CLAMP(value,0,100);
	level_hold[set]=g_get_monotonic_time()+600*1000;
	if(!level_commit[set]) level_commit[set]=g_timeout_add(120,commit_level,GINT_TO_POINTER(set));
	redraw();
	return TRUE;
}

/* ---------- sound post ---------- */
static void dock_sync(void) {
	struct snd *o=snd_default(sinks),*i=snd_default(sources);
	home_dock_systems_mute(o && o->muted,i && i->muted);
}
static gboolean apply_sound(gpointer data) {
	const char *text_in=data;
	// The watcher can report before the board is built; keep the state.
	if(!sinks) {
		sinks=g_array_new(FALSE,TRUE,sizeof(struct snd));
		sources=g_array_new(FALSE,TRUE,sizeof(struct snd));
	}
	g_auto(GStrv) lines=g_strsplit(text_in,"\n",-1);
	if(lines[0] && g_str_has_prefix(lines[0],"fail\t")) {
		g_auto(GStrv) f=g_strsplit(lines[0],"\t",4);
		if(g_strv_length(f)==4) {
			int op=atoi(f[1]),set=op>=OP_SOURCE;
			row_error_set(f[2],f[3]);
			if((op==OP_SINK || op==OP_SOURCE) && !g_strcmp0(pending[set],f[2])) {
				g_clear_pointer(&pending[set],g_free);
				g_clear_handle_id(&pending_timer[set],g_source_remove);
			}
			redraw();
		}
		return G_SOURCE_REMOVE;
	}
	char *old_default[2]={NULL,NULL};
	for(int s=0;s<2;s++) {struct snd *d=snd_default(s?sources:sinks);old_default[s]=d?g_strdup(d->name):NULL;}
	snd_clear(sinks);snd_clear(sources);
	g_clear_pointer(&sound_error,g_free);
	for(int i=0;lines[i];i++) {
		g_auto(GStrv) f=g_strsplit(lines[i],"\t",-1);
		guint n=g_strv_length(f);
		if(n==2 && !strcmp(f[0],"error")) sound_error=g_strdup(f[1]);
		else if(n==8 && (!strcmp(f[0],"sink") || !strcmp(f[0],"source"))) {
			struct snd s={g_strdup(f[1]),g_strdup(f[2]),g_strdup(f[3]),g_strdup(f[4]),atoi(f[5]),atoi(f[6])!=0,atoi(f[7])!=0};
			if(!strcmp(f[0],"sink")) g_array_append_val(sinks,s);
			else g_array_append_val(sources,s);
		}
	}
	sound_known=TRUE;
	gint64 now=g_get_monotonic_time();
	for(int s=0;s<2;s++) {
		struct snd *d=snd_default(s?sources:sinks);
		if(pending[s] && d && !g_strcmp0(d->name,pending[s])) {
			// Confirmed by the server: solid beam and one head run.
			g_clear_pointer(&pending[s],g_free);
			g_clear_handle_id(&pending_timer[s],g_source_remove);
			head_level=s;head_t=motion?0:1;
		} else if(!pending[s] && d && old_default[s] && g_strcmp0(old_default[s],d->name)) {
			head_level=s;head_t=motion?0:1;
		}
		if(drag_level!=s && !level_commit[s] && now>level_hold[s]) local_level[s]=-1;
		g_free(old_default[s]);
	}
	dock_sync();
	resize();
	redraw();
	return G_SOURCE_REMOVE;
}
void systems_board_capture(const char *line) {
	g_clear_pointer(&capture_line,g_free);
	capture_in_use=line && g_str_has_prefix(line,"In use");
	if(line && *line) capture_line=g_strdup(line);
	if(canvas) gtk_widget_queue_draw(canvas);
}
void systems_board_sound_post(const char *t) {
	g_idle_add_full(G_PRIORITY_DEFAULT,apply_sound,g_strdup(t?t:""),g_free);
}

/* ---------- bluetooth ---------- */
static void bt_changed(void) {
	if(scan_on_ready) {
		enum bt_state st=bt_state(NULL);
		if(st==BT_ON) {scan_on_ready=FALSE;bt_scan(TRUE);}
		else if(st!=BT_LOADING) scan_on_ready=FALSE;
	}
	if(pane && open) {resize();layout_items();redraw();}
}
static void forget_reset(void) {g_clear_pointer(&forget_armed,g_free);g_clear_handle_id(&forget_timer,g_source_remove);}
static gboolean forget_expired(gpointer unused) {(void)unused;forget_timer=0;g_clear_pointer(&forget_armed,g_free);redraw();return G_SOURCE_REMOVE;}
static struct bt_device *paired_at(int i) {
	GPtrArray *p=bt_paired();
	return i>=0 && i<(int)p->len?g_ptr_array_index(p,i):NULL;
}
static void paired_action(int i) {
	struct bt_device *d=paired_at(i);
	if(!d) return;
	bt_clear_error(d->path);
	if(d->busy) bt_cancel(d->path);
	else bt_connect(d->path,!d->connected);
}

/* ---------- network ---------- */
static void pw_wipe(void) {memset(pw,0,sizeof pw);pw_caret=0;}
static void pw_close(void) {
	pw_wipe();
	pw_show=FALSE;
	g_clear_pointer(&pw_key,g_free);g_clear_pointer(&pw_error,g_free);
}
static void net_reset(void) {
	pw_close();
	g_clear_pointer(&pw_wait,g_free);g_clear_pointer(&net_want,g_free);g_clear_pointer(&confirm_key,g_free);
}
static void net_focus(int kind,int i) {net_reveal(i);focus_kind=kind;focus_index=i;}
static void pw_open(int i) {
	const struct wifi_network *n=net_at(i);
	if(!n) return;
	if(!net_asks(n)) {pw_close();pw_key=g_strdup(n->key);}
	g_clear_pointer(&confirm_key,g_free);
	net_focus(IT_NET_PASS,i);
}
static void pw_submit(void) {
	int i=net_index(pw_key);
	const struct wifi_network *n=net_at(i);
	if(!n) return;
	g_clear_pointer(&pw_error,g_free);
	if(g_utf8_strlen(pw,-1)<8) {pw_error=g_strdup("WPA passwords have at least 8 characters.");return;}
	g_free(pw_wait);pw_wait=g_strdup(n->key);
	wifi_clear_error(n->key);
	wifi_connect(n->key,pw);
	pw_close();
	net_focus(IT_NET,i);
}
static void net_action(int i) {
	const struct wifi_network *n=net_at(i);
	if(!n) return;
	wifi_clear_error(n->key);
	if(n->connected) {if(!n->busy) wifi_disconnect(n->key);}
	else if(net_connecting(n)) {wifi_cancel(n->key);g_clear_pointer(&pw_wait,g_free);}
	else if(n->busy) return;
	else if(net_asks(n)) pw_submit();
	else if(n->needs_password && n->supported) pw_open(i);
	else wifi_connect(n->key,NULL);
}
static void net_confirm(int i) {
	const struct wifi_network *n=net_at(i);
	if(!n || !n->saved || n->busy) return;
	g_free(confirm_key);confirm_key=g_strdup(n->key);
	// Cancel has initial focus.
	net_focus(IT_NET_KEEP,i);
}
// Follow NetworkManager: reopen the field after a refused password, and
// focus a network the map asked for once it is listed.
static void net_follow(void) {
	if(pw_wait) {
		const struct wifi_network *n=wifi_find(pw_wait);
		if(!n || n->connected) g_clear_pointer(&pw_wait,g_free);
		else if(!n->busy && !net_connecting(n) && n->error) {
			int i=net_index(n->key);
			// Only a refused password asks again; other failures stay on the row.
			gboolean again=n->needs_password && !strcmp(n->error,"Wrong password. Try again.") &&
				module==SYSTEMS_NETWORK && !pw_key && i>=0;
			g_clear_pointer(&pw_wait,g_free);
			if(again) pw_open(i);
		}
	}
	if(pw_key) {
		const struct wifi_network *n=wifi_find(pw_key);
		if(n && (n->connected || net_connecting(n))) pw_close();
	}
	if(net_want && module==SYSTEMS_NETWORK) {
		int i=net_index(net_want);
		const struct wifi_network *n=net_at(i);
		enum wifi_state st=wifi_state();
		if(n) {
			g_clear_pointer(&net_want,g_free);
			if(n->needs_password && n->supported && !n->connected && !n->busy && !net_connecting(n)) pw_open(i);
			else net_focus(IT_NET,i);
		} else if(st!=WIFI_LOADING && st!=WIFI_ON) g_clear_pointer(&net_want,g_free);
	}
}
static void wifi_changed(void) {
	if(wifi_scan_ready) {
		enum wifi_state st=wifi_state();
		if(st==WIFI_ON) {wifi_scan_ready=FALSE;wifi_scan();}
		else if(st!=WIFI_LOADING) wifi_scan_ready=FALSE;
	}
	if(pane && open) {net_follow();resize();layout_items();redraw();}
}
static void pw_insert(const char *s) {
	size_t len=strlen(pw),add=0;
	glong chars=g_utf8_strlen(pw,-1);
	char clean[sizeof pw];
	for(const char *c=s;*c && chars<PW_MAX_CHARS;c=g_utf8_next_char(c)) {
		gunichar u=g_utf8_get_char_validated(c,-1);
		if(u==(gunichar)-1 || u==(gunichar)-2) break;
		if(u<0x20 || u==0x7f || !g_unichar_isprint(u)) continue;
		int n=g_unichar_to_utf8(u,clean+add);
		if(len+add+n>=sizeof pw-1) break;
		add+=n;chars++;
	}
	if(!add) return;
	memmove(pw+pw_caret+add,pw+pw_caret,len-pw_caret+1);
	memcpy(pw+pw_caret,clean,add);
	pw_caret+=add;
	memset(clean,0,sizeof clean);
	g_clear_pointer(&pw_error,g_free);
}
static void pasted(GObject *source,GAsyncResult *result,gpointer data) {
	(void)data;
	char *t=gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source),result,NULL);
	if(!t) return;
	if(open && pw_key && focus_kind==IT_NET_PASS) {pw_insert(t);redraw();}
	memset(t,0,strlen(t));
	g_free(t);
}
// Keys for the focused password field. Letters, W / A / S / D and Space are
// text; arrows move the caret (Up and Down leave the field).
static gboolean pw_key_pressed(guint keyval,GdkModifierType mods) {
	size_t len=strlen(pw);
	if(mods&GDK_CONTROL_MASK) {
		if(gdk_keyval_to_lower(keyval)==GDK_KEY_v) gdk_clipboard_read_text_async(gtk_widget_get_clipboard(canvas),NULL,pasted,NULL);
		return TRUE;
	}
	switch(keyval) {
	case GDK_KEY_Return: case GDK_KEY_KP_Enter: pw_submit();break;
	case GDK_KEY_BackSpace:
		if(pw_caret) {
			const char *prev=g_utf8_find_prev_char(pw,pw+pw_caret);
			size_t n=pw+pw_caret-prev;
			memmove(pw+pw_caret-n,pw+pw_caret,len-pw_caret+1);pw_caret-=n;
			memset(pw+len-n,0,n);
		}
		break;
	case GDK_KEY_Delete: case GDK_KEY_KP_Delete:
		if(pw_caret<len) {
			size_t n=g_utf8_next_char(pw+pw_caret)-(pw+pw_caret);
			memmove(pw+pw_caret,pw+pw_caret+n,len-pw_caret-n+1);
			memset(pw+len-n,0,n);
		}
		break;
	case GDK_KEY_Left: case GDK_KEY_KP_Left: if(pw_caret) pw_caret=g_utf8_find_prev_char(pw,pw+pw_caret)-pw;break;
	case GDK_KEY_Right: case GDK_KEY_KP_Right: if(pw_caret<len) pw_caret=g_utf8_next_char(pw+pw_caret)-pw;break;
	case GDK_KEY_Home: case GDK_KEY_KP_Home: pw_caret=0;break;
	case GDK_KEY_End: case GDK_KEY_KP_End: pw_caret=len;break;
	default: {
		gunichar u=gdk_keyval_to_unicode(keyval);
		// Tab and Esc map to control characters; they keep their board meaning.
		if(u<0x20 || u==0x7f) return FALSE;
		char s[8]={0};
		g_unichar_to_utf8(u,s);
		pw_insert(s);
		memset(s,0,sizeof s);
	}
	}
	redraw();
	return TRUE;
}

/* ---------- activation ---------- */
static void relayout(void);
static void set_module(int m) {
	if(m==module) return;
	module=m;
	power_keys=FALSE;
	focus_kind=0;
	forget_reset();
	net_reset();
	content_fade=motion?0:1;
	if(module==SYSTEMS_BLUETOOTH) bt_start(bt_changed);
	if(module==SYSTEMS_NETWORK) wifi_start(wifi_changed);
	if(module==SYSTEMS_POWER) power_refresh();
	relayout();
	layout_items();
	focus_fix();
	redraw();
	gtk_accessible_update_property(GTK_ACCESSIBLE(canvas),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,
		module==SYSTEMS_SOUND?"Sound devices":module==SYSTEMS_NETWORK?"Wi-Fi networks":module==SYSTEMS_POWER?
		"Battery, power profile, brightness and Night watch":"Bluetooth devices",-1);
	// The Home NET readout shows on while the board shows Network.
	if(on_region) on_region();
}
static void activate(int kind,int index) {
	switch(kind) {
	case IT_CLOSE: systems_board_close();break;
	case IT_TX_STOP: panelTransmitStopAll();break;
	case IT_MODULE: set_module(index);break;
	case IT_SINK: choose_device(0,index);break;
	case IT_SOURCE: choose_device(1,index);break;
	case IT_OUT_MUTE: case IT_OUT_LEVEL: systems_board_toggle_sound_mute(FALSE);break;
	case IT_IN_MUTE: case IT_IN_LEVEL: systems_board_toggle_sound_mute(TRUE);break;
	case IT_POWER: {
		enum bt_state st=bt_state(NULL);
		bt_set_power(index==2?st!=BT_ON:index==1);
		break;
	}
	case IT_PAIRED: case IT_PAIRED_ACT: paired_action(index);break;
	case IT_SCAN: bt_scan(!bt_scanning());break;
	case IT_NEAR: {
		GPtrArray *near=bt_nearby(NULL);
		if(index<(int)near->len) {
			struct bt_device *d=g_ptr_array_index(near,index);
			bt_clear_error(d->path);
			memset(entry,0,sizeof entry);
			card_alpha=0;
			bt_pair(d->path);
		}
		break;
	}
	case IT_CONFIRM: bt_pair_answer(TRUE,entry);memset(entry,0,sizeof entry);break;
	case IT_REJECT: bt_pair_answer(FALSE,NULL);memset(entry,0,sizeof entry);break;
	case IT_WPOWER: wifi_set_enabled(index==2?wifi_state()!=WIFI_ON:index==1);break;
	case IT_WSCAN: wifi_scan();break;
	case IT_NET: case IT_NET_ACT: net_action(index);break;
	case IT_NET_FORGET: net_confirm(index);break;
	case IT_NET_PORTAL: wifi_open_portal();break;
	case IT_NET_PASS: pw_submit();break;
	case IT_NET_SHOW: pw_show=!pw_show;break;
	case IT_NET_KEEP: g_clear_pointer(&confirm_key,g_free);net_focus(IT_NET,index);break;
	case IT_PROFILE: power_set_profile(profile_names[index]);break;
	case IT_NIGHT: power_night_set(index,power_info()->kelvin);break;
	case IT_NIGHT_ROW: power_night_set((power_info()->night+1)%3,power_info()->kelvin);break;
	case IT_NIGHT_RETRY: power_night_retry();break;
	case IT_NET_FORGET_OK: {
		const struct wifi_network *n=net_at(index);
		if(n) wifi_forget(n->key);
		g_clear_pointer(&confirm_key,g_free);
		net_focus(IT_NET,index);
		break;
	}
	default: break;
	}
	redraw();
}
static struct item *hit(double x,double y) {
	// Buttons inside a row win over the row.
	struct item *row=NULL;
	for(int i=0;i<n_items;i++) {
		struct item *it=&items[i];
		if(x<it->x || y<it->y || x>it->x+it->w || y>it->y+it->h) continue;
		if(!it->focusable || it->kind==IT_SCAN || it->kind==IT_CONFIRM || it->kind==IT_REJECT || it->kind==IT_WSCAN ||
			it->kind>IT_NET) return it;
		if(!row) row=it;
	}
	return row;
}
static double level_value(double x) {
	double x0=CX()+GUT+44,w=CW()-GUT-104;
	return CLAMP((x-x0)/w,0,1)*100;
}
static gboolean on_track(double x) {return x>=CX()+GUT+38;}

static void pressed(GtkGestureClick *g,int n,double x,double y,gpointer data) {
	(void)n;(void)data;
	if(!open) return;
	gtk_widget_grab_focus(canvas);
	layout_items();
	struct item *it=hit(x,y);
	if(!it) return;
	if((it->kind==IT_OUT_LEVEL || it->kind==IT_IN_LEVEL) && on_track(x)) {
		gtk_gesture_set_state(GTK_GESTURE(g),GTK_EVENT_SEQUENCE_CLAIMED);
		return;
	}
	if(it->focusable) {focus_kind=it->kind;focus_index=it->index;}
	// A click on a ladder cell sets that level; the rest of the row only focuses.
	if((it->kind==IT_BRIGHT_ROW || it->kind==IT_KELVIN_ROW) && x>=ladder_x() && x<=ladder_x()+ladder_w()) {
		int c=ladder_cell(x);
		if(it->kind==IT_BRIGHT_ROW) power_set_brightness((c+1)*5);
		else power_night_set(power_info()->night==NIGHT_OFF?NIGHT_ON:power_info()->night,kelvin_of(c));
		redraw();
		return;
	}
	if(it->kind==IT_PROFILE_ROW || it->kind==IT_BRIGHT_ROW || it->kind==IT_NIGHT_ROW || it->kind==IT_KELVIN_ROW) {redraw();return;}
	// Rows only take focus on a click; their buttons act.
	g_clear_pointer(&net_want,g_free);
	if(it->kind==IT_OUT_LEVEL || it->kind==IT_IN_LEVEL || it->kind==IT_PAIRED || (it->kind==IT_POWER && it->index==2) ||
			it->kind==IT_NET || it->kind==IT_NET_PASS || (it->kind==IT_WPOWER && it->index==2)) {
		forget_reset();
		redraw();
		return;
	}
	activate(it->kind,it->index);
}
static double drag_x0;
static void drag_begin(GtkGestureDrag *g,double x,double y,gpointer data) {
	(void)data;
	layout_items();
	struct item *it=hit(x,y);
	if(!open || !it || (it->kind!=IT_OUT_LEVEL && it->kind!=IT_IN_LEVEL) || !on_track(x)) {
		gtk_gesture_set_state(GTK_GESTURE(g),GTK_EVENT_SEQUENCE_DENIED);
		return;
	}
	drag_level=it->kind==IT_IN_LEVEL;
	focus_kind=it->kind;focus_index=0;
	drag_x0=x;
	systems_board_set_volume(drag_level,(int)lround(level_value(x)));
}
static void drag_update(GtkGestureDrag *g,double dx,double dy,gpointer data) {
	(void)g;(void)dy;(void)data;
	if(drag_level>=0) systems_board_set_volume(drag_level,(int)lround(level_value(drag_x0+dx)));
}
static void drag_end(GtkGestureDrag *g,double dx,double dy,gpointer data) {
	(void)g;(void)dx;(void)dy;(void)data;
	drag_level=-1;
}
static void motion_at(GtkEventControllerMotion *m,double x,double y,gpointer data) {
	(void)m;(void)data;
	struct item *it=hit(x,y);
	int key=it?key_of(it->kind,it->index):-1;
	if(key!=hover_key) {hover_key=key;redraw();}
}
static void motion_leave(GtkEventControllerMotion *m,gpointer data) {
	(void)m;(void)data;
	if(hover_key!=-1) {hover_key=-1;redraw();}
}
static void move_focus(int step) {
	int n=focus_count();
	if(!n) return;
	int p=focus_position();
	if(module==SYSTEMS_NETWORK && p>=0 && focus_kind>=IT_NET) {
		// Past the first or last listed row, the list scrolls by one.
		struct net_rows r=net_rows();
		int next=focus_index+step;
		gboolean edge=step>0?p==n-1:focus_kind==IT_NET && focus_index==r.first;
		if(edge && next>=0 && next<r.total) {net_focus(IT_NET,next);forget_reset();redraw();return;}
	}
	p=p<0?0:CLAMP(p+step,0,n-1);
	focus_nth(p);
	forget_reset();
	redraw();
}
static gboolean key(GtkEventControllerKey *k,guint keyval,guint code,GdkModifierType mods,gpointer data) {
	(void)k;(void)code;(void)data;
	if(!open) return FALSE;
	if(mods&(GDK_ALT_MASK|GDK_SUPER_MASK|GDK_META_MASK)) return FALSE;
	layout_items();
	focus_fix();
	g_clear_pointer(&net_want,g_free);
	if(module==SYSTEMS_NETWORK && focus_kind==IT_NET_PASS && pw_key && pw_key_pressed(keyval,mods)) return TRUE;
	if(mods&(GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK|GDK_META_MASK)) return FALSE;
	const struct bt_pairing *p=bt_pairing();
	gboolean typing=module==SYSTEMS_BLUETOOTH && p->path && (p->prompt==BT_PROMPT_PIN || p->prompt==BT_PROMPT_PASSKEY);
	if(typing && keyval<128 && g_ascii_isdigit((char)keyval)) {
		size_t n=strlen(entry);
		if(n<6) {entry[n]=(char)keyval;entry[n+1]=0;}
		redraw();
		return TRUE;
	}
	if(typing && keyval==GDK_KEY_BackSpace) {size_t n=strlen(entry);if(n) entry[n-1]=0;redraw();return TRUE;}
	guint lower=gdk_keyval_to_lower(keyval);
	if(module==SYSTEMS_POWER && lower!=GDK_KEY_Escape && lower!=GDK_KEY_Tab && lower!=GDK_KEY_ISO_Left_Tab && !power_keys) {
		power_keys=TRUE;
		redraw();
	}
	switch(lower) {
	case GDK_KEY_Escape:
		// Esc closes the innermost question first: Forget, then the password.
		if(module==SYSTEMS_NETWORK && (confirm_key || pw_key)) {
			int i=net_index(confirm_key?confirm_key:pw_key);
			if(confirm_key) g_clear_pointer(&confirm_key,g_free); else pw_close();
			if(i>=0) net_focus(IT_NET,i);
			redraw();
		} else systems_board_close();
		return TRUE;
	case GDK_KEY_Tab: set_module((module+1)%MODULES);return TRUE;
	case GDK_KEY_ISO_Left_Tab: set_module((module+MODULES-1)%MODULES);return TRUE;
	case GDK_KEY_w: case GDK_KEY_Up: move_focus(-1);return TRUE;
	case GDK_KEY_s: case GDK_KEY_Down: move_focus(1);return TRUE;
	case GDK_KEY_a: case GDK_KEY_Left: case GDK_KEY_d: case GDK_KEY_Right: {
		int dir=lower==GDK_KEY_a || lower==GDK_KEY_Left?-1:1;
		if(focus_kind==IT_OUT_LEVEL || focus_kind==IT_IN_LEVEL) {
			int set=focus_kind==IT_IN_LEVEL;
			struct snd *d=snd_default(set?sources:sinks);
			int base=local_level[set]>=0?local_level[set]:d?d->percent:0;
			systems_board_set_volume(set,(base/5+(dir>0?1:(base%5?0:-1)))*5);
		} else if(focus_kind==IT_PROFILE_ROW) {
			const struct power_info *pi=power_info();
			int cur=1;
			for(int i=0;i<3;i++) if(!g_strcmp0(pi->pending_profile?pi->pending_profile:pi->profile,profile_names[i])) cur=i;
			int next=CLAMP(cur+dir,0,pi->has_performance?2:1);
			if(next!=cur) power_set_profile(profile_names[next]);
		} else if(focus_kind==IT_BRIGHT_ROW) power_brightness_step(dir);
		else if(focus_kind==IT_NIGHT_ROW) power_night_set(CLAMP((int)power_info()->night+dir,NIGHT_OFF,NIGHT_WATCH),power_info()->kelvin);
		else if(focus_kind==IT_KELVIN_ROW) {
			const struct power_info *pi=power_info();
			power_night_set(pi->night==NIGHT_OFF?NIGHT_ON:pi->night,kelvin_of(CLAMP(kelvin_cell(pi->kelvin)+dir,0,LADDER-1)));
		} else if(focus_kind==IT_POWER) bt_set_power(dir>0);
		else if(focus_kind==IT_WPOWER) wifi_set_enabled(dir>0);
		return TRUE;
	}
	case GDK_KEY_Return: case GDK_KEY_KP_Enter:
		if(focus_kind) activate(focus_kind,focus_index);
		return TRUE;
	case GDK_KEY_space:
		if(module==SYSTEMS_SOUND) systems_board_toggle_sound_mute(focus_kind==IT_SOURCE || focus_kind==IT_IN_LEVEL);
		else if(module==SYSTEMS_POWER && (focus_kind==IT_NIGHT_ROW || focus_kind==IT_KELVIN_ROW))
			power_night_set(power_info()->night==NIGHT_OFF?NIGHT_ON:NIGHT_OFF,power_info()->kelvin);
		else if(focus_kind) activate(focus_kind,focus_index);
		return TRUE;
	case GDK_KEY_BackSpace:
		if(focus_kind==IT_NET) {net_confirm(focus_index);redraw();}
		if(focus_kind==IT_PAIRED) {
			struct bt_device *d=paired_at(focus_index);
			if(!d) return TRUE;
			if(forget_armed && !strcmp(forget_armed,d->path)) {bt_forget(d->path);forget_reset();}
			else {
				forget_reset();
				forget_armed=g_strdup(d->path);
				forget_timer=g_timeout_add_seconds(4,forget_expired,NULL);
			}
			redraw();
		}
		return TRUE;
	default:
		// Own the keyboard while open so Home shortcuts do not fire behind it.
		return TRUE;
	}
}

static gboolean scrolled(GtkEventControllerScroll *c,double dx,double dy,gpointer data) {
	(void)c;(void)dx;(void)data;
	if(!open || module!=SYSTEMS_NETWORK || dy==0) return FALSE;
	net_first=MAX(0,net_first+(dy>0?1:-1));
	layout_items();focus_fix();redraw();
	return TRUE;
}

/* ---------- public ---------- */
void systems_board_init(GtkOverlay *root,void (*region)(void)) {
	on_region=region;
	if(!sinks) {
		sinks=g_array_new(FALSE,TRUE,sizeof(struct snd));
		sources=g_array_new(FALSE,TRUE,sizeof(struct snd));
	}
	dot_radius=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
	pane=g_object_new(SYSTEMS_TYPE_FRAME,NULL);
	GtkWidget *stack=gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(stack),analog_glass_new());
	canvas=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(canvas),draw_board,NULL,NULL);
	gtk_widget_set_focusable(canvas,TRUE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(canvas),GTK_ACCESSIBLE_PROPERTY_LABEL,"Systems",
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Sound devices",-1);
	gtk_overlay_add_overlay(GTK_OVERLAY(stack),canvas);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(stack),canvas,TRUE);
	SYSTEMS_FRAME(pane)->child=stack;
	gtk_widget_set_parent(stack,pane);
	gtk_widget_set_halign(pane,GTK_ALIGN_START);
	gtk_widget_set_valign(pane,GTK_ALIGN_END);
	GtkGesture *click=gtk_gesture_click_new();
	g_signal_connect(click,"pressed",G_CALLBACK(pressed),NULL);
	gtk_widget_add_controller(canvas,GTK_EVENT_CONTROLLER(click));
	GtkGesture *drag=gtk_gesture_drag_new();
	g_signal_connect(drag,"drag-begin",G_CALLBACK(drag_begin),NULL);
	g_signal_connect(drag,"drag-update",G_CALLBACK(drag_update),NULL);
	g_signal_connect(drag,"drag-end",G_CALLBACK(drag_end),NULL);
	gtk_widget_add_controller(canvas,GTK_EVENT_CONTROLLER(drag));
	GtkEventController *hover=gtk_event_controller_motion_new();
	g_signal_connect(hover,"motion",G_CALLBACK(motion_at),NULL);
	g_signal_connect(hover,"leave",G_CALLBACK(motion_leave),NULL);
	gtk_widget_add_controller(canvas,hover);
	GtkEventController *wheel=gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL|GTK_EVENT_CONTROLLER_SCROLL_DISCRETE);
	g_signal_connect(wheel,"scroll",G_CALLBACK(scrolled),NULL);
	gtk_widget_add_controller(canvas,wheel);
	GtkEventController *keys=gtk_event_controller_key_new();
	gtk_event_controller_set_propagation_phase(keys,GTK_PHASE_CAPTURE);
	g_signal_connect(keys,"key-pressed",G_CALLBACK(key),NULL);
	gtk_widget_add_controller(pane,keys);
	gtk_widget_set_visible(pane,FALSE);
	gtk_overlay_add_overlay(root,pane);
}
GtkWidget *systems_board_widget(void) {return pane;}
gboolean systems_board_visible(void) {return pane && open;}
enum systems_module systems_board_module(void) {return module;}

void systems_board_open(enum systems_module m) {
	if(!pane) return;
	motion_refresh();
	power_set_motion(motion);
	if(m!=SYSTEMS_LAST && m!=module) net_reset();
	if(m!=SYSTEMS_LAST) module=m;
	power_keys=FALSE;
	relayout();
	gboolean was_open=open;
	open=TRUE;
	focus_kind=0;
	forget_reset();
	content_fade=1;
	gtk_widget_set_can_target(pane,TRUE);
	gtk_widget_set_size_request(canvas,width,needed_height());
	gtk_widget_set_visible(pane,TRUE);
	if(!was_open) {
		overlay_unfold_start(&unfold,TRUE);
		if(!motion) unfold.progress=1.;
		panelSystemsWatch(1);
	}
	if(module==SYSTEMS_BLUETOOTH) bt_start(bt_changed);
	// Network state also feeds the rail status; the watch starts no scan.
	wifi_start(wifi_changed);
	if(module==SYSTEMS_POWER) power_refresh();
	layout_items();
	focus_fix();
	glows_snap();
	gtk_widget_grab_focus(canvas);
	redraw();
	gtk_widget_queue_draw(pane);
	if(on_region) on_region();
}
gboolean systems_board_close(void) {
	if(!pane || !open) return FALSE;
	open=FALSE;
	hover_key=-1;
	forget_reset();
	bt_stop();
	wifi_stop();
	net_reset();
	wifi_scan_ready=FALSE;
	panelSystemsWatch(0);
	g_clear_pointer(&row_error_name,g_free);
	// Input is released at once; the fold-back plays without it.
	gtk_widget_set_can_target(pane,FALSE);
	overlay_unfold_start(&unfold,FALSE);
	if(!motion || unfold.progress==0.) {
		unfold.progress=0.;
		if(tick_id) gtk_widget_remove_tick_callback(pane,tick_id);
		tick_id=0;
		last_frame=0;
		gtk_widget_set_visible(pane,FALSE);
	}
	ensure_tick();
	if(on_region) on_region();
	return TRUE;
}
// Power opens wide where the output has room for its two columns; every
// other module, and Power on a small output, keeps the standard board.
static int board_width_for(int m,int w) {
	int full=MAX(1,w-24);
	if(m==SYSTEMS_POWER && full>=POWER_WIDE_MIN) return MIN(POWER_BOARD_WIDTH,full);
	return MIN(BOARD_WIDTH,full);
}
static int out_w,out_h,out_anchor,out_bottom;
static void relayout(void) {if(out_w>0) systems_board_layout(out_w,out_h,out_anchor,out_bottom);}
static void apply_size(double bw,double bh) {
	int w=(int)lround(bw),h=(int)lround(bh);
	int left=CLAMP(out_anchor-w/2,12,MAX(12,out_w-w-12));
	board_left=left;unfold_anchor_x=out_anchor-left;width=w;
	gtk_widget_set_size_request(canvas,w,h);
	gtk_widget_set_margin_start(pane,left);
	shown_w=bw;shown_h=bh;
}
void systems_board_layout(int w,int h,int anchor,int bottom) {
	if(!pane) return;
	out_w=w;out_h=h;out_anchor=anchor;out_bottom=bottom;
	int board=board_width_for(module,w);
	avail_height=MAX(240,h-bottom-24);
	output_height=h;board_bottom=bottom;
	gtk_widget_set_margin_bottom(pane,bottom);
	int saved=width;width=board;
	int target=needed_height();
	width=saved;
	// Animate only a change seen on an open, settled board.
	gboolean animate=open && motion && unfold.progress>=1. && shown_w>0 && gtk_widget_get_mapped(pane) &&
		(fabs(shown_w-board)>.5 || fabs(shown_h-target)>.5);
	if(animate) {
		if(!resizing || size_to_w!=board || size_to_h!=target) {
			size_from_w=shown_w;size_from_h=shown_h;size_to_w=board;size_to_h=target;size_start=0;
		}
		resizing=TRUE;content_fade=0;
		ensure_tick();
		return;
	}
	resizing=FALSE;
	apply_size(board,target);
}
gboolean systems_board_bounds(double *x,double *y,double *w,double *h) {
	if(!pane || !open) return FALSE;
	int bh=resizing?(int)lround(shown_h):needed_height();
	*x=board_left;*y=output_height-board_bottom-bh;*w=width;*h=bh;
	return TRUE;
}
void systems_board_scan(void) {
	systems_board_open(SYSTEMS_BLUETOOTH);
	if(bt_state(NULL)==BT_ON) bt_scan(TRUE);
	else scan_on_ready=TRUE;
	redraw();
}
void systems_board_wifi_scan(void) {
	systems_board_open(SYSTEMS_NETWORK);
	if(wifi_state()==WIFI_ON) wifi_scan();
	else wifi_scan_ready=wifi_state()==WIFI_LOADING;
	redraw();
}
void systems_board_set_opener(void (*f)(enum systems_module)) {opener=f;}
void systems_board_power_changed(void) {
	if(!pane || !open) return;
	layout_items();focus_fix();redraw();
}
void systems_board_open_network(const char *key) {
	if(!key) return;
	if(opener) opener(SYSTEMS_NETWORK); else systems_board_open(SYSTEMS_NETWORK);
	if(!open || module!=SYSTEMS_NETWORK) return;
	if(pw_key && strcmp(pw_key,key)) pw_close();
	g_clear_pointer(&confirm_key,g_free);
	g_free(net_want);net_want=g_strdup(key);
	net_follow();
	layout_items();
	focus_fix();
	glows_snap();
	redraw();
}
