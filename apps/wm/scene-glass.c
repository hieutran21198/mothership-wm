//go:build linux && cgo && wlroots

#include "scene-glass.h"
#include "../../internal/shellpaint/paint.h"
#include <drm_fourcc.h>
#include <math.h>
#include <stdlib.h>
#include <wlr/render/allocator.h>
#include <wlr/render/gles2.h>
#include <wlr/render/drm_syncobj.h>
#include <wlr/render/pass.h>
#include <wlr/render/swapchain.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_linux_drm_syncobj_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/log.h>

enum { MAX_DRAWS=128, MAX_WIDTH=304, MAX_HEIGHT=192, HALO=8, TAP_RADIUS=6, CORNER=9 };
struct scene_glass {
	struct wlr_output *output;
	struct wlr_scene_tree *layer;
	struct wlr_buffer *source, *middle;
	struct wlr_texture *source_texture,*middle_texture;
	struct wlr_swapchain *outputs;
	struct wlr_drm_syncobj_timeline *capture_done;
	pixman_region32_t tiles,mask,horizontal,capture;
	uint64_t geometry,signature,capture_point;
	int width,height;
	uint32_t format;
	unsigned opacity;
	bool visible,broken;
};

struct draw {
	struct wlr_box dst;
	struct wlr_scene_rect *rect;
	struct wlr_scene_buffer *buffer;
	struct wlr_texture *texture;
	const uint32_t *pixel;
	struct wlr_linux_drm_syncobj_surface_v1_state *sync;
	bool own_texture;
};
struct draw_list {
	struct draw entries[MAX_DRAWS];
	struct wlr_box source;
	const pixman_region32_t *clip;
	int width,height,n;
	uint64_t signature;
	bool failed,explicit;
};

static bool no_input(struct wlr_scene_buffer *buffer,double *x,double *y) {
	(void)buffer;(void)x;(void)y;return false;
}

struct scene_glass *scene_glass_create(struct wlr_output *output,struct wlr_scene_tree *shell) {
	struct wlr_renderer *renderer=output->renderer;
	if(!renderer || !wlr_renderer_is_gles2(renderer)) return NULL;
	struct scene_glass *f=calloc(1,sizeof(*f));
	if(!f) return NULL;
	f->output=output;
	f->layer=wlr_scene_tree_create(shell->node.parent);
	if(!f->layer) {free(f);return NULL;}
	pixman_region32_init(&f->tiles);
	pixman_region32_init(&f->mask);
	pixman_region32_init(&f->horizontal);
	pixman_region32_init(&f->capture);
	wlr_scene_node_place_below(&f->layer->node,&shell->node);
	wlr_scene_node_set_enabled(&f->layer->node,false);
	return f;
}

static void hide(struct scene_glass *f) {
	f->visible=false;
	wlr_scene_node_set_enabled(&f->layer->node,false);
	struct wlr_scene_node *node;
	wl_list_for_each(node,&f->layer->children,link)
		wlr_scene_buffer_set_buffer(wlr_scene_buffer_from_node(node),NULL);
}

static void release_targets(struct scene_glass *f) {
	hide(f);
	if(f->source_texture) wlr_texture_destroy(f->source_texture);
	if(f->middle_texture) wlr_texture_destroy(f->middle_texture);
	if(f->source) wlr_buffer_drop(f->source);
	if(f->middle) wlr_buffer_drop(f->middle);
	if(f->outputs) wlr_swapchain_destroy(f->outputs);
	f->source_texture=NULL;f->middle_texture=NULL;f->source=NULL;f->middle=NULL;f->outputs=NULL;
}

void scene_glass_destroy(struct scene_glass *f) {
	if(!f) return;
	release_targets(f);
	wlr_drm_syncobj_timeline_unref(f->capture_done);
	wlr_scene_node_destroy(&f->layer->node);
	pixman_region32_fini(&f->tiles);
	pixman_region32_fini(&f->mask);
	pixman_region32_fini(&f->horizontal);
	pixman_region32_fini(&f->capture);
	free(f);
}

