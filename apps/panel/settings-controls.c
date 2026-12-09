//go:build linux && cgo && panel

#include "settings-controls.h"
#include "shell-paint.h"
#include <math.h>

// Scale geometry in logical px. The cap is the GtkScale slider's hit box,
// so the painted cap and the input stay on the same position.
enum { CAP_W=22, CAP_H=30, SLOT_Y=4, SLOT_H=22, SLOT_PAD=12, TICKS=10 };

static void recess(cairo_t *cr,double x,double y,double w,double h,double cut,unsigned fill) {
	struct shell_point p[8];
	shell_octagon(p,x,y,w,h,cut);
	if(shell.machined) {
		shell_well(cr,p,8,fill,FALSE,FALSE);
		return;
	}
	shell_contour(cr,p,8,.5);
	shell_ink(cr,fill,1);
	cairo_fill_preserve(cr);
	shell_ink(cr,shell.edge,.8);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
}

static void focus_ring(cairo_t *cr,double x,double y,double w,double h,double cut) {
	struct shell_point p[8];
	shell_octagon(p,x,y,w,h,cut);
	shell_contour(cr,p,8,2.5);
	shell_ink(cr,shell.focus,1);
	cairo_set_line_width(cr,1.5);
	cairo_stroke(cr);
}

static unsigned key_state(GtkWidget *w,gboolean pressed) {
	if(!gtk_widget_is_sensitive(w)) return SHELL_KEY_OFF;
	GtkStateFlags s=gtk_widget_get_state_flags(w);
	return ((s&GTK_STATE_FLAG_PRELIGHT)?SHELL_KEY_HOVER:0)|(pressed?SHELL_KEY_DOWN:0);
}

// A raised cap with a grip line; the same bevel as a mechanical key.
static void cap(cairo_t *cr,double x,double y,double w,double h,unsigned state) {
	if(shell.machined) {
		shell_key(cr,x,y,w,h,3,state);
	} else {
		struct shell_point p[8];
		shell_octagon(p,x,y,w,h,3);
		shell_contour(cr,p,8,.5);
		shell_ink(cr,(state&SHELL_KEY_HOVER)?shell.header:shell.metal,1);
		cairo_fill_preserve(cr);
		shell_ink(cr,shell.edge,1);
		cairo_set_line_width(cr,1);
		cairo_stroke(cr);
	}
	const double gx=floor(x+w/2)+.5,drop=(state&SHELL_KEY_DOWN)?1:0;
	shell_ink(cr,shell_mix(shell.metal,SHELL_BLACK,.45),(state&SHELL_KEY_OFF)?.35:.8);
	cairo_move_to(cr,gx,y+h*.25+drop);cairo_line_to(cr,gx,y+h*.68+drop);
	cairo_set_line_width(cr,1);cairo_stroke(cr);
	shell_ink(cr,shell_mix(shell.metal,SHELL_WHITE,.6),(state&SHELL_KEY_OFF)?.3:.7);
	cairo_move_to(cr,gx+1,y+h*.25+drop);cairo_line_to(cr,gx+1,y+h*.68+drop);
	cairo_stroke(cr);
}

/* ---------- scale ---------- */

struct scale {
	GtkSpinButton *value;
	GtkWidget *range,*paint;
	gboolean log,syncing,dragging;
};

static double value_max(struct scale *s) {
	return gtk_adjustment_get_upper(gtk_spin_button_get_adjustment(s->value));
}
static double to_position(struct scale *s,double v) {
	return log10(MAX(0,v)+1)/log10(value_max(s)+1)*1000;
}
static double from_position(struct scale *s,double p) {
	GtkAdjustment *a=gtk_spin_button_get_adjustment(s->value);
	double step=gtk_adjustment_get_step_increment(a);
	double v=pow(10,p/1000*log10(value_max(s)+1))-1;
	if(step>0) v=round(v/step)*step;
	return CLAMP(v,gtk_adjustment_get_lower(a),gtk_adjustment_get_upper(a));
}
static void value_moved(GtkAdjustment *a,gpointer data) {
	struct scale *s=data;
	if(s->log && !s->syncing) {
		s->syncing=TRUE;
		gtk_range_set_value(GTK_RANGE(s->range),to_position(s,gtk_adjustment_get_value(a)));
		s->syncing=FALSE;
	}
	gtk_widget_queue_draw(s->paint);
}
static void position_moved(GtkRange *range,gpointer data) {
	struct scale *s=data;
	if(s->log && !s->syncing) {
		s->syncing=TRUE;
		gtk_spin_button_set_value(s->value,from_position(s,gtk_range_get_value(range)));
		s->syncing=FALSE;
	}
	gtk_widget_queue_draw(s->paint);
}

