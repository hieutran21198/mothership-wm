//go:build linux && cgo && wlroots

#include "stage-scale.h"
#include "surface-sync.h"
#include "owned-preview.h"

#include <math.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/util/transform.h>

static struct wlr_fbox owned_source_crop(struct wlr_scene_buffer *src,
		struct wlr_surface *surface,struct wlr_buffer *owned) {
	struct wlr_fbox full;
	wlr_surface_get_buffer_source_box(surface,&full);
	struct wlr_fbox crop=src->src_box;
	if(wlr_fbox_empty(&crop) || wlr_fbox_empty(&full)) return (struct wlr_fbox){0};
	crop=(struct wlr_fbox){(crop.x-full.x)/full.width,(crop.y-full.y)/full.height,
		crop.width/full.width,crop.height/full.height};
	wlr_fbox_transform(&crop,&crop,src->transform,1,1);
	return (struct wlr_fbox){crop.x*owned->width,crop.y*owned->height,
		crop.width*owned->width,crop.height*owned->height};
}

static void retain_layer(struct wlr_scene_buffer *src,int x,int y,void *data) {
	struct stage_scale *scale=data;
	if(scale->failed) return;
	struct wlr_scene_surface *surface=wlr_scene_surface_try_from_buffer(src);
	bool explicit=surface && surface_has_explicit_sync(surface->surface);
	// Borrow only compositor-owned copies of explicit-sync app pixels.
	// That copy holds the app's subsurfaces too; popups stay out of the sprite.
	if(explicit && surface->surface!=scale->owned_surface)return;
	if(explicit && !scale->copy.buffer) {scale->failed=true;return;}
	struct wlr_buffer *buffer=src->buffer;
	if(!buffer && surface && surface->surface->buffer) buffer=&surface->surface->buffer->base;
	if(!buffer) return;
	if(scale->count==STAGE_SCALE_LAYERS) {scale->failed=true;return;}
	struct wlr_scene_buffer *sprite=wlr_scene_buffer_create(scale->tree,explicit?NULL:buffer);
	if(!sprite) {scale->failed=true;return;}
	int w=src->dst_width,h=src->dst_height;
	if(w<=0 || h<=0) {
		w=buffer->width;h=buffer->height;
		if(src->transform%2) {int t=w;w=h;h=t;}
	}
	scale->has_surface|=surface!=NULL;
	int i=scale->count++;
	scale->layers[i].buffer=sprite;
	scale->layers[i].box=(struct wlr_box){x-scale->full.x,y-scale->full.y,w,h};
	struct wlr_fbox source=src->src_box;
	if(explicit) {
		owned_preview_bind(&scale->copy,sprite);
		buffer=scale->copy.buffer;
		source=owned_source_crop(src,surface->surface,buffer);
	} else {
		wlr_scene_buffer_set_transform(sprite,src->transform);
	}
	wlr_scene_buffer_set_source_box(sprite,&source);
	scale->layers[i].source=wlr_fbox_empty(&source)?
		(struct wlr_fbox){0,0,buffer->width,buffer->height}:source;
	wlr_scene_buffer_set_opacity(sprite,src->opacity);
	wlr_scene_buffer_set_filter_mode(sprite,src->filter_mode);
	wlr_scene_buffer_set_color_encoding(sprite,src->color_encoding);
	wlr_scene_buffer_set_color_range(sprite,src->color_range);
}

