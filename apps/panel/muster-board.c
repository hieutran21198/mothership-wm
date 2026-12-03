//go:build linux && cgo && panel

#include "muster-board.h"
#include "analog-button.h"
#include "analog-glass.h"
#include "map_hud.h"
#include "shell-type.h"
#include "../../internal/shellpaint/paint.h"
#include <stdlib.h>
#include <string.h>

extern void panelMusterAnswer(int,char *);
extern void panelMusterMode(int);
extern void panelMusterLater(void);

enum { BOARD_W=520, HEAD=62, ROW=49, FOOT=78, FOLD_H=58, MAX_ROWS=64, MAX_CHIPS=8, FOLD_SECONDS=8 };
enum hit_kind { HIT_NONE, HIT_ROW, HIT_CHECK, HIT_MODE, HIT_LATER, HIT_MUSTER, HIT_HIDE };
enum phase { OFFER, RUNNING, DONE };

struct row {
	char *name,*detail,*count,*status;
	char *chips[MAX_CHIPS];
	int n_chips;
	gboolean checked,amber;
};

static GtkWidget *pane,*canvas;
static void (*on_changed)(void);
static gboolean open;
static enum phase phase;
static struct row rows[MAX_ROWS];
static int n_rows,focus,scroll,hover_kind,hover_index=-1,mode;
static char *subtitle,*summary;
static int width=BOARD_W,height=300,max_h=600;
static guint fold_timer;

