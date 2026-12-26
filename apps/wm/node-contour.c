//go:build linux && cgo && wlroots

#include "../../internal/shellpaint/paint.h"
#include "node-contour.h"
#include "node-motion.h"
#include <cairo.h>
#include <drm_fourcc.h>
#include <math.h>
#include <stdlib.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/types/wlr_scene.h>

// Room for the cut and both lines; edge strips run between the corner tiles.
enum { TILE=16 };
struct contour_pixels { struct wlr_buffer buffer; cairo_surface_t *surface; };
static bool read_pixels(struct wlr_buffer *b,uint32_t flags,void **data,uint32_t *format,size_t *stride) {
	if(flags&WLR_BUFFER_DATA_PTR_ACCESS_WRITE) return false;
	struct contour_pixels *p=wl_container_of(b,p,buffer);
	*data=cairo_image_surface_get_data(p->surface);
	*format=DRM_FORMAT_ARGB8888;
	*stride=cairo_image_surface_get_stride(p->surface);
	return true;
}
static void read_end(struct wlr_buffer *b) {(void)b;}
static void pixels_drop(struct wlr_buffer *b) {
	struct contour_pixels *p=wl_container_of(b,p,buffer);
	cairo_surface_destroy(p->surface);
	free(p);
}
static const struct wlr_buffer_impl pixels_impl={
	.destroy=pixels_drop,.begin_data_ptr_access=read_pixels,.end_data_ptr_access=read_end,
};

// One line of the outline at the top-left, inset from the aperture's edge.
static void line(cairo_t *cr,double inset,double cut,double width,unsigned rgb,double alpha) {
	const double far=TILE*2;
	cairo_move_to(cr,inset,far);
	cairo_line_to(cr,inset,inset+cut);
	cairo_line_to(cr,inset+cut,inset);
	cairo_line_to(cr,far,inset);
	shell_ink(cr,rgb,alpha);
	cairo_set_line_width(cr,width);
	cairo_stroke(cr);
}

// dx and dy move the origin past the cut, for the straight strips.
static struct contour_pixels *paint(int width,int height,double scale,double dx,double dy) {
	const int w=(int)ceil(width*scale),h=(int)ceil(height*scale);
	struct contour_pixels *p=calloc(1,sizeof(*p));
	if(!p) return NULL;
	p->surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w,h);
	cairo_t *cr=cairo_create(p->surface);
	cairo_scale(cr,(double)w/width,(double)h/height);
	cairo_translate(cr,-dx,-dy);
	line(cr,.75,NODE_CUT,1.5,shell.focus,.9);
	// Parallel to the outer cut: a 45 degree offset shortens it by 2 - sqrt(2).
	line(cr,5.5,NODE_CUT-(5.5-.75)*(2-sqrt(2)),1,shell.member_edge,.5);
	const bool ok=cairo_status(cr)==CAIRO_STATUS_SUCCESS;
	cairo_destroy(cr);
	if(!ok) {
		cairo_surface_destroy(p->surface);
		free(p);
		return NULL;
	}
	cairo_surface_flush(p->surface);
	wlr_buffer_init(&p->buffer,&pixels_impl,w,h);
	return p;
}

static bool no_input(struct wlr_scene_buffer *buffer,double *x,double *y) {
	(void)buffer;(void)x;(void)y;
	return false;
}

bool node_contour_init(struct node_contour *c,struct wlr_scene_tree *parent) {
	c->tree=wlr_scene_tree_create(parent);
	if(!c->tree) return false;
	// Top left, top right, bottom left, bottom right; then top, bottom, left, right.
	const enum wl_output_transform corner[4]={WL_OUTPUT_TRANSFORM_NORMAL,WL_OUTPUT_TRANSFORM_FLIPPED,
		WL_OUTPUT_TRANSFORM_FLIPPED_180,WL_OUTPUT_TRANSFORM_180};
	const enum wl_output_transform edge[4]={WL_OUTPUT_TRANSFORM_NORMAL,WL_OUTPUT_TRANSFORM_FLIPPED_180,
		WL_OUTPUT_TRANSFORM_NORMAL,WL_OUTPUT_TRANSFORM_FLIPPED};
	for(int i=0;i<4;i++) {
		c->corners[i]=wlr_scene_buffer_create(c->tree,NULL);
		c->edges[i]=wlr_scene_buffer_create(c->tree,NULL);
		if(!c->corners[i] || !c->edges[i]) return false;
		wlr_scene_buffer_set_transform(c->corners[i],corner[i]);
		wlr_scene_buffer_set_transform(c->edges[i],edge[i]);
		c->corners[i]->point_accepts_input=c->edges[i]->point_accepts_input=no_input;
	}
	wlr_scene_node_set_enabled(&c->tree->node,false);
	return true;
}

static bool prepare(struct node_contour *c,double scale) {
	if(c->scale==scale && c->generation==shell_generation) return true;
	struct contour_pixels *corner=paint(TILE,TILE,scale,0,0),
		*across=paint(1,TILE,scale,TILE,0),*down=paint(TILE,1,scale,0,TILE);
	const bool ok=corner && across && down;
	for(int i=0;ok && i<4;i++) {
		wlr_scene_buffer_set_buffer(c->corners[i],&corner->buffer);
		wlr_scene_buffer_set_buffer(c->edges[i],i<2?&across->buffer:&down->buffer);
	}
	if(corner) wlr_buffer_drop(&corner->buffer);
	if(across) wlr_buffer_drop(&across->buffer);
	if(down) wlr_buffer_drop(&down->buffer);
	if(!ok) return false;
	c->scale=scale;
	c->generation=shell_generation;
	return true;
}

void node_contour_draw(struct node_contour *c,struct strip_box b,double alpha,double scale) {
	if(!c->tree) return;
	const int x=(int)round(b.x),y=(int)round(b.y);
	const int w=(int)round(b.x+b.width)-x,h=(int)round(b.y+b.height)-y;
	const bool shown=alpha>0 && w>2*TILE && h>2*TILE && prepare(c,scale);
	wlr_scene_node_set_enabled(&c->tree->node,shown);
	if(!shown) return;
	wlr_scene_node_set_position(&c->tree->node,x,y);
	for(int i=0;i<4;i++) {
		wlr_scene_node_set_position(&c->corners[i]->node,i&1?w-TILE:0,i&2?h-TILE:0);
		wlr_scene_buffer_set_dest_size(c->corners[i],TILE,TILE);
		wlr_scene_buffer_set_opacity(c->corners[i],(float)alpha);
		wlr_scene_buffer_set_opacity(c->edges[i],(float)alpha);
	}
	for(int i=0;i<2;i++) {
		wlr_scene_node_set_position(&c->edges[i]->node,TILE,i?h-TILE:0);
		wlr_scene_buffer_set_dest_size(c->edges[i],w-2*TILE,TILE);
		wlr_scene_node_set_position(&c->edges[2+i]->node,i?w-TILE:0,TILE);
		wlr_scene_buffer_set_dest_size(c->edges[2+i],TILE,h-2*TILE);
	}
}
