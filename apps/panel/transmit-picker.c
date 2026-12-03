//go:build linux && cgo && panel

#include "transmit-picker.h"
#include "analog-button.h"
#include "analog-glass.h"
#include "shell-type.h"
#include "../../internal/shellpaint/paint.h"
#include <math.h>
#include <string.h>

extern void panelTransmitAnswer(unsigned,int,int);

enum { BOARD_W=760, BOARD_H=480, HEAD=70, FOOT=64, RAIL=214, ROW=44, MAX_ROWS=64, MAX_GROUPS=16 };
enum hit_kind { HIT_NONE, HIT_GROUP, HIT_ROW, HIT_HOLD, HIT_CANCEL, HIT_SEND };

struct row { char kind; char *group,*title,*detail,*app; };
struct group { char *name; int first,count; gboolean display; };

static GtkWidget *pane,*canvas;
static void (*on_changed)(void);
static gboolean open;
static unsigned serial;
static struct row rows[MAX_ROWS];
static int n_rows;
static struct group groups[MAX_GROUPS];
static int n_groups,group,item,hover_kind,hover_index=-1;
static gboolean hold,hold_touched;
static int width=BOARD_W,height=BOARD_H;

/* ---------- sessions ---------- */
struct session { unsigned id; guint64 window; char connector[64]; };
static GArray *sessions;
static char summary[64];

void transmit_session_update(unsigned id,guint64 window,const char *connector,gboolean live) {
	if(!sessions) sessions=g_array_new(FALSE,TRUE,sizeof(struct session));
	for(guint i=0;i<sessions->len;i++) if(g_array_index(sessions,struct session,i).id==id) {g_array_remove_index(sessions,i);break;}
	if(live) {
		struct session s={.id=id,.window=window};
		g_strlcpy(s.connector,connector?connector:"",sizeof s.connector);
		g_array_append_val(sessions,s);
	}
	int d=0,w=0;
	for(guint i=0;sessions && i<sessions->len;i++) {if(g_array_index(sessions,struct session,i).window) w++; else d++;}
	summary[0]=0;
	if(d) g_snprintf(summary,sizeof summary,"%d display%s",d,d>1?"s":"");
	if(w) {
		char part[32];g_snprintf(part,sizeof part,"%d window%s",w,w>1?"s":"");
		if(*summary) g_strlcat(summary," · ",sizeof summary);
		g_strlcat(summary,part,sizeof summary);
	}
}
int transmit_session_count(void) {return sessions?(int)sessions->len:0;}
const char *transmit_session_summary(void) {return summary;}