/* ---------- drawing helpers ---------- */
static void rgba(cairo_t *cr,unsigned rgb,double a) {
	cairo_set_source_rgba(cr,(rgb>>16)/255.,((rgb>>8)&255)/255.,(rgb&255)/255.,a);
}
static unsigned dim_ink(void) {return shell_mix(shell.header_ink,shell.glass,.2);}
static unsigned faint_ink(void) {return shell_mix(shell.header_ink,shell.glass,.55);}
static unsigned lit_ink(void) {return shell_mix(shell.focus,shell.text,.5);}
static unsigned amber_ink(void) {return shell.warn;}
static void chamfer(cairo_t *cr,double x,double y,double w,double h,double c) {
	cairo_move_to(cr,x+c,y);cairo_line_to(cr,x+w-c,y);cairo_line_to(cr,x+w,y+c);
	cairo_line_to(cr,x+w,y+h-c);cairo_line_to(cr,x+w-c,y+h);cairo_line_to(cr,x+c,y+h);
	cairo_line_to(cr,x,y+h-c);cairo_line_to(cr,x,y+c);cairo_close_path(cr);
}
static double text(cairo_t *cr,const char *s,double x,double y,double max,double size,PangoWeight weight,
		unsigned rgb,double alpha,int align,gboolean title) {
	if(!s || !*s) return 0;
	PangoLayout *l=pango_cairo_create_layout(cr);
	PangoFontDescription *f=shell_font_description(title?shell_display_font:NULL,size,weight);
	pango_layout_set_font_description(l,f);
	pango_layout_set_text(l,s,-1);
	pango_layout_set_single_paragraph_mode(l,TRUE);
	if(max>0) {pango_layout_set_width(l,(int)(max*PANGO_SCALE));pango_layout_set_ellipsize(l,PANGO_ELLIPSIZE_END);}
	int tw,th;pango_layout_get_pixel_size(l,&tw,&th);
	double left=align==1?x-tw:align==2?x-tw/2.:x;
	rgba(cr,rgb,alpha);cairo_move_to(cr,left,y-th/2.);pango_cairo_show_layout(cr,l);
	pango_font_description_free(f);g_object_unref(l);
	return tw;
}
static void corners(cairo_t *cr,double x,double y,double w,double h,double len,double k,unsigned rgb,double lw) {
	double p[4][4][2]={{{x,y+len},{x,y+k},{x+k,y},{x+len,y}},{{x+w-len,y},{x+w-k,y},{x+w,y+k},{x+w,y+len}},
		{{x+w,y+h-len},{x+w,y+h-k},{x+w-k,y+h},{x+w-len,y+h}},{{x+len,y+h},{x+k,y+h},{x,y+h-k},{x,y+h-len}}};
	for(int i=0;i<4;i++) {cairo_move_to(cr,p[i][0][0],p[i][0][1]);for(int j=1;j<4;j++) cairo_line_to(cr,p[i][j][0],p[i][j][1]);}
	rgba(cr,rgb,1);cairo_set_line_width(cr,lw);cairo_set_line_cap(cr,CAIRO_LINE_CAP_SQUARE);cairo_stroke(cr);
}
static void button(cairo_t *cr,double x,double y,double w,double h,const char *label,gboolean primary,gboolean hovered) {
	analog_button_paint(cr,x,y,w,h,(primary?GTK_STATE_FLAG_CHECKED:0)|(hovered?GTK_STATE_FLAG_PRELIGHT:0));
	text(cr,label,x+w/2,y+h/2,0,11,PANGO_WEIGHT_SEMIBOLD,primary?lit_ink():shell.text,1,2,FALSE);
}
static double keycap(cairo_t *cr,double x,double y,const char *key) {
	PangoLayout *l=pango_cairo_create_layout(cr);
	PangoFontDescription *f=shell_font_description(NULL,9,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(l,f);pango_layout_set_text(l,key,-1);
	int tw,th;pango_layout_get_pixel_size(l,&tw,&th);
	double w=MAX(16,tw+10);
	chamfer(cr,x,y-8,w,16,3);rgba(cr,shell_mix(shell.glass,shell.text,.12),1);cairo_fill_preserve(cr);
	rgba(cr,shell_mix(shell.edge,shell.glass,.3),1);cairo_set_line_width(cr,1);cairo_stroke(cr);
	rgba(cr,shell.text,1);cairo_move_to(cr,x+(w-tw)/2,y-th/2.);pango_cairo_show_layout(cr,l);
	pango_font_description_free(f);g_object_unref(l);
	return w;
}

/* ---------- layout ---------- */
static int visible_rows(void) {return MAX(1,(height-HEAD-(phase==OFFER?FOOT:44))/ROW);}
static double row_y(int i) {return HEAD+(i-scroll)*ROW;}
static gboolean inside(double px,double py,double x,double y,double w,double h) {return px>=x && py>=y && px<=x+w && py<=y+h;}
static void mode_box(int i,double *x,double *y,double *w,double *h) {*w=58;*h=24;*x=72+i*(*w+4);*y=height-FOOT+14;}
static void later_box(double *x,double *y,double *w,double *h) {*w=92;*h=28;*x=width-18-112-10-*w;*y=height-FOOT+12;}
static void muster_box(double *x,double *y,double *w,double *h) {*w=112;*h=28;*x=width-18-*w;*y=height-FOOT+12;}
static void hide_box(double *x,double *y,double *w,double *h) {*w=92;*h=26;*x=width-18-*w;*y=height-34;}
static enum hit_kind hit_at(double x,double y,int *index) {
	double bx,by,bw,bh;
	if(phase==DONE) return HIT_HIDE;
	for(int i=scroll;i<n_rows && i<scroll+visible_rows();i++) {
		double ry=row_y(i);
		if(phase==OFFER && inside(x,y,14,ry,30,ROW-4)) {*index=i;return HIT_CHECK;}
		if(inside(x,y,10,ry,width-20,ROW-4)) {*index=i;return HIT_ROW;}
	}
	if(phase==RUNNING) {hide_box(&bx,&by,&bw,&bh);return inside(x,y,bx,by,bw,bh)?HIT_HIDE:HIT_NONE;}
	for(int i=0;i<3;i++) {mode_box(i,&bx,&by,&bw,&bh);if(inside(x,y,bx,by,bw,bh)) {*index=i;return HIT_MODE;}}
	later_box(&bx,&by,&bw,&bh);if(inside(x,y,bx,by,bw,bh)) return HIT_LATER;
	muster_box(&bx,&by,&bw,&bh);if(inside(x,y,bx,by,bw,bh)) return HIT_MUSTER;
	return HIT_NONE;
}

/* ---------- drawing ---------- */
static void draw_check(cairo_t *cr,double x,double y,gboolean on) {
	chamfer(cr,x,y,16,16,2);
	if(on) {rgba(cr,shell.focus,1);cairo_fill_preserve(cr);}
	rgba(cr,shell_mix(shell.edge,shell.glass,.2),1);cairo_set_line_width(cr,1);cairo_stroke(cr);
	if(on) {
		cairo_move_to(cr,x+4,y+8);cairo_line_to(cr,x+7,y+11);cairo_line_to(cr,x+12,y+5);
		rgba(cr,shell.glass,1);cairo_set_line_width(cr,1.6);cairo_stroke(cr);
	}
}
static void draw_row(cairo_t *cr,int i) {
	struct row *r=&rows[i];
	double y=row_y(i),h=ROW-4,mid=y+h/2;
	gboolean on=phase!=OFFER || r->checked;
	if(i==focus && phase==OFFER) {
		cairo_rectangle(cr,10,y,width-20,h);rgba(cr,shell.well,.65);cairo_fill(cr);
		corners(cr,10,y,width-20,h,9,3,shell.focus,1.2);
		cairo_rectangle(cr,11,y+6,2.5,h-12);rgba(cr,shell.focus,1);cairo_fill(cr);
	} else if(hover_index==i && (hover_kind==HIT_ROW || hover_kind==HIT_CHECK)) {
		cairo_rectangle(cr,10,y,width-20,h);rgba(cr,shell.well,.35);cairo_fill(cr);
	}
	double x=22;
	if(phase==OFFER) {draw_check(cr,x,mid-8,r->checked);x+=24;}
	if(on) {
		cairo_save(cr);
		cairo_push_group(cr);
		map_hud_contact_art(cr,FALSE,x,mid-7,34,14);
		cairo_pop_group_to_source(cr);
		cairo_paint_with_alpha(cr,phase==RUNNING && r->status && !strcmp(r->status,"Queued")?.45:1);
		cairo_restore(cr);
	}
	x+=40;
	g_autofree char *upper=g_utf8_strup(r->name,-1);
	text(cr,upper,x,mid-7,150,13,PANGO_WEIGHT_NORMAL,on?shell.text:faint_ink(),1,0,TRUE);
	text(cr,r->detail,x,mid+10,150,9,PANGO_WEIGHT_SEMIBOLD,on?dim_ink():faint_ink(),1,0,FALSE);
	double cx=x+156;
	for(int c=0;c<r->n_chips && cx<width-120;c++) {
		chamfer(cr,cx,mid-10,24,20,3);
		rgba(cr,shell_mix(shell.glass,shell.focus,on?.16:.06),1);cairo_fill_preserve(cr);
		rgba(cr,shell_mix(shell.edge,shell.glass,on?.4:.7),1);cairo_set_line_width(cr,1);cairo_stroke(cr);
		text(cr,r->chips[c],cx+12,mid,0,10,PANGO_WEIGHT_SEMIBOLD,on?shell.text:faint_ink(),1,2,FALSE);
		cx+=29;
	}
	const char *right=phase!=OFFER && r->status?r->status:r->count;
	unsigned ink=r->amber?amber_ink():phase!=OFFER && r->status && !strcmp(r->status,"Ready")?lit_ink():on?dim_ink():faint_ink();
	text(cr,right,width-24,mid,104,10,PANGO_WEIGHT_SEMIBOLD,ink,1,1,FALSE);
}
static void draw(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer d) {
	(void)a;(void)d;
	width=w;height=h;
	if(phase==DONE) {
		text(cr,"FLEET MUSTERED",22,h/2.-8,0,15,PANGO_WEIGHT_NORMAL,shell.text,1,0,TRUE);
		text(cr,summary,22,h/2.+11,w-44,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		return;
	}
	text(cr,"MUSTER ROLL",22,26,0,16,PANGO_WEIGHT_NORMAL,shell.text,1,0,TRUE);
	text(cr,phase==RUNNING?"Mustering · you can keep working on Home":subtitle,22,45,w-44,10,
		PANGO_WEIGHT_NORMAL,phase==RUNNING?lit_ink():amber_ink(),.9,0,FALSE);
	cairo_save(cr);
	cairo_rectangle(cr,0,HEAD-2,w,visible_rows()*ROW+2);cairo_clip(cr);
	for(int i=scroll;i<n_rows && i<scroll+visible_rows()+1;i++) draw_row(cr,i);
	cairo_restore(cr);
	if(n_rows>visible_rows()) {
		double track=visible_rows()*ROW-8,thumb=MAX(16,track*visible_rows()/n_rows);
		double ty=HEAD+(track-thumb)*scroll/MAX(1,n_rows-visible_rows());
		cairo_rectangle(cr,w-6,ty,2,thumb);rgba(cr,shell.edge,.6);cairo_fill(cr);
	}
	double x,y,bw,bh;
	if(phase==RUNNING) {
		cairo_rectangle(cr,14,h-44,w-28,1);rgba(cr,shell_mix(shell.edge,shell.glass,.75),1);cairo_fill(cr);
		text(cr,"Apps join their Nodes as they open.",22,h-21,w-160,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
		hide_box(&x,&y,&bw,&bh);button(cr,x,y,bw,bh,"Hide · Esc",FALSE,hover_kind==HIT_HIDE);
		return;
	}
	cairo_rectangle(cr,14,h-FOOT+4,w-28,1);rgba(cr,shell_mix(shell.edge,shell.glass,.75),1);cairo_fill(cr);
	text(cr,"At login",22,h-FOOT+26,0,10,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
	static const char *modes[]={"Ask","Always","Off"};
	for(int i=0;i<3;i++) {
		mode_box(i,&x,&y,&bw,&bh);
		analog_button_paint(cr,x,y,bw,bh,(i==mode?GTK_STATE_FLAG_CHECKED:0)|
			(hover_kind==HIT_MODE && hover_index==i?GTK_STATE_FLAG_PRELIGHT:0));
		text(cr,modes[i],x+bw/2,y+bh/2,0,10,PANGO_WEIGHT_SEMIBOLD,i==mode?lit_ink():shell.text,1,2,FALSE);
	}
	later_box(&x,&y,&bw,&bh);button(cr,x,y,bw,bh,"Later · Esc",FALSE,hover_kind==HIT_LATER);
	muster_box(&x,&y,&bw,&bh);button(cr,x,y,bw,bh,"Muster · Enter",TRUE,hover_kind==HIT_MUSTER);
	double kx=22,ky=h-14;
	kx+=keycap(cr,kx,ky,"Space")+6;
	kx+=text(cr,"Leave out",kx,ky,0,9,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE)+14;
	kx+=keycap(cr,kx,ky,"W")+4;
	kx+=keycap(cr,kx,ky,"S")+14;
	kx+=keycap(cr,kx,ky,"Enter")+6;
	text(cr,"Muster",kx,ky,0,9,PANGO_WEIGHT_NORMAL,dim_ink(),1,0,FALSE);
}

/* ---------- actions ---------- */
static void rows_free(void) {
	for(int i=0;i<n_rows;i++) {
		g_free(rows[i].name);g_free(rows[i].detail);g_free(rows[i].count);g_free(rows[i].status);
		for(int c=0;c<rows[i].n_chips;c++) g_free(rows[i].chips[c]);
	}
	memset(rows,0,sizeof rows);
	n_rows=0;
}
static void resize(void) {
	int want=phase==DONE?FOLD_H:HEAD+MIN(n_rows,MAX(1,(max_h-HEAD-FOOT)/ROW))*ROW+(phase==OFFER?FOOT:44);
	gtk_widget_set_size_request(canvas,width,MIN(want,MAX(FOLD_H,max_h)));
	height=MIN(want,MAX(FOLD_H,max_h));
}
static void hide(void) {
	if(!open) return;
	open=FALSE;
	if(fold_timer) {g_source_remove(fold_timer);fold_timer=0;}
	gtk_widget_set_visible(pane,FALSE);
	gtk_widget_set_can_target(pane,FALSE);
	if(on_changed) on_changed();
}
static void keep_focus_visible(void) {
	int v=visible_rows();
	if(focus<scroll) scroll=focus;
	if(focus>=scroll+v) scroll=focus-v+1;
	scroll=CLAMP(scroll,0,MAX(0,n_rows-v));
}
static void answer(gboolean muster) {
	if(!open || phase!=OFFER) return;
	if(!muster) {hide();panelMusterLater();return;}
	GString *chosen=g_string_new(NULL);
	for(int i=0;i<n_rows;i++) if(rows[i].checked) g_string_append_printf(chosen,"%s\n",rows[i].name);
	if(!chosen->len) {g_string_free(chosen,TRUE);return;}
	phase=RUNNING;
	for(int i=0;i<n_rows;i++) {
		g_free(rows[i].status);
		rows[i].status=g_strdup(rows[i].checked?"Queued":"Left out");
	}
	resize();
	gtk_widget_queue_draw(canvas);
	if(on_changed) on_changed();
	panelMusterAnswer(1,chosen->str);
	g_string_free(chosen,TRUE);
}
static void toggle(int i) {
	if(i<0 || i>=n_rows) return;
	rows[i].checked=!rows[i].checked;
	gtk_widget_queue_draw(canvas);
}
static void set_mode(int m) {
	if(m==mode) return;
	mode=m;
	gtk_widget_queue_draw(canvas);
	panelMusterMode(m);
}
static void pressed(GtkGestureClick *g,int n,double x,double y,gpointer d) {
	(void)g;(void)d;
	if(!open) return;
	gtk_widget_grab_focus(canvas);
	int index=-1;
	switch(hit_at(x,y,&index)) {
	case HIT_CHECK: toggle(index);focus=index;break;
	case HIT_ROW:
		if(phase!=OFFER) break;
		focus=index;
		if(n>=2) toggle(index);
		gtk_widget_queue_draw(canvas);
		break;
	case HIT_MODE: set_mode(index);break;
	case HIT_LATER: answer(FALSE);break;
	case HIT_MUSTER: answer(TRUE);break;
	case HIT_HIDE: hide();break;
	default: break;
	}
}
static void moved(GtkEventControllerMotion *m,double x,double y,gpointer d) {
	(void)m;(void)d;
	int index=-1;
	enum hit_kind k=hit_at(x,y,&index);
	if(k!=hover_kind || index!=hover_index) {hover_kind=k;hover_index=index;gtk_widget_queue_draw(canvas);}
}
static void left(GtkEventControllerMotion *m,gpointer d) {
	(void)m;(void)d;
	if(hover_kind!=HIT_NONE) {hover_kind=HIT_NONE;hover_index=-1;gtk_widget_queue_draw(canvas);}
}
static gboolean scrolled(GtkEventControllerScroll *s,double dx,double dy,gpointer d) {
	(void)s;(void)dx;(void)d;
	int v=visible_rows();
	scroll=CLAMP(scroll+(dy>0?1:dy<0?-1:0),0,MAX(0,n_rows-v));
	gtk_widget_queue_draw(canvas);
	return TRUE;
}
static gboolean key(GtkEventControllerKey *k,guint keyval,guint code,GdkModifierType mods,gpointer d) {
	(void)k;(void)code;(void)d;
	if(!open || phase!=OFFER) return FALSE;
	if(mods&(GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK)) return TRUE;
	switch(gdk_keyval_to_lower(keyval)) {
	case GDK_KEY_Escape: answer(FALSE);break;
	case GDK_KEY_Return: case GDK_KEY_KP_Enter: answer(TRUE);break;
	case GDK_KEY_space: toggle(focus);break;
	case GDK_KEY_s: case GDK_KEY_Down: if(focus+1<n_rows) focus++;keep_focus_visible();gtk_widget_queue_draw(canvas);break;
	case GDK_KEY_w: case GDK_KEY_Up: if(focus>0) focus--;keep_focus_visible();gtk_widget_queue_draw(canvas);break;
	default: break;
	}
	return TRUE;
}
static gboolean fold_done(gpointer d) {(void)d;fold_timer=0;hide();return G_SOURCE_REMOVE;}

/* ---------- public ---------- */
void muster_board_init(GtkOverlay *root,void (*changed)(void)) {
	on_changed=changed;
	pane=gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(pane),analog_glass_new());
	canvas=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(canvas),draw,NULL,NULL);
	gtk_widget_set_focusable(canvas,TRUE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(canvas),GTK_ACCESSIBLE_PROPERTY_LABEL,"Muster roll",
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Bring back the Nodes of the last session",-1);
	gtk_overlay_add_overlay(GTK_OVERLAY(pane),canvas);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(pane),canvas,TRUE);
	gtk_widget_set_halign(pane,GTK_ALIGN_START);
	gtk_widget_set_valign(pane,GTK_ALIGN_START);
	gtk_widget_set_size_request(canvas,BOARD_W,height);
	GtkGesture *click=gtk_gesture_click_new();
	g_signal_connect(click,"pressed",G_CALLBACK(pressed),NULL);
	gtk_widget_add_controller(canvas,GTK_EVENT_CONTROLLER(click));
	GtkEventController *motion=gtk_event_controller_motion_new();
	g_signal_connect(motion,"motion",G_CALLBACK(moved),NULL);
	g_signal_connect(motion,"leave",G_CALLBACK(left),NULL);
	gtk_widget_add_controller(canvas,motion);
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
void muster_board_layout(int x,int y,int max_width,int max_height) {
	if(!pane) return;
	gtk_widget_set_margin_start(pane,MAX(0,x));
	gtk_widget_set_margin_top(pane,MAX(0,y));
	width=MIN(BOARD_W,MAX(360,max_width));
	max_h=MAX(FOLD_H,max_height);
	resize();
}
gboolean muster_board_open(const char *text) {
	if(!pane) return FALSE;
	if(fold_timer) {g_source_remove(fold_timer);fold_timer=0;}
	rows_free();
	g_auto(GStrv) lines=g_strsplit(text?text:"","\n",-1);
	if(!lines[0]) return FALSE;
	g_auto(GStrv) head=g_strsplit(lines[0],"\t",2);
	g_free(subtitle);subtitle=g_strdup(head[0]?head[0]:"");
	mode=head[0] && head[1]?CLAMP(atoi(head[1]),0,2):0;
	for(int i=1;lines[i] && n_rows<MAX_ROWS;i++) {
		g_auto(GStrv) f=g_strsplit(lines[i],"\t",4);
		if(g_strv_length(f)<4) continue;
		struct row *r=&rows[n_rows++];
		r->name=g_strdup(f[0]);r->detail=g_strdup(f[1]);r->count=g_strdup(f[3]);r->checked=TRUE;
		g_auto(GStrv) chips=g_strsplit(f[2],",",MAX_CHIPS);
		for(int c=0;chips[c] && r->n_chips<MAX_CHIPS;c++) if(*chips[c]) r->chips[r->n_chips++]=g_strdup(chips[c]);
	}
	if(!n_rows) return FALSE;
	phase=OFFER;open=TRUE;focus=0;scroll=0;hover_kind=HIT_NONE;hover_index=-1;
	resize();
	gtk_widget_set_can_target(pane,TRUE);
	gtk_widget_set_visible(pane,TRUE);
	gtk_widget_grab_focus(canvas);
	gtk_widget_queue_draw(canvas);
	if(on_changed) on_changed();
	return TRUE;
}
void muster_board_status(const char *node,const char *status,gboolean amber) {
	for(int i=0;i<n_rows;i++) if(!g_strcmp0(rows[i].name,node)) {
		g_free(rows[i].status);rows[i].status=g_strdup(status);rows[i].amber=amber;
		if(open) gtk_widget_queue_draw(canvas);
		return;
	}
}
void muster_board_done(const char *text) {
	g_free(summary);summary=g_strdup(text);
	if(!pane) return;
	phase=DONE;
	if(!open) {
		open=TRUE;
		gtk_widget_set_can_target(pane,TRUE);
		gtk_widget_set_visible(pane,TRUE);
	}
	resize();
	gtk_widget_queue_draw(canvas);
	if(fold_timer) g_source_remove(fold_timer);
	fold_timer=g_timeout_add_seconds(FOLD_SECONDS,fold_done,NULL);
	if(on_changed) on_changed();
}
void muster_board_close(void) {
	if(open && phase==OFFER) {answer(FALSE);return;}
	hide();
}
gboolean muster_board_visible(void) {return pane && open;}
gboolean muster_board_wants_keys(void) {return pane && open && phase==OFFER;}
GtkWidget *muster_board_widget(void) {return pane;}
int muster_board_right(void) {return pane && open?gtk_widget_get_margin_start(pane)+width+8:0;}