static bool prepare(struct scene_glass *f,int w,int h,const struct wlr_drm_format *format) {
	if(f->width==w && f->height==h && f->format==format->format && f->outputs) return true;
	release_targets(f);
	f->width=w;f->height=h;f->format=format->format;
	struct wlr_allocator *a=f->output->allocator;
	struct wlr_renderer *r=f->output->renderer;
	f->source=wlr_allocator_create_buffer(a,w+2*HALO,h+2*HALO,format);
	f->middle=wlr_allocator_create_buffer(a,w,h+2*HALO,format);
	if(f->source) f->source_texture=wlr_texture_from_buffer(r,f->source);
	if(f->middle) f->middle_texture=wlr_texture_from_buffer(r,f->middle);
	if(f->source_texture && f->middle_texture) {
		struct wlr_drm_format alpha=*format;
		alpha.format=DRM_FORMAT_ARGB8888;
		f->outputs=wlr_swapchain_create(a,w,h,&alpha);
	}
	if(f->outputs) return true;
	release_targets(f);
	return false;
}

static void hash(struct draw_list *list,const void *data,size_t n) {
	const unsigned char *p=data;
	for(size_t i=0;i<n;i++) list->signature=(list->signature^p[i])*UINT64_C(1099511628211);
}
#define HASH(list, obj) hash(list,&(obj),sizeof(obj))

static void collect(struct draw_list *list,struct wlr_scene_node *node,int x,int y) {
	if(!node->enabled || list->failed) return;
	x+=node->x;y+=node->y;
	if(node->type==WLR_SCENE_NODE_TREE) {
		struct wlr_scene_node *child;
		wl_list_for_each(child,&wlr_scene_tree_from_node(node)->children,link) collect(list,child,x,y);
		return;
	}
	struct draw draw={0};
	int w,h;
	if(node->type==WLR_SCENE_NODE_RECT) {
		draw.rect=wlr_scene_rect_from_node(node);
		w=draw.rect->width;h=draw.rect->height;
		if(draw.rect->color[3]<=0) return;
	} else {
		draw.buffer=wlr_scene_buffer_from_node(node);
		struct wlr_scene_buffer *b=draw.buffer;
		draw.texture=b->WLR_PRIVATE.texture;
		if(b->WLR_PRIVATE.is_single_pixel_buffer) draw.pixel=b->WLR_PRIVATE.single_pixel_buffer_color;
		if((!b->buffer && !draw.texture && !draw.pixel) || b->opacity<=0) return;
		w=b->dst_width;
		h=b->dst_height;
		if(w<1 || h<1) {
			w=b->WLR_PRIVATE.buffer_width; h=b->WLR_PRIVATE.buffer_height;
			if(b->transform&1) {int swap=w;w=h;h=swap;}
		}
	}
	struct wlr_box overlap,box={x,y,w,h};
	if(w<1 || h<1 || !wlr_box_intersection(&overlap,&box,&list->source)) return;
	double sx=(double)list->width/list->source.width,sy=(double)list->height/list->source.height;
	draw.dst.x=lround((x-list->source.x)*sx);
	draw.dst.y=lround((y-list->source.y)*sy);
	draw.dst.width=lround((x+w-list->source.x)*sx)-draw.dst.x;
	draw.dst.height=lround((y+h-list->source.y)*sy)-draw.dst.y;
	if(draw.dst.width<1 || draw.dst.height<1) return;
	pixman_box32_t dst={draw.dst.x,draw.dst.y,draw.dst.x+draw.dst.width,draw.dst.y+draw.dst.height};
	if(pixman_region32_contains_rectangle(list->clip,&dst)==PIXMAN_REGION_OUT) return;
	if(list->n==MAX_DRAWS) {list->failed=true;return;}
	HASH(list,node);
	HASH(list,draw.dst);
	if(draw.rect) HASH(list,draw.rect->color);
	else {
		struct wlr_scene_buffer *b=draw.buffer;
		HASH(list,b->buffer);HASH(list,b->opacity);HASH(list,b->transform);HASH(list,b->src_box);
		HASH(list,b->filter_mode);HASH(list,b->transfer_function);
		HASH(list,b->color_encoding);HASH(list,b->color_range);
		if(draw.pixel) hash(list,draw.pixel,4*sizeof(*draw.pixel));
		struct wlr_scene_surface *s=wlr_scene_surface_try_from_buffer(b);
		if(s) {
			struct wlr_surface *surface=s->surface;
			HASH(list,surface->current.seq);
			draw.texture=wlr_surface_get_texture(surface);
			struct wlr_linux_drm_syncobj_surface_v1_state *sync=
				wlr_linux_drm_syncobj_v1_get_surface_state(surface);
			if(sync && sync->acquire_timeline) {
				// wlroots 0.20.2 returns success even without a release merger.
				// Verify that this draw refers to the same committed buffer.
				if(!draw.texture || !surface->buffer || b->buffer!=&surface->buffer->base ||
						!sync->WLR_PRIVATE.release_merger) {list->failed=true;return;}
				draw.sync=sync;
				list->explicit=true;
				HASH(list,sync->acquire_timeline);HASH(list,sync->acquire_point);
			}
		} else if((b->buffer && wlr_client_buffer_get(b->buffer)) || b->WLR_PRIVATE.wait_timeline) {
			// A client buffer without its scene surface does not expose a
			// commit release merger here. Never borrow an untracked texture.
			list->failed=true;
			return;
		}
		HASH(list,draw.texture);
	}
	list->entries[list->n++]=draw;
}

