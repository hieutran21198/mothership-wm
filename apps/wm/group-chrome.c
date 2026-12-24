//go:build linux && cgo && wlroots

#include "../../internal/shellpaint/paint.h"
#include "group-chrome.h"
#include <cairo.h>
#include <drm_fourcc.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/types/wlr_scene.h>

enum { GRIP_LENGTH=28 };
struct group_chrome {
	struct wlr_scene_tree *tree;
	struct wlr_scene_buffer *grips[2];
	double scale;
	unsigned generation;
};
struct group_pixels { struct wlr_buffer buffer; cairo_surface_t *surface; };
static bool read_pixels(struct wlr_buffer *b,uint32_t flags,void **data,uint32_t *fmt,size_t *stride) {
	if(flags&WLR_BUFFER_DATA_PTR_ACCESS_WRITE)return false;
	struct group_pixels *p=wl_container_of(b,p,buffer);
	*data=cairo_image_surface_get_data(p->surface);
	*fmt=DRM_FORMAT_ARGB8888;
	*stride=cairo_image_surface_get_stride(p->surface);
	return true;
}
static void read_end(struct wlr_buffer *b) {(void)b;}
static void pixels_drop(struct wlr_buffer *b) {
	struct group_pixels *p=wl_container_of(b,p,buffer);
	cairo_surface_destroy(p->surface);free(p);
}
static const struct wlr_buffer_impl pixels_impl={
	.destroy=pixels_drop,.begin_data_ptr_access=read_pixels,.end_data_ptr_access=read_end,
};

static struct group_pixels *create_pixels(int width,int height) {
	struct group_pixels *p=calloc(1,sizeof(*p));
	if(!p)return NULL;
	p->surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,width,height);
	if(cairo_surface_status(p->surface)!=CAIRO_STATUS_SUCCESS) {
		cairo_surface_destroy(p->surface);free(p);return NULL;
	}
	return p;
}

static struct group_pixels *finish_pixels(struct group_pixels *p,cairo_t *cr,int width,int height) {
	bool ok=cairo_status(cr)==CAIRO_STATUS_SUCCESS;
	cairo_destroy(cr);
	if(!ok){cairo_surface_destroy(p->surface);free(p);return NULL;}
	cairo_surface_flush(p->surface);
	wlr_buffer_init(&p->buffer,&pixels_impl,width,height);
	return p;
}

static bool paint_grip(struct wlr_scene_buffer *grip,int width,int height,double scale,bool columns) {
	int pw=ceil(width*scale),ph=ceil(height*scale);
	struct group_pixels *p=create_pixels(pw,ph);
	if(!p)return false;
	cairo_t *cr=cairo_create(p->surface);
	cairo_scale(cr,(double)pw/width,(double)ph/height);
	for(int offset=-6;offset<=6;offset+=6) {
		double x=width*.5+(columns?0:offset),y=height*.5+(columns?offset:0);
		cairo_arc(cr,x,y,1.5,0,2*M_PI);
		shell_ink(cr,shell.machined?shell.focus_metal:shell.focus,1);
		cairo_fill_preserve(cr);
		shell_ink(cr,shell.well,.85);
		cairo_set_line_width(cr,1);
		cairo_stroke(cr);
	}
	if(!finish_pixels(p,cr,pw,ph))return false;
	wlr_scene_buffer_set_dest_size(grip,width,height);
	wlr_scene_buffer_set_buffer(grip,&p->buffer);
	wlr_buffer_drop(&p->buffer);
	return true;
}

// The rib under a grip owns the pointer; see flow_group_divider_at.
static bool no_input(struct wlr_scene_buffer *buffer,double *x,double *y) {
	(void)buffer;(void)x;(void)y;
	return false;
}

struct group_chrome *group_chrome_create(struct wlr_scene_tree *parent) {
	struct group_chrome *g=calloc(1,sizeof(*g));
	if(!g) return NULL;
	g->tree=wlr_scene_tree_create(parent);
	if(!g->tree) {free(g);return NULL;}
	for(int i=0;i<2;i++) {
		g->grips[i]=wlr_scene_buffer_create(g->tree,NULL);
		if(!g->grips[i]) {group_chrome_destroy(g);return NULL;}
		g->grips[i]->point_accepts_input=no_input;
	}
	wlr_scene_node_set_enabled(&g->tree->node,false);
	return g;
}

void group_chrome_destroy(struct group_chrome *g) {
	if(!g) return;
	wlr_scene_node_destroy(&g->tree->node);
	free(g);
}

struct wlr_scene_tree *group_chrome_tree(struct group_chrome *g) {return g?g->tree:NULL;}

void group_chrome_place_dividers(struct group_chrome *g,const struct rect tiles[FLOW_GROUP_MAX],
		int count,double scale) {
	if(!g) return;
	wlr_scene_node_set_enabled(&g->tree->node,count>=2);
	if(count<2) return;
	if((g->scale!=scale || g->generation!=shell_generation) &&
			paint_grip(g->grips[0],FLOW_GROUP_RIB,GRIP_LENGTH,scale,true) &&
			paint_grip(g->grips[1],GRIP_LENGTH,FLOW_GROUP_RIB,scale,false)) {
		g->scale=scale;
		g->generation=shell_generation;
	}
	// The column grip of a 2x2 group sits in the upper segment, clear of the row grip.
	const struct rect columns=flow_group_rib(tiles,count,GROUP_DIVIDER_COLUMNS);
	const int span=count==4?tiles[0].height:columns.height;
	wlr_scene_node_set_position(&g->grips[0]->node,columns.x,columns.y+(span-GRIP_LENGTH)/2);
	wlr_scene_node_set_enabled(&g->grips[1]->node,count>=3);
	if(count>=3) {
		const struct rect rows=flow_group_rib(tiles,count,GROUP_DIVIDER_ROWS);
		wlr_scene_node_set_position(&g->grips[1]->node,rows.x+(rows.width-GRIP_LENGTH)/2,rows.y);
	}
}
