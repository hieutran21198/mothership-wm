#include "../flow-group.h"
#include <assert.h>

int main(void) {
	struct rect r={12,12,1576,795};
	struct rect tiles[FLOW_GROUP_MAX];
	flow_group_tiles(r,2,60,50,FLOW_GROUP_GAP,220,140,tiles);
	assert(tiles[0].width==936 && tiles[0].height==795);
	assert(tiles[1].x-tiles[0].x-tiles[0].width==16);
	assert(tiles[1].x+tiles[1].width==r.x+r.width);
	struct rect columns=flow_group_divider(tiles,2,GROUP_DIVIDER_COLUMNS);
	assert(columns.x==948 && columns.y==12 && columns.width==16 && columns.height==795);
	assert(flow_group_drag_split(60,tiles[0].width,tiles[1].width,78)==65);
	flow_group_tiles(r,3,60,55,FLOW_GROUP_GAP,220,140,tiles);
	assert(tiles[0].height==r.height);
	assert(tiles[1].x==tiles[2].x && tiles[1].width==tiles[2].width);
	assert(tiles[2].y-tiles[1].y-tiles[1].height==16);
	struct rect rows=flow_group_divider(tiles,3,GROUP_DIVIDER_ROWS);
	assert(rows.x==tiles[1].x && rows.width==tiles[1].width && rows.height==16);
	assert(rows.y==tiles[1].y+tiles[1].height);
	flow_group_tiles(r,4,50,50,FLOW_GROUP_GAP,220,140,tiles);
	assert(tiles[2].x==tiles[0].x && tiles[3].x==tiles[1].x);
	assert(tiles[2].y==tiles[0].y+tiles[0].height+16);
	assert(tiles[3].y+tiles[3].height==r.y+r.height);
	columns=flow_group_divider(tiles,4,GROUP_DIVIDER_COLUMNS);
	rows=flow_group_divider(tiles,4,GROUP_DIVIDER_ROWS);
	assert(columns.width==16 && columns.height==r.height);
	assert(rows.height==16 && rows.x==r.x && rows.width==r.width);
	flow_group_tiles((struct rect){0,0,460,300},4,75,25,72,220,140,tiles);
	assert(tiles[0].width>=220 && tiles[1].width>=220);
	assert(tiles[0].height>=140 && tiles[3].height>=140);
	assert(flow_group_drag_split(75,tiles[0].width,tiles[1].width,0)==75);
	assert(flow_group_drag_split(50,tiles[0].width,tiles[1].width,1000)==75);
	assert(flow_group_drag_split(50,tiles[0].height,tiles[2].height,-1000)==25);
	flow_group_tiles(r,5,50,50,0,220,140,tiles);
	assert(tiles[0].width==r.width && tiles[0].height==r.height);
	return 0;
}