static bool render_source(struct scene_glass *f,struct draw_list *list,struct wl_event_loop *loop) {
	struct wlr_renderer *r=f->output->renderer;
	struct wlr_buffer *target=f->source;
	struct wlr_buffer_pass_options options={0};
	const pixman_region32_t *clip=list->clip;
	bool ok=false;
	if(list->explicit) {
		if(!loop || !r->features.timeline || f->capture_point==UINT64_MAX) return false;
		if(!f->capture_done) {
			int fd=wlr_renderer_get_drm_fd(r);
			if(fd<0 || !(f->capture_done=wlr_drm_syncobj_timeline_create(fd))) return false;
		}
		options.signal_timeline=f->capture_done;
		options.signal_point=++f->capture_point;
	}
	for(int i=0;i<list->n;i++) {
		struct draw *d=&list->entries[i];
		if(!d->buffer || d->texture || d->pixel) continue;
		// Other scene-owned nodes (like window chrome) have compositor buffers.
		d->texture=wlr_texture_from_buffer(r,d->buffer->buffer);
		if(!d->texture) goto done;
		d->own_texture=true;
	}
	struct wlr_render_pass *pass=wlr_renderer_begin_buffer_pass(r,target,list->explicit?&options:NULL);
	if(!pass) goto done;
	// A partial registration is possible on allocation failure. Submit the
	// empty pass to complete any points already registered, without sampling.
	if(list->explicit) {
		for(int i=0;i<list->n;i++) {
			struct wlr_linux_drm_syncobj_surface_v1_state *sync=list->entries[i].sync;
			if(!sync) continue;
			bool duplicate=false;
			for(int j=0;j<i;j++) if(list->entries[j].sync==sync) {duplicate=true;break;}
			if(!duplicate && !wlr_linux_drm_syncobj_v1_state_add_release_point(sync,
					f->capture_done,options.signal_point,loop)) goto submit;
		}
	}
	wlr_render_pass_add_rect(pass,&(struct wlr_render_rect_options){
		.box={0,0,target->width,target->height},.color=SHELL_RGBA_F(shell.glass,1),
		.clip=clip,.blend_mode=WLR_RENDER_BLEND_MODE_NONE,
	});
	for(int i=0;i<list->n;i++) {
		struct draw *d=&list->entries[i];
		if(d->rect) {
			const float *c=d->rect->color;
			wlr_render_pass_add_rect(pass,&(struct wlr_render_rect_options){
				.box=d->dst,.clip=clip,.color={c[0],c[1],c[2],c[3]},
			});
		} else if(d->pixel) {
			const uint32_t *c=d->pixel;
			const double k=d->buffer->opacity/UINT32_MAX;
			wlr_render_pass_add_rect(pass,&(struct wlr_render_rect_options){
				.box=d->dst,.clip=clip,.color={c[0]*k,c[1]*k,c[2]*k,c[3]*k},
			});
		} else {
			struct wlr_scene_buffer *b=d->buffer;
			wlr_render_pass_add_texture(pass,&(struct wlr_render_texture_options){
				.texture=d->texture,.dst_box=d->dst,.src_box=b->src_box,.clip=clip,.alpha=&b->opacity,
				.transform=b->transform,.filter_mode=b->filter_mode,
				.transfer_function=b->transfer_function,.color_encoding=b->color_encoding,.color_range=b->color_range,
				.wait_timeline=d->sync?d->sync->acquire_timeline:NULL,
				.wait_point=d->sync?d->sync->acquire_point:0,
			});
		}
	}
	ok=true;
submit:
	if(!wlr_render_pass_submit(pass)) {
		// A fence export/import failure may follow an already issued GPU read.
		// Never signal or advance this timeline. Leave release unsignalled.
		if(list->explicit) {
			f->broken=true;
			wlr_log(WLR_ERROR,"Scene glass source fence submission failed; disabled for this slot");
		}
		ok=false;
	}
done:
	for(int i=0;i<list->n;i++)
		if(list->entries[i].own_texture) wlr_texture_destroy(list->entries[i].texture);
	return ok;
}

