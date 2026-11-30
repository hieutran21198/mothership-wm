#pragma once

#include <math.h>

struct fleet_point { double x,y; };

// Top-down contours from the approved Ship hull preview (2026-11-29):
// Mothership is the Sentinel command ship, Nodes are the Cutter. Both use the
// same units, with independent baseline multipliers for their Home hulls.
static const struct fleet_point fleet_mothership[]={
	{0,-18.6},{1.4,-17.6},{2.6,-13.4},{3.4,-12.6},{3.4,-4.4},{4.4,-3.4},{4.4,2.4},{5.6,2.4},
	{8.2,4.4},{8.2,11.4},{7.4,12.4},{7.7,16},{4.3,16},{4.6,12.4},{3.6,12.4},{3.6,13.6},
	{0,13.6},{-3.6,13.6},{-3.6,12.4},{-4.6,12.4},{-4.3,16},{-7.7,16},{-7.4,12.4},{-8.2,11.4},
	{-8.2,4.4},{-5.6,2.4},{-4.4,2.4},{-4.4,-3.4},{-3.4,-4.4},{-3.4,-12.6},{-2.6,-13.4},{-1.4,-17.6}
};
static const struct fleet_point fleet_node[]={
	{0,-13.8},{2.2,-12.2},{3.6,-8},{3.6,-4.4},{4.2,-3.8},{4.2,5.6},{3.2,7.4},{3.2,9},
	{1.9,9},{2.3,12.4},{0,12.4},{-2.3,12.4},{-1.9,9},{-3.2,9},{-3.2,7.4},{-4.2,5.6},
	{-4.2,-3.8},{-3.6,-4.4},{-3.6,-8},{-2.2,-12.2}
};
// The earlier Node silhouette stays as the Slash and Node switcher glyph.
static const struct fleet_point fleet_node_glyph[] = {
	{0,-12.6},{4.3,-7.8},{5,-2.6},{10.6,3.4},{10.6,7.2},{6,6.3},{3.5,3.8},
	{2.6,8.9},{1.8,9.8},{-1.8,9.8},{-2.6,8.9},{-3.5,3.8},{-6,6.3},
	{-10.6,7.2},{-10.6,3.4},{-5,-2.6},{-4.3,-7.8}
};
#define FLEET_COUNT(points) (sizeof(points)/sizeof(*(points)))
#define FLEET_NODE_HALF_HEIGHT 13.8
// Node stern (engine bell exit) in hull units.
#define FLEET_NODE_STERN 12.4
// Home hull size at 100%, relative to the original named ship scale.
// Mothership is drawn at 1.5 times the named hull scale (HUD language,
// docs/software-knowledges/system/center-map-ui.md#roaming-fleet).
#define FLEET_NAMED_SIZE 2.0
#define FLEET_MOTHERSHIP_SIZE (1.5*FLEET_NAMED_SIZE)
// Farthest Mothership contour vertex from its centre (18.6 hull units) at
// map size: the hull's reach at any heading, so its label and hit target
// hold still while the ship turns.
#define FLEET_MOTHERSHIP_REACH (18.6*FLEET_MOTHERSHIP_SIZE)
#define FLEET_FOCUS_SCALE 1.25
#define FLEET_SHIP_EDGE 1.10
#define FLEET_FOCUS_EDGE 1.15

// Far exit along a unit ray from the anchor, including the exact normal
// clearance around the painted contour. A padded segment is a strip and
// two round caps. Test both parallel sides and every vertex cap so the
// return point also clears concave trailing corners and oblique approaches.
static inline double fleet_route_exit(const struct fleet_point *p,unsigned n,
	double scale,double ux,double uy,double pad) {
	double far=0;
	for(unsigned i=0;i<n;++i) {
		double ax=p[i].x*scale,ay=p[i].y*scale;
		double bx=p[(i+1)%n].x*scale,by=p[(i+1)%n].y*scale;
		double cross=ax*uy-ay*ux, v=pad*pad-cross*cross;
		if(v>=0) far=fmax(far,ax*ux+ay*uy+sqrt(v));
		double dx=bx-ax,dy=by-ay,len=hypot(dx,dy);
		if(len<=0) continue;
		double nx=-dy/len,ny=dx/len,den=nx*ux+ny*uy;
		if(fabs(den)<1e-9) continue;
		for(int sign=-1;sign<=1;sign+=2) {
			double t=(nx*ax+ny*ay+sign*pad)/den;
			double on=((t*ux-ax)*dx+(t*uy-ay)*dy)/len;
			if(on>=0 && on<=len) far=fmax(far,t);
		}
	}
	return far;
}