static void draw_scale(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)h;
	struct scale *s=data;
	if(w<CAP_W*2) return;
	GtkAdjustment *a=gtk_range_get_adjustment(GTK_RANGE(s->range));
	const double lo=gtk_adjustment_get_lower(a),hi=gtk_adjustment_get_upper(a);
	const double t=hi>lo?CLAMP((gtk_adjustment_get_value(a)-lo)/(hi-lo),0,1):0;
	const gboolean live=gtk_widget_is_sensitive(s->range);
	recess(cr,0,SLOT_Y,w,SLOT_H,3,shell.well);
	const double x0=SLOT_PAD,span=w-2*SLOT_PAD,line=SLOT_Y+SLOT_H/2.-1;
	shell_ink(cr,shell.text,live?.28:.14);
	for(int i=0;i<=TICKS;i++) cairo_rectangle(cr,round(x0+span*i/TICKS),SLOT_Y+SLOT_H-7,1,5);
	cairo_fill(cr);
	// The track runs under the cap center; lit from the start to the cap.
	const double cx=CAP_W/2.+t*(w-CAP_W);
	shell_ink(cr,shell_mix(shell.well,shell.text,.18),1);
	cairo_rectangle(cr,cx,line,MAX(0,x0+span-cx),2);cairo_fill(cr);
	shell_ink(cr,shell.accent,live?1:.35);
	cairo_rectangle(cr,x0,line,MAX(0,cx-x0),2);cairo_fill(cr);
	cap(cr,cx-CAP_W/2.,0,CAP_W,CAP_H,key_state(s->range,s->dragging));
	if(live && gtk_widget_has_visible_focus(s->range)) focus_ring(cr,cx-CAP_W/2.,0,CAP_W,CAP_H,3);
}

static void scale_state(GtkWidget *w,GtkStateFlags old,gpointer data) {
	(void)w;(void)old;
	gtk_widget_queue_draw(((struct scale *)data)->paint);
}
static void scale_pressed(GtkGestureClick *g,int n,double x,double y,gpointer data) {
	(void)g;(void)n;(void)x;(void)y;
	struct scale *s=data;
	s->dragging=TRUE;
	gtk_widget_queue_draw(s->paint);
}
static void scale_released(GtkGestureClick *g,int n,double x,double y,gpointer data) {
	(void)g;(void)n;(void)x;(void)y;
	struct scale *s=data;
	s->dragging=FALSE;
	gtk_widget_queue_draw(s->paint);
}
static void scale_ended(GtkGesture *g,GdkEventSequence *seq,gpointer data) {
	scale_released(NULL,0,0,0,data);(void)g;(void)seq;
}

// Left and right (and A, D) adjust; up and down (and W, S) move on, so the
// form still walks with the shell's movement keys.
static gboolean scale_key(GtkEventControllerKey *c,guint key,guint code,GdkModifierType mods,gpointer data) {
	(void)code;(void)data;
	if(mods&(GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK)) return FALSE;
	GtkWidget *w=gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(c));
	GtkWidget *root=GTK_WIDGET(gtk_widget_get_root(w));
	switch(key) {
	case GDK_KEY_Up: case GDK_KEY_w: case GDK_KEY_W:
		gtk_widget_child_focus(root,GTK_DIR_TAB_BACKWARD);
		return TRUE;
	case GDK_KEY_Down: case GDK_KEY_s: case GDK_KEY_S:
		gtk_widget_child_focus(root,GTK_DIR_TAB_FORWARD);
		return TRUE;
	case GDK_KEY_a: case GDK_KEY_A:
		g_signal_emit_by_name(w,"move-slider",GTK_SCROLL_STEP_LEFT);
		return TRUE;
	case GDK_KEY_d: case GDK_KEY_D:
		g_signal_emit_by_name(w,"move-slider",GTK_SCROLL_STEP_RIGHT);
		return TRUE;
	default:
		return FALSE;
	}
}

// A wheel over a scale scrolls the form; it never changes the value by accident.
static gboolean scale_scroll(GtkEventControllerScroll *c,double dx,double dy,gpointer data) {
	(void)dx;(void)data;
	GtkWidget *w=gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(c));
	GtkWidget *view=gtk_widget_get_ancestor(w,GTK_TYPE_SCROLLED_WINDOW);
	if(view) {
		GtkAdjustment *a=gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(view));
		const double step=gtk_event_controller_scroll_get_unit(c)==GDK_SCROLL_UNIT_WHEEL?
			pow(gtk_adjustment_get_page_size(a),2./3.):1;
		gtk_adjustment_set_value(a,gtk_adjustment_get_value(a)+dy*step);
	}
	return TRUE;
}

