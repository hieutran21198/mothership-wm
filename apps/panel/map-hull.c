//go:build linux && cgo && panel

#include "../../internal/shellpaint/paint.h"
#include "map-hull.h"
#include <math.h>
#include <stddef.h>

// Light falls from starboard-forward and stays fixed to the hull as it turns.
#define LIGHT_X (.55/1.004042)
#define LIGHT_Y (-.84/1.004042)

static const double deck[3]={.065,.13,.165};
static const double bevel_hi[3]={.36,.57,.63},bevel_lo[3]={.02,.05,.07};
static const double edge_hi[3]={.68,.91,.95},edge_lo[3]={.005,.02,.035};
static const double tower[3]={.20,.34,.39};

static double mix(double a,double b,double t) { return a+(b-a)*t; }
static double clamp01(double v) { return v<0?0:v>1?1:v; }

// The art stores tone steps, not final colours. Each finish maps a step onto its
// own two anchors from the pack palette: a dark hull under the glass finish, a
// light machined hull otherwise.
static unsigned plate_tone(double r,double g,double b) {
	const double step=.2126*r+.7152*g+.0722*b;
	if(shell.machined)
		return shell_mix(shell_mix(shell.metal,SHELL_BLACK,.26),shell_mix(shell.metal,SHELL_WHITE,.62),clamp01(step*3.4));
	return shell_mix(shell.well,shell_mix(shell.edge,shell.focus,.5),clamp01((step-.06)/.634));
}
static void plate_ink(cairo_t *cr,double r,double g,double b) {
	shell_ink(cr,plate_tone(r,g,b),1);
}
// Seams, barrels and masts. On a light hull they are ink, heavier where the
// art's line is dark.
static void line_ink(cairo_t *cr,double r,double g,double b,double alpha) {
	if(shell.machined) shell_ink(cr,shell.metal_ink,(.2126*r+.7152*g+.0722*b>.4?.5:.85)*alpha);
	else shell_ink(cr,plate_tone(r,g,b),alpha);
}

struct edge { double x0,y0,x1,y1,nx,ny,light; };

// Outward normal of edge i, and how squarely it faces the light (-1..1).
static int edge_at(const struct fleet_point *p,unsigned n,unsigned i,double orient,int skip_axis,struct edge *e) {
	const struct fleet_point a=p[i],b=p[(i+1)%n];
	double len=hypot(b.x-a.x,b.y-a.y);
	if(len<.01 || (skip_axis && fabs(a.x)<.01 && fabs(b.x)<.01)) return 0;
	*e=(struct edge){a.x,a.y,b.x,b.y,orient*(b.y-a.y)/len,-orient*(b.x-a.x)/len,0};
	e->light=e->nx*LIGHT_X+e->ny*LIGHT_Y;
	return 1;
}

static double orientation(const struct fleet_point *p,unsigned n) {
	double area=0;
	for(unsigned i=0;i<n;i++) area+=p[i].x*p[(i+1)%n].y-p[(i+1)%n].x*p[i].y;
	return area>=0?1:-1;
}

static void polygon(cairo_t *cr,const struct fleet_point *p,unsigned n) {
	cairo_move_to(cr,p[0].x,p[0].y);
	for(unsigned i=1;i<n;i++) cairo_line_to(cr,p[i].x,p[i].y);
	cairo_close_path(cr);
}