static bool blur(struct wlr_renderer *r,struct wlr_buffer *target,struct wlr_texture *src,
		bool vertical,const pixman_region32_t *clip) {
	struct wlr_render_pass *pass=wlr_renderer_begin_buffer_pass(r,target,NULL);
	if(!pass) return false;
	if(vertical) wlr_render_pass_add_rect(pass,&(struct wlr_render_rect_options){
		.box={0,0,target->width,target->height},.color={0,0,0,0},.blend_mode=WLR_RENDER_BLEND_MODE_NONE,
	});
	// Gaussian with sigma 2.8, truncated at six source texels. Each
	// fractional sample combines two adjacent texels by linear filtering.
	// Seven draws cover all thirteen texels, without the old two-texel gaps.
	static const double positions[]={0,-1.452313745,1.452313745,
		-3.390210240,3.390210240,-5.331472959,5.331472959};
	static const float weights[]={1.f,1.713053025f,1.713053025f,
		.923727139f,.923727139f,.303701696f,.303701696f};
	float total=0;
	for(size_t i=0;i<sizeof(positions)/sizeof(positions[0]);i++) {
		double sample=HALO+positions[i];
		total+=weights[i];
		const float alpha=weights[i]/total;
		wlr_render_pass_add_texture(pass,&(struct wlr_render_texture_options){
			.texture=src,.src_box={vertical?0:sample,vertical?sample:0,target->width,target->height},
			.dst_box={0,0,target->width,target->height},.clip=clip,.alpha=&alpha,
			.filter_mode=WLR_SCALE_FILTER_BILINEAR,
			.blend_mode=i?WLR_RENDER_BLEND_MODE_PREMULTIPLIED:WLR_RENDER_BLEND_MODE_NONE,
		});
	}
	return wlr_render_pass_submit(pass);
}