/* ---------- drawing helpers ---------- */
static void rgba(cairo_t *cr,unsigned rgb,double a) {
	cairo_set_source_rgba(cr,(rgb>>16)/255.,((rgb>>8)&255)/255.,(rgb&255)/255.,a);
}
static unsigned dim_ink(void) {return shell_mix(shell.header_ink,shell.glass,.2);}
static unsigned faint_ink(void) {return shell_mix(shell.header_ink,shell.glass,.55);}
static unsigned lit_ink(void) {return shell_mix(shell.focus,shell.text,.5);}
static unsigned tx_ink(void) {return shell.machined?shell_mix(shell.danger,shell.warn,.45):shell.warn;}
static void chamfer(cairo_t *cr,double x,double y,double w,double h,double c) {
	cairo_move_to(cr,x+c,y);cairo_line_to(cr,x+w-c,y);cairo_line_to(cr,x+w,y+c);
	cairo_line_to(cr,x+w,y+h-c);cairo_line_to(cr,x+w-c,y+h);cairo_line_to(cr,x+c,y+h);
	cairo_line_to(cr,x,y+h-c);cairo_line_to(cr,x,y+c);cairo_close_path(cr);
}
static double text(cairo_t *cr,const char *s,double x,double y,double max,double size,PangoWeight weight,
		unsigned rgb,int align,gboolean title) {
	if(!s || !*s) return 0;
	PangoLayout *l=pango_cairo_create_layout(cr);
	PangoFontDescription *f=shell_font_description(title?shell_display_font:NULL,size,weight);
	pango_layout_set_font_description(l,f);
	pango_layout_set_text(l,s,-1);
	pango_layout_set_single_paragraph_mode(l,TRUE);
	if(max>0) {pango_layout_set_width(l,(int)(max*PANGO_SCALE));pango_layout_set_ellipsize(l,PANGO_ELLIPSIZE_END);}
	int tw,th;pango_layout_get_pixel_size(l,&tw,&th);
	double left=align==1?x-tw:align==2?x-tw/2.:x;
	rgba(cr,rgb,1);cairo_move_to(cr,left,y-th/2.);pango_cairo_show_layout(cr,l);
	pango_font_description_free(f);g_object_unref(l);
	return tw;
}
static void corners(cairo_t *cr,double x,double y,double w,double h,double len,double k,unsigned rgb,double lw) {
	double p[4][4][2]={{{x,y+len},{x,y+k},{x+k,y},{x+len,y}},{{x+w-len,y},{x+w-k,y},{x+w,y+k},{x+w,y+len}},
		{{x+w,y+h-len},{x+w,y+h-k},{x+w-k,y+h},{x+w-len,y+h}},{{x+len,y+h},{x+k,y+h},{x,y+h-k},{x,y+h-len}}};
	for(int i=0;i<4;i++) {cairo_move_to(cr,p[i][0][0],p[i][0][1]);for(int j=1;j<4;j++) cairo_line_to(cr,p[i][j][0],p[i][j][1]);}
	rgba(cr,rgb,1);cairo_set_line_width(cr,lw);cairo_set_line_cap(cr,CAIRO_LINE_CAP_SQUARE);cairo_stroke(cr);
}
static void highlight(cairo_t *cr,double x,double y,double w,double h,gboolean bar) {
	cairo_rectangle(cr,x,y,w,h);rgba(cr,shell.well,.65);cairo_fill(cr);
	corners(cr,x,y,w,h,9,3,shell.focus,1.2);
	if(bar) {cairo_rectangle(cr,x+1,y+6,2.5,h-12);rgba(cr,shell.focus,1);cairo_fill(cr);}
}
// Antenna mark: a mast and two arcs, the Transmit glyph.
static void antenna(cairo_t *cr,double cx,double cy,double k,unsigned rgb) {
	cairo_save(cr);cairo_translate(cr,cx,cy);cairo_scale(cr,k,k);
	cairo_move_to(cr,0,-1);cairo_line_to(cr,-3.5,7);cairo_move_to(cr,0,-1);cairo_line_to(cr,3.5,7);
	cairo_move_to(cr,-2,3.5);cairo_line_to(cr,2,3.5);
	cairo_new_sub_path(cr);cairo_arc(cr,0,-1,5,-2.4,-.74);cairo_new_sub_path(cr);cairo_arc(cr,0,-1,8,-2.4,-.74);
	cairo_restore(cr);
	rgba(cr,rgb,1);cairo_set_line_width(cr,1.5);cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);cairo_stroke(cr);
}
static void button(cairo_t *cr,double x,double y,double w,double h,const char *label,gboolean primary,gboolean hovered) {
	analog_button_paint(cr,x,y,w,h,(primary?GTK_STATE_FLAG_CHECKED:0)|(hovered?GTK_STATE_FLAG_PRELIGHT:0));
	text(cr,label,x+w/2,y+h/2,0,12,PANGO_WEIGHT_SEMIBOLD,primary?lit_ink():shell.text,2,FALSE);
}

/* ---------- layout ---------- */
static double right_x(void) {return 20+RAIL+20;}
static double list_y(void) {return HEAD+16;}
static void hold_box(double *x,double *y,double *w,double *h) {*x=22;*y=height-FOOT+20;*w=230;*h=24;}
static void cancel_box(double *x,double *y,double *w,double *h) {*w=112;*h=30;*x=width-20-130-10-*w;*y=height-FOOT+17;}
static void send_box(double *x,double *y,double *w,double *h) {*w=130;*h=30;*x=width-20-*w;*y=height-FOOT+17;}
static gboolean inside(double px,double py,double x,double y,double w,double h) {return px>=x && py>=y && px<=x+w && py<=y+h;}
static int display_cols(void) {return MAX(1,(int)((width-right_x()-20)/180));}
static void item_box(int i,double *x,double *y,double *w,double *h) {
	struct group *g=&groups[group];
	if(g->display) {
		int cols=display_cols();
		*w=(width-right_x()-20-(cols-1)*14)/cols;*h=96;
		*x=right_x()+(i%cols)*(*w+14);*y=list_y()+18+(i/cols)*(*h+14);
	} else {*x=right_x()-6;*y=list_y()+18+i*ROW;*w=width-right_x()-14;*h=ROW-6;}
}
static enum hit_kind hit_at(double x,double y,int *index) {
	double bx,by,bw,bh;
	for(int i=0;i<n_groups;i++) if(inside(x,y,14,list_y()+i*54,RAIL,48)) {*index=i;return HIT_GROUP;}
	if(n_groups) for(int i=0;i<groups[group].count;i++) {item_box(i,&bx,&by,&bw,&bh);if(inside(x,y,bx,by,bw,bh)) {*index=i;return HIT_ROW;}}
	hold_box(&bx,&by,&bw,&bh);if(inside(x,y,bx,by,bw,bh)) return HIT_HOLD;
	cancel_box(&bx,&by,&bw,&bh);if(inside(x,y,bx,by,bw,bh)) return HIT_CANCEL;
	send_box(&bx,&by,&bw,&bh);if(inside(x,y,bx,by,bw,bh)) return HIT_SEND;
	return HIT_NONE;
}

