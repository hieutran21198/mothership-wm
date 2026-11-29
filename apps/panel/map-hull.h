#pragma once

// Plating for the approved fleet hulls (Ship hull preview, 2026-11-29):
// a chamfered armour band inside the outline, raised and recessed plates
// whose edges catch light from starboard-forward, seams, a static turret,
// a sensor mast and the engine nozzles. Data matches the preview exactly.

#include <cairo.h>
#include "map-fleet.h"

// Points [first, first+count) of the art's point table. raise: 1 raised,
// -1 recessed, 0 flat (no edge light).
struct fleet_plate { unsigned first,count; double r,g,b; int raise; };
// An open polyline; dash_on 0 is solid.
struct fleet_stroke { unsigned first,count; double r,g,b,width,dash_on,dash_off; };
struct fleet_turret { double x,y,radius; };
// Centre-line mast from y0 to y1 with a crossbar of half width cross.
struct fleet_mast { double x,y0,y1,cross; };
// Nozzle exit centre and half width.
struct fleet_nozzle { double x,y,half; };
struct fleet_art {
	const struct fleet_point *points;
	const struct fleet_plate *plates; unsigned plate_count;
	const struct fleet_stroke *strokes; unsigned stroke_count;
	const struct fleet_turret *turrets; unsigned turret_count;
	const struct fleet_mast *masts; unsigned mast_count;
	const struct fleet_nozzle *nozzles; unsigned nozzle_count;
	double bevel,reach;
};

// Paint the plating in hull units. The caller has transformed to the hull
// and clipped to its outline.
void fleet_art_paint(cairo_t *cr,const struct fleet_art *art,const struct fleet_point *outline,unsigned n);
// Steady thrust cones behind the nozzles, in hull units: length follows
// thrust (0..1); mothership cones are a little shorter. No flicker.
void fleet_art_thrust(cairo_t *cr,const struct fleet_art *art,double thrust,int mothership);