bool stage_scale_capture(struct stage_scale *scale,struct wlr_scene_tree *parent,
		struct wlr_scene_tree *source,struct wlr_box full,
		struct wlr_surface *surface,struct wlr_output *output,struct wl_event_loop *loop) {
	stage_scale_clear(scale);
	if(full.width<=0 || full.height<=0) return false;
	// The sprite stands in for the window at full size, where the small tray
	// preview would flash blurred.
	if(surface_has_explicit_sync(surface) && !owned_preview_full(&scale->copy,output,surface,loop)) {
		owned_preview_clear(&scale->copy);
		return false;
	}
	scale->full=full;
	scale->owned_surface=surface;
	scale->tree=wlr_scene_tree_create(parent);
	if(!scale->tree) {stage_scale_clear(scale);return false;}
	wlr_scene_node_set_enabled(&scale->tree->node,false);
	wlr_scene_node_for_each_buffer(&source->node,retain_layer,scale);
	scale->owned_surface=NULL;
	if(scale->failed || !scale->has_surface) {stage_scale_clear(scale);return false;}
	return true;
}

static int blend(int from,int to,double t) {
	return from+(int)round((to-from)*t);
}

void stage_scale_draw_box(struct stage_scale *scale,struct wlr_box box) {
	struct wlr_box f=scale->full;
	int w=box.width,h=box.height;
	for(int i=0;i<scale->count;i++) {
		const struct wlr_box b=scale->layers[i].box;
		struct wlr_scene_buffer *sprite=scale->layers[i].buffer;
		int left=(int)round(b.x*(double)w/f.width),top=(int)round(b.y*(double)h/f.height);
		int right=(int)round((b.x+b.width)*(double)w/f.width);
		int bottom=(int)round((b.y+b.height)*(double)h/f.height);
		wlr_scene_node_set_enabled(&sprite->node,right>left && bottom>top);
		if(right<=left || bottom<=top) continue;
		wlr_scene_buffer_set_dest_size(sprite,right-left,bottom-top);
		wlr_scene_node_set_position(&sprite->node,left,top);
	}
	wlr_scene_node_set_position(&scale->tree->node,box.x,box.y);
	wlr_scene_node_set_enabled(&scale->tree->node,true);
}

void stage_scale_draw(struct stage_scale *scale,struct wlr_box thumbnail,double amount) {
	struct wlr_box f=scale->full;
	stage_scale_draw_box(scale,(struct wlr_box){
		blend(thumbnail.x,f.x,amount),blend(thumbnail.y,f.y,amount),
		blend(thumbnail.width,f.width,amount),blend(thumbnail.height,f.height,amount),
	});
}

// Paint the retained layers at their captured scale. Crop in destination
// coordinates, then map the crop back through the original buffer transform.
void stage_scale_draw_clip(struct stage_scale *scale,const struct wlr_box *clip) {
	for(int i=0;i<scale->count;i++) {
		const __typeof__(scale->layers[0]) *layer=&scale->layers[i];
		struct wlr_scene_buffer *sprite=layer->buffer;
		const struct wlr_box box=layer->box;
		struct wlr_box visible;
		bool show=wlr_box_intersection(&visible,&box,clip);
		wlr_scene_node_set_enabled(&sprite->node,show);
		if(!show) continue;
		struct wlr_fbox crop={(double)(visible.x-box.x)/box.width,
			(double)(visible.y-box.y)/box.height,
			(double)visible.width/box.width,(double)visible.height/box.height};
		wlr_fbox_transform(&crop,&crop,wlr_output_transform_invert(sprite->transform),1,1);
		const struct wlr_fbox source=layer->source;
		crop=(struct wlr_fbox){source.x+source.width*crop.x,source.y+source.height*crop.y,
			source.width*crop.width,source.height*crop.height};
		wlr_scene_buffer_set_source_box(sprite,&crop);
		wlr_scene_buffer_set_dest_size(sprite,visible.width,visible.height);
		wlr_scene_node_set_position(&sprite->node,visible.x,visible.y);
	}
	wlr_scene_node_set_position(&scale->tree->node,scale->full.x,scale->full.y);
	wlr_scene_node_set_enabled(&scale->tree->node,true);
}

void stage_scale_clear(struct stage_scale *scale) {
	if(scale->tree) wlr_scene_node_destroy(&scale->tree->node);
	owned_preview_clear(&scale->copy);
	*scale=(struct stage_scale){0};
}