/* ---------- drawing ---------- */
static void draw(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer d) {
	(void)a;(void)d;
	width=w;height=h;
	antenna(cr,34,38,1.3,tx_ink());
	double tw=text(cr,"TRANSMIT",54,38,0,19,PANGO_WEIGHT_NORMAL,shell.text,0,TRUE);
	text(cr,"An app asks to share your screen. Nothing is shared until you choose.",54+tw+18,39,width-54-tw-40,
		12,PANGO_WEIGHT_NORMAL,dim_ink(),0,FALSE);
	cairo_rectangle(cr,14,HEAD-4,width-28,1);rgba(cr,shell_mix(shell.edge,shell.glass,.75),1);cairo_fill(cr);
	cairo_rectangle(cr,20+RAIL+6,HEAD+8,1,height-HEAD-FOOT-8);rgba(cr,shell_mix(shell.edge,shell.glass,.8),1);cairo_fill(cr);
	for(int i=0;i<n_groups;i++) {
		struct group *g=&groups[i];
		double y=list_y()+i*54;
		if(i==group) highlight(cr,14,y,RAIL,48,TRUE);
		else if(hover_kind==HIT_GROUP && hover_index==i) {cairo_rectangle(cr,14,y,RAIL,48);rgba(cr,shell.well,.35);cairo_fill(cr);}
		char count[32];
		if(g->display) g_snprintf(count,sizeof count,"%d display%s",g->count,g->count>1?"s":"");
		else g_snprintf(count,sizeof count,"%d window%s",g->count,g->count>1?"s":"");
		text(cr,g->name,30,y+17,RAIL-26,14,PANGO_WEIGHT_NORMAL,i==group?shell.text:shell.header_ink,0,TRUE);
		text(cr,count,30,y+35,RAIL-26,11,PANGO_WEIGHT_NORMAL,dim_ink(),0,FALSE);
	}
	if(n_groups) {
		struct group *g=&groups[group];
		char head[96];
		g_snprintf(head,sizeof head,"%s · %s",g->name,g->display?"AS ARRANGED":"WINDOWS");
		text(cr,head,right_x(),list_y()+2,0,10,PANGO_WEIGHT_SEMIBOLD,dim_ink(),0,FALSE);
		for(int i=0;i<g->count;i++) {
			struct row *r=&rows[g->first+i];
			double x,y,bw,bh;item_box(i,&x,&y,&bw,&bh);
			gboolean sel=i==item,hov=hover_kind==HIT_ROW && hover_index==i;
			if(g->display) {
				chamfer(cr,x,y,bw,bh,5);rgba(cr,shell_mix(shell.glass,SHELL_BLACK,.35),1);cairo_fill_preserve(cr);
				rgba(cr,sel?shell.focus:shell_mix(shell.edge,shell.glass,.45),1);cairo_set_line_width(cr,sel?1.6:1);cairo_stroke(cr);
				if(sel || hov) corners(cr,x-4,y-4,bw+8,bh+8,16,5,sel?shell.focus:shell.edge,sel?2:1.2);
				text(cr,r->title,x+bw/2,y+bh/2-8,bw-16,17,PANGO_WEIGHT_NORMAL,shell.text,2,TRUE);
				text(cr,r->detail,x+bw/2,y+bh/2+14,bw-16,11,PANGO_WEIGHT_NORMAL,dim_ink(),2,FALSE);
			} else {
				if(sel) highlight(cr,x,y,bw,bh,TRUE);
				else if(hov) {cairo_rectangle(cr,x,y,bw,bh);rgba(cr,shell.well,.35);cairo_fill(cr);}
				char chip[3]={0};
				const char *src=*r->app?r->app:r->title;
				const char *dot=strrchr(src,'.');
				if(dot && dot[1]) src=dot+1;
				chip[0]=g_ascii_toupper(src[0]?src[0]:'?');chip[1]=src[0]?src[1]:0;
				chamfer(cr,x+12,y+(bh-24)/2,28,24,4);rgba(cr,shell_mix(shell.glass,shell.focus,.16),1);cairo_fill_preserve(cr);
				rgba(cr,shell_mix(shell.edge,shell.glass,.4),1);cairo_set_line_width(cr,1);cairo_stroke(cr);
				text(cr,chip,x+26,y+bh/2,0,11,PANGO_WEIGHT_SEMIBOLD,shell.text,2,FALSE);
				text(cr,r->title,x+52,y+bh/2-7,bw-60,13,sel?PANGO_WEIGHT_SEMIBOLD:PANGO_WEIGHT_NORMAL,shell.text,0,FALSE);
				text(cr,*r->app?r->app:"—",x+52,y+bh/2+10,bw-60,10,PANGO_WEIGHT_NORMAL,dim_ink(),0,FALSE);
			}
		}
	}
	cairo_rectangle(cr,14,height-FOOT+4,width-28,1);rgba(cr,shell_mix(shell.edge,shell.glass,.75),1);cairo_fill(cr);
	double x,y,bw,bh;
	hold_box(&x,&y,&bw,&bh);
	chamfer(cr,x+2,y+4,16,16,2);
	if(hold) {rgba(cr,shell.focus,1);cairo_fill_preserve(cr);}
	rgba(cr,shell_mix(shell.edge,shell.glass,.2),1);cairo_set_line_width(cr,1);cairo_stroke(cr);
	if(hold) {cairo_move_to(cr,x+6,y+12);cairo_line_to(cr,x+9,y+15);cairo_line_to(cr,x+14,y+9);rgba(cr,shell.glass,1);cairo_set_line_width(cr,1.6);cairo_stroke(cr);}
	text(cr,"Hold toasts while transmitting",x+26,y+12,bw-26,12,PANGO_WEIGHT_NORMAL,shell.text,0,FALSE);
	cancel_box(&x,&y,&bw,&bh);button(cr,x,y,bw,bh,"Cancel · Esc",FALSE,hover_kind==HIT_CANCEL);
	send_box(&x,&y,&bw,&bh);button(cr,x,y,bw,bh,"Transmit · Enter",TRUE,hover_kind==HIT_SEND);
}