// Raised plates catch light on the edges facing it and shadow the rest;
// recessed plates invert. Edges on the centre line, where two mirrored
// plates meet, stay unlit so the pair reads as one plate.
static void lit_edges(cairo_t *cr,const struct fleet_point *p,unsigned n,double width,int raise) {
	double orient=orientation(p,n);
	struct edge e;
	cairo_set_line_width(cr,width);
	for(unsigned i=0;i<n;i++) {
		if(!edge_at(p,n,i,orient,1,&e)) continue;
		double d=e.light*raise;
		if(fabs(d)<.15) continue;
		cairo_move_to(cr,e.x0,e.y0);cairo_line_to(cr,e.x1,e.y1);
		// A lit edge is a highlight on any hull; a shaded one is the hull's ink.
		if(d>0) {
			if(shell.machined) cairo_set_source_rgba(cr,1,1,1,.25+.6*d);
			else shell_ink(cr,plate_tone(edge_hi[0],edge_hi[1],edge_hi[2]),.2+.6*d);
		} else if(shell.machined) shell_ink(cr,shell.metal_ink,.3-.5*d);
		else shell_ink(cr,plate_tone(edge_lo[0],edge_lo[1],edge_lo[2]),.3-.6*d);
		cairo_stroke(cr);
	}
}

void fleet_art_paint(cairo_t *cr,const struct fleet_art *art,const struct fleet_point *outline,unsigned n) {
	cairo_save(cr);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_BUTT);
	cairo_set_line_join(cr,CAIRO_LINE_JOIN_MITER);
	double r=art->reach;
	cairo_pattern_t *g=cairo_pattern_create_linear(r*.45,-r,-r*.45,r);
	shell_stop(g,0,plate_tone(mix(deck[0],.22,.4),mix(deck[1],.38,.4),mix(deck[2],.44,.4)),1);
	shell_stop(g,1,plate_tone(deck[0]*.65,deck[1]*.65,deck[2]*.65),1);
	polygon(cr,outline,n);
	cairo_set_source(cr,g);
	cairo_fill(cr);
	cairo_pattern_destroy(g);

	// Chamfered armour band inside the outline, shaded by edge direction.
	double orient=orientation(outline,n),b=art->bevel;
	struct edge e;
	for(unsigned i=0;i<n;i++) {
		if(!edge_at(outline,n,i,orient,0,&e)) continue;
		double t=pow(clamp01(e.light*.5+.5),1.6);
		cairo_move_to(cr,e.x0,e.y0);cairo_line_to(cr,e.x1,e.y1);
		cairo_line_to(cr,e.x1-e.nx*b,e.y1-e.ny*b);cairo_line_to(cr,e.x0-e.nx*b,e.y0-e.ny*b);
		cairo_close_path(cr);
		plate_ink(cr,mix(bevel_lo[0],bevel_hi[0],t),mix(bevel_lo[1],bevel_hi[1],t),mix(bevel_lo[2],bevel_hi[2],t));
		cairo_fill(cr);
	}

	for(unsigned i=0;i<art->plate_count;i++) {
		const struct fleet_plate *pl=&art->plates[i];
		const struct fleet_point *pts=art->points+pl->first;
		polygon(cr,pts,pl->count);
		// A recessed plate on a light hull is a dark opening, not a darker metal.
		if(shell.machined && pl->raise<0) shell_ink(cr,shell_mix(shell.metal,shell.metal_ink,.6),1);
		else plate_ink(cr,pl->r,pl->g,pl->b);
		cairo_fill(cr);
		if(pl->raise) lit_edges(cr,pts,pl->count,.26,pl->raise);
	}

	for(unsigned i=0;i<art->stroke_count;i++) {
		const struct fleet_stroke *s=&art->strokes[i];
		const struct fleet_point *pts=art->points+s->first;
		cairo_move_to(cr,pts[0].x,pts[0].y);
		for(unsigned k=1;k<s->count;k++) cairo_line_to(cr,pts[k].x,pts[k].y);
		double dash[2]={s->dash_on,s->dash_off};
		cairo_set_dash(cr,dash,s->dash_on>0?2:0,0);
		line_ink(cr,s->r,s->g,s->b,1);
		cairo_set_line_width(cr,s->width);
		cairo_stroke(cr);
	}
	cairo_set_dash(cr,NULL,0,0);

	// Static turrets (barrels forward) and sensor masts. Nothing rotates.
	for(unsigned i=0;i<art->turret_count;i++) {
		double x=art->turrets[i].x,y=art->turrets[i].y,k=art->turrets[i].radius;
		for(int side=-1;side<=1;side+=2) {
			cairo_move_to(cr,x+side*.38*k,y-k*.5);cairo_line_to(cr,x+side*.38*k,y-k*2.5);
		}
		line_ink(cr,edge_hi[0],edge_hi[1],edge_hi[2],.85);
		cairo_set_line_width(cr,.3*k);
		cairo_stroke(cr);
		const struct fleet_point housing[]={{x-k,y+k*.7},{x-k,y-k*.15},{x-k*.5,y-k*.75},
			{x+k*.5,y-k*.75},{x+k,y-k*.15},{x+k,y+k*.7}};
		polygon(cr,housing,FLEET_COUNT(housing));
		if(shell.machined) shell_ink(cr,shell_mix(shell.metal,shell.metal_ink,.45),1);
		else plate_ink(cr,tower[0],tower[1],tower[2]);
		cairo_fill(cr);
		lit_edges(cr,housing,FLEET_COUNT(housing),.26,1);
		cairo_move_to(cr,x-k*.5,y+k*.15);cairo_line_to(cr,x+k*.5,y+k*.15);
		line_ink(cr,edge_lo[0],edge_lo[1],edge_lo[2],1);
		cairo_set_line_width(cr,.22);
		cairo_stroke(cr);
	}
	for(unsigned i=0;i<art->mast_count;i++) {
		const struct fleet_mast *m=&art->masts[i];
		cairo_move_to(cr,m->x,m->y0);cairo_line_to(cr,m->x,m->y1);
		cairo_move_to(cr,m->x-m->cross,m->y1+.9);cairo_line_to(cr,m->x+m->cross,m->y1+.9);
		line_ink(cr,edge_hi[0],edge_hi[1],edge_hi[2],.8);
		cairo_set_line_width(cr,.3);
		cairo_stroke(cr);
		cairo_arc(cr,m->x,m->y1,.45,0,2*M_PI);
		line_ink(cr,edge_hi[0],edge_hi[1],edge_hi[2],1);
		cairo_fill(cr);
	}
	cairo_restore(cr);
}