static void update_mask(struct scene_glass *f,struct wlr_box view,int w,int h,double scale,
		const struct wlr_box *holes,size_t count_holes) {
	// Cut out client areas in scene coordinates, where the edges are exact.
	pixman_region32_t *tiles=&f->tiles;
	pixman_region32_clear(tiles);
	pixman_region32_union_rect(tiles,tiles,0,0,view.width,view.height);
	for(size_t i=0;i<count_holes;i++) {
		struct wlr_box box;
		if(!wlr_box_intersection(&box,&view,&holes[i]))continue;
		pixman_region32_t hole;
		pixman_region32_init_rect(&hole,box.x-view.x,box.y-view.y,box.width,box.height);
		pixman_region32_subtract(tiles,tiles,&hole);
		pixman_region32_fini(&hole);
	}

	// Cover every texel the visible tiles can sample. Bilinear filtering
	// needs texels on both sides of a tile edge, so expand here and let the
	// destination geometry clip the blur at the true client boundary.
	pixman_region32_t samples;
	pixman_region32_init(&samples);
	int count;
	const pixman_box32_t *rects=pixman_region32_rectangles(tiles,&count);
	double sx=(double)w/view.width,sy=(double)h/view.height;
	for(int i=0;i<count;i++) {
		const pixman_box32_t *b=&rects[i];
		int left=floor(b->x1*sx-.5),right=ceil(b->x2*sx+.5);
		int top=floor(b->y1*sy-.5),bottom=ceil(b->y2*sy+.5);
		pixman_region32_union_rect(&samples,&samples,left,top,right-left,bottom-top);
	}

	pixman_region32_t *mask=&f->mask;
	pixman_region32_clear(mask);
	int rim=(int)ceil(CORNER*scale);
	rim=fmin(rim,fmin((w-1)/2,(h-1)/2));
	for(int y=0;y<rim;y++) {
		int inset=rim-y;
		pixman_region32_union_rect(mask,mask,inset,y,w-2*inset,1);
		pixman_region32_union_rect(mask,mask,inset,h-y-1,w-2*inset,1);
	}
	pixman_region32_union_rect(mask,mask,0,rim,w,h-2*rim);
	pixman_region32_intersect(mask,mask,&samples);
	pixman_region32_fini(&samples);

	// Match the filter footprint in blur(). The first pass supplies the
	// rows needed by the vertical taps. Capture adds the horizontal taps.
	pixman_region32_clear(&f->horizontal);
	pixman_region32_clear(&f->capture);
	rects=pixman_region32_rectangles(mask,&count);
	for(int i=0;i<count;i++) {
		const pixman_box32_t *b=&rects[i];
		int width=b->x2-b->x1,height=b->y2-b->y1+2*TAP_RADIUS;
		int y=b->y1+HALO-TAP_RADIUS;
		pixman_region32_union_rect(&f->horizontal,&f->horizontal,b->x1,y,width,height);
		pixman_region32_union_rect(&f->capture,&f->capture,b->x1+HALO-TAP_RADIUS,y,width+2*TAP_RADIUS,height);
	}
}

static bool publish_tiles(struct scene_glass *f,struct wlr_buffer *buffer,
		struct wlr_box view,unsigned opacity) {
	// Damage the old and new logical coverage as a batch. Each source
	// crop has fractional texel bounds, while the scene tiles are exact.
	wlr_scene_node_set_enabled(&f->layer->node,false);
	wlr_scene_node_set_position(&f->layer->node,view.x,view.y);
	double sx=(double)buffer->width/view.width,sy=(double)buffer->height/view.height;
	int count;
	const pixman_box32_t *rects=pixman_region32_rectangles(&f->tiles,&count);
	struct wl_list *children=&f->layer->children;
	struct wl_list *next=children->next;
	for(int i=0;i<count;i++) {
		struct wlr_scene_buffer *tile;
		if(next==children) {
			tile=wlr_scene_buffer_create(f->layer,NULL);
			if(!tile)return false;
			tile->point_accepts_input=no_input;
			wlr_scene_buffer_set_filter_mode(tile,WLR_SCALE_FILTER_BILINEAR);
		} else {
			struct wlr_scene_node *node=wl_container_of(next,node,link);
			next=next->next;
			tile=wlr_scene_buffer_from_node(node);
		}
		const pixman_box32_t *b=&rects[i];
		int width=b->x2-b->x1,height=b->y2-b->y1;
		wlr_scene_node_set_position(&tile->node,b->x1,b->y1);
		wlr_scene_buffer_set_dest_size(tile,width,height);
		wlr_scene_buffer_set_source_box(tile,&(struct wlr_fbox){
			b->x1*sx,b->y1*sy,width*sx,height*sy,
		});
		wlr_scene_buffer_set_opacity(tile,opacity/1000.f);
		wlr_scene_buffer_set_buffer(tile,buffer);
	}
	while(next!=children) {
		struct wlr_scene_node *node=wl_container_of(next,node,link);
		next=next->next;
		wlr_scene_node_destroy(node);
	}
	f->opacity=opacity;
	wlr_scene_node_set_enabled(&f->layer->node,true);
	return true;
}