/* ---------- actions ---------- */
static void finish(int index) {
	if(!open) return;
	unsigned s=serial;
	open=FALSE;
	gtk_widget_set_visible(pane,FALSE);
	gtk_widget_set_can_target(pane,FALSE);
	if(on_changed) on_changed();
	panelTransmitAnswer(s,index,hold);
}
static int chosen(void) {return n_groups?groups[group].first+item:-1;}
// Holding toasts defaults on for a display and off for a window until the
// user touches the box.
static void default_hold(void) {if(!hold_touched && n_groups) hold=groups[group].display;}
static void choose_group(int g) {
	if(g<0 || g>=n_groups) return;
	group=g;item=0;default_hold();
	gtk_widget_queue_draw(canvas);
}
static void pressed(GtkGestureClick *g,int n,double x,double y,gpointer d) {
	(void)g;(void)d;
	if(!open) return;
	gtk_widget_grab_focus(canvas);
	int index=-1;
	switch(hit_at(x,y,&index)) {
	case HIT_GROUP: choose_group(index);break;
	case HIT_ROW: item=index;gtk_widget_queue_draw(canvas);if(n>=2) finish(chosen());break;
	case HIT_HOLD: hold=!hold;hold_touched=TRUE;gtk_widget_queue_draw(canvas);break;
	case HIT_CANCEL: finish(-1);break;
	case HIT_SEND: finish(chosen());break;
	default: break;
	}
}
static void moved(GtkEventControllerMotion *m,double x,double y,gpointer d) {
	(void)m;(void)d;
	int index=-1;
	enum hit_kind k=hit_at(x,y,&index);
	if(k!=hover_kind || index!=hover_index) {hover_kind=k;hover_index=index;gtk_widget_queue_draw(canvas);}
}
static gboolean key(GtkEventControllerKey *k,guint keyval,guint code,GdkModifierType mods,gpointer d) {
	(void)k;(void)code;(void)d;
	if(!open) return FALSE;
	if(mods&(GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK)) return TRUE;
	int count=n_groups?groups[group].count:0,step=n_groups && groups[group].display?1:1;
	switch(gdk_keyval_to_lower(keyval)) {
	case GDK_KEY_Escape: finish(-1);break;
	case GDK_KEY_Return: case GDK_KEY_KP_Enter: finish(chosen());break;
	case GDK_KEY_Tab: case GDK_KEY_d: case GDK_KEY_Right: choose_group((group+1)%MAX(1,n_groups));break;
	case GDK_KEY_ISO_Left_Tab: case GDK_KEY_a: case GDK_KEY_Left: choose_group((group+n_groups-1)%MAX(1,n_groups));break;
	case GDK_KEY_s: case GDK_KEY_Down: if(item+step<count) item+=step;gtk_widget_queue_draw(canvas);break;
	case GDK_KEY_w: case GDK_KEY_Up: if(item>0) item--;gtk_widget_queue_draw(canvas);break;
	case GDK_KEY_space: hold=!hold;hold_touched=TRUE;gtk_widget_queue_draw(canvas);break;
	default: break;
	}
	return TRUE;
}

