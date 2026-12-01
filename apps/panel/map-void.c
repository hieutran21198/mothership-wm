//go:build linux && cgo && panel

#include <math.h>
#include "map-void.h"
#include "../../internal/shellpaint/paint.h"

// Void crimson is the pack's danger role, lit toward white and shaded toward
// black.
static unsigned lit(double t) {return shell_mix(shell.danger,SHELL_WHITE,t);}
static unsigned shade(double t) {return shell_mix(shell.danger,SHELL_BLACK,t);}

static void ellipse(cairo_t *cr,double rx,double ry) {
	cairo_save(cr);
	cairo_scale(cr,rx,ry);
	cairo_new_sub_path(cr);
	cairo_arc(cr,0,0,1,0,2*M_PI);
	cairo_restore(cr);
}

static void halo(cairo_t *cr,bool armed) {
	cairo_save(cr);
	cairo_scale(cr,62,43);
	cairo_pattern_t *glow=cairo_pattern_create_radial(0,0,0,0,0,1);
	shell_stop(glow,.42,shell.danger,0);
	shell_stop(glow,.58,shell.danger,armed?.34:.23);
	shell_stop(glow,.78,shade(.34),armed?.22:.14);
	shell_stop(glow,1,shade(.56),0);
	cairo_set_source(cr,glow);
	cairo_arc(cr,0,0,1,0,2*M_PI);
	cairo_fill(cr);
	cairo_pattern_destroy(glow);
	cairo_restore(cr);
}

static void lens(cairo_t *cr,cairo_pattern_t *stream,bool near,bool armed) {
	cairo_save(cr);
	cairo_rotate(cr,-M_PI/12);
	if(near) {
		cairo_move_to(cr,-57,1);
		cairo_curve_to(cr,-56,12,-30,21,3,20);
		cairo_curve_to(cr,31,19,56,10,60,0);
	} else {
		cairo_move_to(cr,-44,4);
		cairo_curve_to(cr,-49,-8,-33,-26,-8,-29);
		cairo_curve_to(cr,18,-33,42,-24,44,-11);
	}
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);
	shell_ink(cr,shell.danger,armed?.19:.12);
	cairo_set_line_width(cr,near?5:4);
	cairo_stroke_preserve(cr);
	cairo_set_source(cr,stream);
	cairo_set_line_width(cr,armed?1.65:1.2);
	cairo_stroke(cr);
	cairo_restore(cr);
}

static void particles(cairo_t *cr,double orbit,bool armed) {
	const double angle[]={.14,1.32,2.64,4.02,4.7,5.55};
	const double radii[]={52,49,54,50,55,51};
	cairo_save(cr);
	cairo_rotate(cr,-M_PI/12);
	for(unsigned i=0;i<sizeof angle/sizeof *angle;i++) {
		double a=orbit+angle[i];
		shell_ink(cr,lit(.3+(i%3)*.12),armed?.88:.62);
		cairo_new_sub_path(cr);
		cairo_arc(cr,radii[i]*cos(a),.49*radii[i]*sin(a),i%3==0?1.4:.85,0,2*M_PI);
		cairo_fill(cr);
	}
	cairo_restore(cr);
}

void map_void_paint(cairo_t *cr,double orbit,bool bright,bool warning) {
	halo(cr,bright);
	cairo_pattern_t *stream=cairo_pattern_create_linear(-56,21,56,-21);
	shell_stop(stream,0,shade(.5),.13);
	shell_stop(stream,.27,shade(.2),.74);
	shell_stop(stream,.55,shell.danger,1);
	shell_stop(stream,.77,lit(.63),1);
	shell_stop(stream,1,shell.danger,.08);
	lens(cr,stream,false,bright);

	ellipse(cr,MAP_VOID_RADIUS_X,MAP_VOID_RADIUS_Y);
	shell_ink(cr,SHELL_BLACK,1);
	cairo_fill_preserve(cr);
	shell_ink(cr,bright?lit(.42):shell_mix(lit(.2),SHELL_BLACK,.1),1);
	cairo_set_line_width(cr,bright?1.75:1.25);
	cairo_stroke(cr);

	lens(cr,stream,true,bright);
	cairo_pattern_destroy(stream);
	particles(cr,orbit,bright);
	if(!warning) return;
	shell_ink(cr,lit(.35),.92);
	cairo_set_line_width(cr,1.2);
	for(int side=-1;side<=1;side+=2) {
		for(int edge=-1;edge<=1;edge+=2) {
			cairo_move_to(cr,side*53,edge*22);
			cairo_line_to(cr,side*46,edge*29);
			cairo_line_to(cr,side*37,edge*29);
		}
	}
	cairo_stroke(cr);
}