unsigned scene_glass_update_masked(struct scene_glass *f,struct wlr_box view,unsigned opacity,
		bool dragging,struct wl_event_loop *loop,struct wlr_scene_node *const *sources,size_t count,
		const struct wlr_box *holes,size_t count_holes) {
	if(!f) return SCENE_GLASS_OFF;
	const struct wlr_swapchain *chain=f->output->swapchain;
	if(opacity==0 || view.width<24 || view.height<24 || !chain) {
		// Keep GPU targets only while the effect is in use.
		if(f->source || f->middle || f->outputs) release_targets(f);
		return SCENE_GLASS_OFF;
	}
	if(dragging || f->broken) {
		hide(f);
		return dragging?SCENE_GLASS_DRAG:SCENE_GLASS_FALLBACK;
	}
	double scale=fmin(1./3.,fmin((double)MAX_WIDTH/view.width,(double)MAX_HEIGHT/view.height));
	int w=lround(view.width*scale),h=lround(view.height*scale);
	if(w<1 || h<1) {hide(f);return SCENE_GLASS_FALLBACK;}
	bool rebuilt=false;
	int halo=lround(HALO/scale);
	struct draw_list list={
		.source={view.x-halo,view.y-halo,view.width+2*halo,view.height+2*halo},
		.clip=&f->capture,
		.width=w+2*HALO,.height=h+2*HALO,.signature=UINT64_C(14695981039346656037),
	};
	HASH(&list,view);
	for(size_t i=0;i<count_holes;i++)HASH(&list,holes[i]);
	if(f->geometry!=list.signature) {
		update_mask(f,view,w,h,scale,holes,count_holes);
		f->geometry=list.signature;
	}
	// Submitted in scene order, from mechanical background to visible apps.
	// Never enter the front tree that owns the requesting widget.
	for(size_t i=0;i<count;i++) collect(&list,sources[i],0,0);
	if(list.failed) {hide(f);return SCENE_GLASS_FALLBACK;}
	if(!f->visible || f->signature!=list.signature || f->format!=chain->format.format) {
		if(!prepare(f,w,h,&chain->format)) {hide(f);return SCENE_GLASS_FALLBACK;}
		struct wlr_buffer *out=wlr_swapchain_acquire(f->outputs);
		if(!out) {hide(f);return SCENE_GLASS_FALLBACK;}
		struct wlr_renderer *r=f->output->renderer;
		bool ok=render_source(f,&list,loop) &&
			blur(r,f->middle,f->source_texture,false,&f->horizontal) &&
			blur(r,out,f->middle_texture,true,&f->mask) &&
			publish_tiles(f,out,view,opacity);
		if(ok) {
			if(!f->visible) wlr_log(WLR_INFO,"Mothership live scene glass: %dx%d",w,h);
			f->signature=list.signature;f->visible=true;rebuilt=true;
		}
		wlr_buffer_unlock(out);
		if(!ok) {hide(f);return SCENE_GLASS_FALLBACK;}
	}
	if(f->opacity!=opacity) {
		struct wlr_scene_node *node;
		wl_list_for_each(node,&f->layer->children,link)
			wlr_scene_buffer_set_opacity(wlr_scene_buffer_from_node(node),opacity/1000.f);
		f->opacity=opacity;
	}
	return rebuilt?SCENE_GLASS_REBUILD:SCENE_GLASS_HIT;
}


unsigned scene_glass_update(struct scene_glass *f,struct wlr_box view,unsigned opacity,
		bool dragging,struct wl_event_loop *loop,struct wlr_scene_node *const *sources,size_t count) {
	return scene_glass_update_masked(f,view,opacity,dragging,loop,sources,count,NULL,0);
}

void scene_glass_place_below(struct scene_glass *f,struct wlr_scene_node *anchor) {
	if(f && anchor && &f->layer->node!=anchor && f->layer->node.parent==anchor->parent &&
		f->layer->node.link.next!=&anchor->link)
		wlr_scene_node_place_below(&f->layer->node,anchor);
}