/* ---------- public ---------- */
static void rows_free(void) {
	for(int i=0;i<n_rows;i++) {g_free(rows[i].group);g_free(rows[i].title);g_free(rows[i].detail);g_free(rows[i].app);}
	n_rows=0;n_groups=0;
}
void transmit_picker_init(GtkOverlay *root,void (*changed)(void)) {
	on_changed=changed;
	pane=gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(pane),analog_glass_new());
	canvas=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(canvas),draw,NULL,NULL);
	gtk_widget_set_focusable(canvas,TRUE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(canvas),GTK_ACCESSIBLE_PROPERTY_LABEL,"Transmit",
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Choose a display or a window to share",-1);
	gtk_overlay_add_overlay(GTK_OVERLAY(pane),canvas);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(pane),canvas,TRUE);
	gtk_widget_set_halign(pane,GTK_ALIGN_CENTER);
	gtk_widget_set_valign(pane,GTK_ALIGN_CENTER);
	gtk_widget_set_size_request(canvas,BOARD_W,BOARD_H);
	GtkGesture *click=gtk_gesture_click_new();
	g_signal_connect(click,"pressed",G_CALLBACK(pressed),NULL);
	gtk_widget_add_controller(canvas,GTK_EVENT_CONTROLLER(click));
	GtkEventController *motion=gtk_event_controller_motion_new();
	g_signal_connect(motion,"motion",G_CALLBACK(moved),NULL);
	gtk_widget_add_controller(canvas,motion);
	GtkEventController *keys=gtk_event_controller_key_new();
	gtk_event_controller_set_propagation_phase(keys,GTK_PHASE_CAPTURE);
	g_signal_connect(keys,"key-pressed",G_CALLBACK(key),NULL);
	gtk_widget_add_controller(pane,keys);
	gtk_widget_set_visible(pane,FALSE);
	gtk_overlay_add_overlay(root,pane);
}
void transmit_picker_layout(int w,int h) {
	if(!canvas) return;
	gtk_widget_set_size_request(canvas,MIN(BOARD_W,MAX(480,w-48)),MIN(BOARD_H,MAX(360,h-120)));
}
gboolean transmit_picker_open(unsigned s,const char *text) {
	if(!pane) return FALSE;
	if(open) panelTransmitAnswer(serial,-1,0);
	rows_free();
	g_auto(GStrv) lines=g_strsplit(text?text:"","\n",-1);
	for(int i=0;lines[i] && n_rows<MAX_ROWS;i++) {
		g_auto(GStrv) f=g_strsplit(lines[i],"\t",5);
		if(g_strv_length(f)<5) continue;
		struct row *r=&rows[n_rows++];
		r->kind=f[0][0];r->group=g_strdup(f[1]);r->title=g_strdup(f[2]);r->detail=g_strdup(f[3]);r->app=g_strdup(f[4]);
	}
	// Rows arrive grouped; consecutive rows of one group form its column entry.
	for(int i=0;i<n_rows && n_groups<MAX_GROUPS;i++) {
		if(n_groups && !strcmp(groups[n_groups-1].name,rows[i].group)) {groups[n_groups-1].count++;continue;}
		groups[n_groups]=(struct group){.name=rows[i].group,.first=i,.count=1,.display=rows[i].kind=='d'};
		n_groups++;
	}
	if(!n_groups) return FALSE;
	serial=s;open=TRUE;group=0;item=0;hold_touched=FALSE;hover_kind=HIT_NONE;hover_index=-1;
	default_hold();
	gtk_widget_set_can_target(pane,TRUE);
	gtk_widget_set_visible(pane,TRUE);
	gtk_widget_grab_focus(canvas);
	gtk_widget_queue_draw(canvas);
	if(on_changed) on_changed();
	return TRUE;
}
void transmit_picker_cancel(unsigned s) {if(open && s==serial) finish(-1);}
gboolean transmit_picker_visible(void) {return pane && open;}
GtkWidget *transmit_picker_widget(void) {return pane;}
