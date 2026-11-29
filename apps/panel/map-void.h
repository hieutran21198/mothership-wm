#ifndef MOTHERSHIP_MAP_VOID_H
#define MOTHERSHIP_MAP_VOID_H

#include <stdbool.h>
#include <cairo.h>

enum {
	MAP_VOID_RADIUS_X=34, MAP_VOID_RADIUS_Y=25,
	MAP_VOID_HALF_WIDTH=67, MAP_VOID_HALF_HEIGHT=48,
};

void map_void_paint(cairo_t *cr,double orbit,bool bright,bool warning);

#endif