GtkWidget *settings_scale_new(GtkSpinButton *value,gboolean logarithmic,const char *name) {
	struct scale *s=g_new0(struct scale,1);
	s->value=value;
	s->log=logarithmic;
	GtkAdjustment *values=gtk_spin_button_get_adjustment(value);
	GtkAdjustment *a=logarithmic?gtk_adjustment_new(0,0,1000,10,100,0):values;
	s->range=gtk_scale_new(GTK_ORIENTATION_HORIZONTAL,a);
	gtk_scale_set_draw_value(GTK_SCALE(s->range),FALSE);
	gtk_range_set_round_digits(GTK_RANGE(s->range),logarithmic?0:gtk_spin_button_get_digits(value));
	gtk_widget_add_css_class(s->range,"settings-scale");
	gtk_widget_set_hexpand(s->range,TRUE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(s->range),GTK_ACCESSIBLE_PROPERTY_LABEL,name,-1);
	s->paint=gtk_drawing_area_new();
	gtk_widget_set_can_target(s->paint,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(s->paint),draw_scale,s,NULL);
	GtkWidget *overlay=gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(overlay),s->range);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),s->paint);
	gtk_widget_set_size_request(overlay,-1,CAP_H);
	g_object_set_data_full(G_OBJECT(overlay),"settings-scale",s,g_free);
	if(logarithmic) gtk_range_set_value(GTK_RANGE(s->range),to_position(s,gtk_adjustment_get_value(values)));
	g_signal_connect(values,"value-changed",G_CALLBACK(value_moved),s);
	g_signal_connect(s->range,"value-changed",G_CALLBACK(position_moved),s);
	g_signal_connect(s->range,"state-flags-changed",G_CALLBACK(scale_state),s);
	// Disabling the value (Panel gap without a pointer) disables the scale.
	g_object_bind_property(value,"sensitive",s->range,"sensitive",G_BINDING_SYNC_CREATE);
	GtkGesture *click=gtk_gesture_click_new();
	gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click),GTK_PHASE_CAPTURE);
	g_signal_connect(click,"pressed",G_CALLBACK(scale_pressed),s);
	g_signal_connect(click,"released",G_CALLBACK(scale_released),s);
	g_signal_connect(click,"cancel",G_CALLBACK(scale_ended),s);
	gtk_widget_add_controller(s->range,GTK_EVENT_CONTROLLER(click));
	GtkEventController *keys=gtk_event_controller_key_new();
	gtk_event_controller_set_propagation_phase(keys,GTK_PHASE_CAPTURE);
	g_signal_connect(keys,"key-pressed",G_CALLBACK(scale_key),NULL);
	gtk_widget_add_controller(s->range,keys);
	GtkEventController *wheel=gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
	gtk_event_controller_set_propagation_phase(wheel,GTK_PHASE_CAPTURE);
	g_signal_connect(wheel,"scroll",G_CALLBACK(scale_scroll),NULL);
	gtk_widget_add_controller(s->range,wheel);
	return overlay;
}

/* ---------- readout ---------- */

static void draw_readout(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;
	GtkWidget *value=data;
	recess(cr,0,0,w,h,4,shell.well);
	if(gtk_widget_is_sensitive(value) && gtk_widget_has_focus(value)) focus_ring(cr,0,0,w,h,4);
}
static void readout_focus(GtkEventControllerFocus *c,gpointer data) {
	(void)c;
	gtk_widget_queue_draw(GTK_WIDGET(data));
}

GtkWidget *settings_readout_new(GtkSpinButton *value,const char *unit) {
	GtkWidget *spin=GTK_WIDGET(value);
	// The scale beside it steps by mouse; the readout keeps typing and Up/Down.
	for(GtkWidget *c=gtk_widget_get_first_child(spin);c;c=gtk_widget_get_next_sibling(c))
		if(GTK_IS_BUTTON(c)) gtk_widget_set_visible(c,FALSE);
	gtk_editable_set_alignment(GTK_EDITABLE(value),1);
	gtk_widget_add_css_class(spin,"settings-readout-value");
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
	gtk_widget_add_css_class(row,"settings-readout");
	gtk_box_append(GTK_BOX(row),spin);
	GtkWidget *u=gtk_label_new(unit);
	gtk_widget_add_css_class(u,"settings-readout-unit");
	gtk_widget_set_valign(u,GTK_ALIGN_BASELINE_CENTER);
	gtk_box_append(GTK_BOX(row),u);
	GtkWidget *face=gtk_drawing_area_new();
	gtk_widget_set_can_target(face,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(face),draw_readout,spin,NULL);
	GtkWidget *overlay=gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(overlay),face);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),row);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(overlay),row,TRUE);
	gtk_widget_set_valign(overlay,GTK_ALIGN_CENTER);
	gtk_widget_set_halign(overlay,GTK_ALIGN_END);
	GtkEventController *focus=gtk_event_controller_focus_new();
	g_signal_connect(focus,"enter",G_CALLBACK(readout_focus),face);
	g_signal_connect(focus,"leave",G_CALLBACK(readout_focus),face);
	gtk_widget_add_controller(spin,focus);
	g_signal_connect_swapped(spin,"notify::sensitive",G_CALLBACK(gtk_widget_queue_draw),face);
	return overlay;
}

