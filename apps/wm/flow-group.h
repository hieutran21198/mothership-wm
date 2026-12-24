#ifndef MOTHERSHIP_FLOW_GROUP_H
#define MOTHERSHIP_FLOW_GROUP_H
#include "nested-layout.h"

enum { FLOW_GROUP_MAX=4, FLOW_GROUP_GAP=16, FLOW_GROUP_RIB=6, FLOW_GROUP_MIN_WIDTH=1024,
	FLOW_GROUP_MIN_HEIGHT=560,
	FLOW_GROUP_SPLIT_MIN=25, FLOW_GROUP_SPLIT_MAX=75 };

enum group_divider { GROUP_DIVIDER_NONE, GROUP_DIVIDER_COLUMNS, GROUP_DIVIDER_ROWS };

static inline void flow_group_tiles(struct rect r,int n,int sx,int sy,int gap,
		int min_w,int min_h,struct rect out[FLOW_GROUP_MAX]) {
	out[0]=r;
	if(n<2 || n>FLOW_GROUP_MAX) return;
	int gx=clamp_int(gap,0,r.width>2*min_w?r.width-2*min_w:0);
	int area_w=r.width-gx, limit_w=area_w/2<min_w?area_w/2:min_w;
	int left=clamp_int(area_w*sx/100,limit_w,area_w-limit_w);
	int right=area_w-left, rx=r.x+left+gx;
	int gy=clamp_int(gap,0,r.height>2*min_h?r.height-2*min_h:0);
	int area_h=r.height-gy, limit_h=area_h/2<min_h?area_h/2:min_h;
	int top=clamp_int(area_h*sy/100,limit_h,area_h-limit_h);
	int bot=area_h-top, by=r.y+top+gy;
	out[0]=(struct rect){r.x,r.y,left,n==4?top:r.height};
	out[1]=(struct rect){rx,r.y,right,n==2?r.height:top};
	if(n==3) out[2]=(struct rect){rx,by,right,bot};
	if(n==4) {
		out[2]=(struct rect){r.x,by,left,bot};
		out[3]=(struct rect){rx,by,right,bot};
	}
}

// The divider spans the adjacent tiles, even when their gap is zero.
static inline struct rect flow_group_divider(const struct rect tiles[FLOW_GROUP_MAX],
		int count,enum group_divider divider) {
	struct rect left=tiles[0], right=tiles[1];
	if(divider==GROUP_DIVIDER_COLUMNS) {
		int bottom=left.y+left.height;
		if(count==4) bottom=tiles[2].y+tiles[2].height;
		return (struct rect){left.x+left.width,left.y,right.x-left.x-left.width,bottom-left.y};
	}
	struct rect lower=tiles[count-1];
	int x=count==4?left.x:right.x;
	return (struct rect){x,right.y+right.height,right.x+right.width-x,lower.y-right.y-right.height};
}

// Split one group's metal among its members. Side-by-side members share a rib,
// so the frames overlap by its width; a lower member starts under the lower
// edge of the one above.
static inline void flow_group_frames(struct rect area,int n,int sx,int sy,int min_w,int min_h,
		struct rect out[FLOW_GROUP_MAX]) {
	if(n>=2) area.width+=FLOW_GROUP_RIB;
	flow_group_tiles(area,n,sx,sy,0,min_w,min_h,out);
	for(int i=1;i<n && n<=FLOW_GROUP_MAX;i++)
		if(out[i].x>area.x) out[i].x-=FLOW_GROUP_RIB;
}

// The metal between members that the pointer drags to change a split.
static inline struct rect flow_group_rib(const struct rect tiles[FLOW_GROUP_MAX],int count,
		enum group_divider divider) {
	struct rect r=flow_group_divider(tiles,count,divider);
	if(divider==GROUP_DIVIDER_COLUMNS) {
		r.x=tiles[1].x;
		r.width=FLOW_GROUP_RIB;
	} else {
		r.y=tiles[count-1].y;
		r.height=FLOW_GROUP_RIB;
	}
	return r;
}

static inline enum group_divider flow_group_divider_at(const struct rect tiles[FLOW_GROUP_MAX],
		int count,double x,double y) {
	for(int d=GROUP_DIVIDER_COLUMNS;d<=GROUP_DIVIDER_ROWS;d++) {
		if(count<(d==GROUP_DIVIDER_COLUMNS?2:3)) break;
		const struct rect r=flow_group_rib(tiles,count,(enum group_divider)d);
		if(x>=r.x && x<r.x+r.width && y>=r.y && y<r.y+r.height) return (enum group_divider)d;
	}
	return GROUP_DIVIDER_NONE;
}

static inline int flow_group_drag_split(int current,int first,int second,int delta) {
	if(!delta) return current;
	int total=first+second;
	int proposed=clamp_int(first+delta,0,total);
	return clamp_int((proposed*100+total/2)/total,FLOW_GROUP_SPLIT_MIN,FLOW_GROUP_SPLIT_MAX);
}
#endif