void fleet_art_thrust(cairo_t *cr,const struct fleet_art *art,double thrust,int mothership) {
	if(thrust<=0) return;
	thrust=clamp01(thrust);
	double len=2+thrust*(mothership?8:10);
	// Engine light: the display signal on a dark map, the accent on a light one.
	const unsigned glow=shell.machined?shell.accent:shell.focus;
	for(unsigned i=0;i<art->nozzle_count;i++) {
		double x=art->nozzles[i].x,y=art->nozzles[i].y,hw=art->nozzles[i].half;
		cairo_pattern_t *g=cairo_pattern_create_linear(0,y,0,y+len);
		shell_stop(g,0,shell_mix(glow,SHELL_WHITE,.3),.8);
		shell_stop(g,.3,glow,.45);
		shell_stop(g,1,glow,0);
		cairo_move_to(cr,x-hw,y);cairo_line_to(cr,x+hw,y);cairo_line_to(cr,x+hw*.35,y+len*.6);
		cairo_line_to(cr,x,y+len);cairo_line_to(cr,x-hw*.35,y+len*.6);cairo_close_path(cr);
		cairo_set_source(cr,g);
		cairo_fill(cr);
		cairo_pattern_destroy(g);
		g=cairo_pattern_create_linear(0,y,0,y+len*.55);
		shell_stop(g,0,shell_mix(glow,SHELL_WHITE,.85),.95);
		shell_stop(g,1,shell_mix(glow,SHELL_WHITE,.85),0);
		cairo_move_to(cr,x-hw*.45,y);cairo_line_to(cr,x+hw*.45,y);cairo_line_to(cr,x,y+len*.55);cairo_close_path(cr);
		cairo_set_source(cr,g);
		cairo_fill(cr);
		cairo_pattern_destroy(g);
	}
}