/* ---------- switch ---------- */

struct switch_parts { GtkWidget *button,*well,*cap; };

static void draw_switch_well(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;
	struct switch_parts *p=data;
	recess(cr,0,0,w,h,4,shell.well);
	if(gtk_widget_has_visible_focus(p->button)) focus_ring(cr,0,0,w,h,4);
}
static void draw_switch_cap(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;
	struct switch_parts *p=data;
	const gboolean on=gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(p->button));
	const double half=(w-4)/2.;
	const gboolean pressed=(gtk_widget_get_state_flags(p->button)&GTK_STATE_FLAG_ACTIVE)!=0;
	// On: the cap rests over OFF and the lit ON is exposed, and the reverse.
	cap(cr,on?2:2+half,2,half,h-4,key_state(p->button,pressed));
}
static void switch_changed(GtkWidget *w,gpointer data) {
	struct switch_parts *p=data;
	gtk_accessible_update_state(GTK_ACCESSIBLE(w),GTK_ACCESSIBLE_STATE_CHECKED,
		gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w))?GTK_ACCESSIBLE_TRISTATE_TRUE:GTK_ACCESSIBLE_TRISTATE_FALSE,-1);
	gtk_widget_queue_draw(p->well);
	gtk_widget_queue_draw(p->cap);
}
static void switch_state(GtkWidget *w,GtkStateFlags old,gpointer data) {
	(void)old;
	switch_changed(w,data);
}

GtkWidget *settings_switch_new(const char *name) {
	struct switch_parts *p=g_new0(struct switch_parts,1);
	p->button=g_object_new(GTK_TYPE_TOGGLE_BUTTON,"accessible-role",GTK_ACCESSIBLE_ROLE_SWITCH,NULL);
	gtk_widget_add_css_class(p->button,"settings-switch");
	gtk_accessible_update_property(GTK_ACCESSIBLE(p->button),GTK_ACCESSIBLE_PROPERTY_LABEL,name,-1);
	gtk_widget_set_valign(p->button,GTK_ALIGN_CENTER);
	gtk_widget_set_halign(p->button,GTK_ALIGN_END);
	p->well=gtk_drawing_area_new();
	gtk_widget_set_size_request(p->well,92,30);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(p->well),draw_switch_well,p,NULL);
	GtkWidget *words=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
	gtk_box_set_homogeneous(GTK_BOX(words),TRUE);
	GtkWidget *off=gtk_label_new("OFF"),*on=gtk_label_new("ON");
	gtk_widget_add_css_class(off,"settings-switch-off");
	gtk_widget_add_css_class(on,"settings-switch-on");
	gtk_box_append(GTK_BOX(words),off);
	gtk_box_append(GTK_BOX(words),on);
	p->cap=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(p->cap),draw_switch_cap,p,NULL);
	GtkWidget *parts[]={p->well,words,p->cap};
	for(size_t i=0;i<G_N_ELEMENTS(parts);i++) gtk_widget_set_can_target(parts[i],FALSE);
	GtkWidget *overlay=gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(overlay),p->well);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),words);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),p->cap);
	gtk_button_set_child(GTK_BUTTON(p->button),overlay);
	g_object_set_data_full(G_OBJECT(p->button),"settings-switch",p,g_free);
	g_signal_connect(p->button,"toggled",G_CALLBACK(switch_changed),p);
	g_signal_connect(p->button,"state-flags-changed",G_CALLBACK(switch_state),p);
	switch_changed(p->button,p);
	return p->button;
}

/* ---------- pocket ---------- */

static void draw_pocket(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)data;
	recess(cr,0,0,w,h,5,shell.machined?shell_mix(shell.metal,shell.metal_ink,.14):shell_mix(shell.glass,shell.well,.5));
}

GtkWidget *settings_pocket_new(GtkWidget *child) {
	GtkWidget *face=gtk_drawing_area_new();
	gtk_widget_set_can_target(face,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(face),draw_pocket,NULL,NULL);
	GtkWidget *overlay=gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(overlay),face);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay),child);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(overlay),child,TRUE);
	gtk_widget_add_css_class(overlay,"settings-pocket");
	return overlay;
}
