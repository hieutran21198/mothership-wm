#ifndef MOTHERSHIP_MAP_TRAY_FRAME_H
#define MOTHERSHIP_MAP_TRAY_FRAME_H

#include <math.h>
#include "map-frame.h"

// Nonnegative values match the Fleet Settings choices.
enum map_tray_corner {
	MAP_TRAY_HIDDEN=-1, MAP_TRAY_TOP_RIGHT, MAP_TRAY_TOP_LEFT,
	MAP_TRAY_BOTTOM_RIGHT, MAP_TRAY_BOTTOM_LEFT,
};

enum {
	MAP_TRAY_HEIGHT=34, MAP_TRAY_DEPTH=40, MAP_TRAY_END=12,
	MAP_TRAY_MIN_WIDTH=142, MAP_TRAY_WIDTH=160, MAP_TRAY_TIP=6,
};

static inline bool map_tray_left(enum map_tray_corner corner) {return (corner&1)!=0;}
static inline bool map_tray_bottom(enum map_tray_corner corner) {return (corner&2)!=0;}

static inline int map_tray_width(struct map_frame_box frame) {
	int width=(int)(frame.width*.52);
	if(width<MAP_TRAY_MIN_WIDTH || frame.height<180) return 0;
	return width<MAP_TRAY_WIDTH?width:MAP_TRAY_WIDTH;
}

static inline double map_tray_shoulder(struct map_frame_box frame) {
	return frame.width-MAP_TRAY_END-map_tray_width(frame)-6.5*1.414213562373095;
}

static inline struct map_frame_box map_tray_box(struct map_frame_box frame,enum map_tray_corner corner) {
	int width=corner==MAP_TRAY_HIDDEN?0:map_tray_width(frame);
	double x=frame.x+(map_tray_left(corner)?MAP_TRAY_END:frame.width-MAP_TRAY_END-width);
	double y=frame.y+(map_tray_bottom(corner)?floor(frame.height)-MAP_TRAY_HEIGHT:0);
	return (struct map_frame_box){x,y,width,width?MAP_TRAY_HEIGHT:0};
}

#endif
