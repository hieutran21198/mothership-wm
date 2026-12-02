//go:build linux && cgo && wlroots

#include "pip-shell.h"
#include "generated-pip.h"
#include "window-chrome.h"
#include "../../internal/shellpaint/paint.h"
#include "../../internal/wayland/map-frame.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_xdg_shell.h>

struct pip_view;

struct pip_shell {
	struct wl_global *global;
	struct wlr_scene_tree *tree;
	void *data;
	void (*wake)(void *);
	struct wlr_surface *(*find_origin)(void *,struct wlr_surface *);
	void (*focus_origin)(void *,struct wlr_surface *);
	bool (*request_drag)(void *,struct wlr_surface *,struct wl_resource *,uint32_t,bool);
	struct pip_view *view;
	int w,h,margin,dock_gap;
	bool home,covered,motion;
	double scale;
};

struct pip_view {
	struct pip_shell *shell;
	struct wl_resource *resource;
	struct wlr_xdg_surface *xdg;
	struct wlr_scene_tree *frame,*content,*client;
	struct wlr_scene_buffer *bezel;
	struct wl_listener commit,map,unmap,configure,destroy;
	struct wl_listener origin_destroy,pending_origin_destroy;
	struct wlr_surface *origin,*pending_origin;
	struct wlr_box origin_rect,pending_rect;
	bool new_origin,new_rect,closed;
	bool left,top,placed,home;
	bool opening,dismissing;
	int64_t dismiss_start;
	int dismiss_duration,dismiss_x,dismiss_y;
	double aspect;
	int node_width,requested_w,requested_h;
	double scale;
	struct wlr_box target,painted,clip,drag_box,drag_from;
	int64_t move_start;
	int move_duration;
	int from_x,from_y;
	double grab_x,grab_y;
	bool dragging,resizing;
	int bezel_w,bezel_h;
	unsigned bezel_generation;
	double bezel_scale;
	float opacity;
	bool bezel_home,bezel_left,bezel_origin;
	char app[128],title[256];
};

static int clamp(int v,int lo,int hi) {
	return v<lo?lo:v>hi?hi:v;
}

static struct wlr_box placement(struct pip_view *v,bool home) {
	struct pip_shell *s=v->shell;
	int w=s->w,h=s->h, right=w,bottom=shell_dock_top(h,s->dock_gap),left=0,top=0;
	int gap=clamp(w*.024,10,26);
	if(home) {
		if(!map_frame_available(w,h,s->dock_gap)) return (struct wlr_box){0};
		struct map_frame_box frame=map_frame_layout(w,h,s->margin,s->dock_gap);
		left=ceil(frame.x);top=ceil(frame.y);
		right=floor(frame.x+frame.width);bottom=floor(frame.y+frame.height);
		gap=clamp(w*.026,14,27);
	}
	int space_w=right-left-2*gap,space_h=bottom-top-2*gap;
	int chrome=PIP_HEADER+PIP_PAD+PIP_FOOTER;
	if(space_w<80 || space_h<chrome+20) return (struct wlr_box){0};
	int max_w=fmin(space_w,floor((space_h-chrome)*v->aspect)+2*PIP_PAD);
	int width=home?round((right-left)*.33):v->node_width>0?v->node_width:round(w*.31);
	width=clamp(width,1,fmin(640,max_w));
	width=fmax(width,fmin(84,max_w));
	int height=clamp(round((width-2*PIP_PAD)/v->aspect),1,space_h-chrome)+chrome;
	return (struct wlr_box){
		!home && v->left?left+gap:right-gap-width,
		!home && v->top?top+gap:bottom-gap-height,
		width,height,
	};
}

static void configure_size(struct pip_view *v,struct wlr_box frame) {
	if(!v->xdg->initialized || v->closed || wlr_box_empty(&frame)) return;
	int w=frame.width-2*PIP_PAD,h=frame.height-PIP_HEADER-PIP_PAD-PIP_FOOTER;
	if(w==v->requested_w && h==v->requested_h) return;
	v->requested_w=w;v->requested_h=h;
	wlr_xdg_surface_schedule_configure(v->xdg);
}

static void on_configure(struct wl_listener *listener,void *data) {
	(void)data;
	struct pip_view *v=wl_container_of(listener,v,configure);
	if(!v->closed) xx_pip_v1_send_configure_size(v->resource,v->requested_w,v->requested_h);
}

static void clear_placement(struct pip_view *v) {
	wlr_scene_node_set_enabled(&v->frame->node,false);
	v->dragging=v->placed=v->opening=v->dismissing=false;
	v->move_duration=0;
	if(v->shell->view==v) v->shell->view=NULL;
	v->shell->wake(v->shell->data);
}

static void close_view(struct pip_view *v) {
	if(v->closed) return;
	v->closed=true;
	clear_placement(v);
	xx_pip_v1_send_closed(v->resource);
}

static void on_origin_destroy(struct wl_listener *listener,void *data) {
	(void)data;
	struct pip_view *v=wl_container_of(listener,v,origin_destroy);
	wl_list_remove(&listener->link);
	wl_list_init(&listener->link);
	v->origin=NULL;
	v->shell->wake(v->shell->data);
}

static void on_pending_origin_destroy(struct wl_listener *listener,void *data) {
	(void)data;
	struct pip_view *v=wl_container_of(listener,v,pending_origin_destroy);
	wl_list_remove(&listener->link);
	wl_list_init(&listener->link);
	v->pending_origin=NULL;
}

static void on_map(struct wl_listener *listener,void *data) {
	(void)data;
	struct pip_view *v=wl_container_of(listener,v,map);
	const struct wlr_box g=v->xdg->geometry;
	if(g.width>0 && g.height>0) v->aspect=fmax(.35,fmin(4.,(double)g.width/g.height));
	if(!v->origin && !v->new_origin) {
		v->origin=v->shell->find_origin(v->shell->data,v->xdg->surface);
		if(v->origin) wl_signal_add(&v->origin->events.destroy,&v->origin_destroy);
	}
	v->shell->wake(v->shell->data);
}

static void on_unmap(struct wl_listener *listener,void *data) {
	(void)data;
	struct pip_view *v=wl_container_of(listener,v,unmap);
	clear_placement(v);
	v->requested_w=v->requested_h=0;
	v->node_width=0;
	v->left=v->top=false;
	v->aspect=16./9.;
	v->app[0]='\0';
	wl_list_remove(&v->origin_destroy.link);
	wl_list_init(&v->origin_destroy.link);
	v->origin=NULL;
	wl_list_remove(&v->pending_origin_destroy.link);
	wl_list_init(&v->pending_origin_destroy.link);
	v->pending_origin=NULL;
	v->new_origin=v->new_rect=false;
	v->origin_rect=(struct wlr_box){0};
}

static void on_commit(struct wl_listener *listener,void *data) {
	(void)data;
	struct pip_view *v=wl_container_of(listener,v,commit);
	struct pip_shell *s=v->shell;
	if(v->closed) return;
	if(v->new_origin) {
		wl_list_remove(&v->origin_destroy.link);
		wl_list_init(&v->origin_destroy.link);
		v->origin=v->pending_origin;
		if(v->origin) wl_signal_add(&v->origin->events.destroy,&v->origin_destroy);
		wl_list_remove(&v->pending_origin_destroy.link);
		wl_list_init(&v->pending_origin_destroy.link);
		v->pending_origin=NULL;v->new_origin=false;
	}
	if(v->new_rect) {
		v->origin_rect=v->pending_rect;v->new_rect=false;
	}
	if(v->xdg->initial_commit) {
		if(s->view && s->view!=v) {
			close_view(v);
			return;
		}
		s->view=v;
		struct wlr_box frame=placement(v,s->home);
		if(wlr_box_empty(&frame) || !s->w) {
			// Configure with client-chosen dimensions until an area is available.
			wlr_xdg_surface_schedule_configure(v->xdg);
		} else {
			configure_size(v,frame);
		}
	}
	s->wake(s->data);
}

static void dispose_view(struct pip_view *v) {
	clear_placement(v);
	wl_list_remove(&v->commit.link);
	wl_list_remove(&v->map.link);
	wl_list_remove(&v->unmap.link);
	wl_list_remove(&v->configure.link);
	wl_list_remove(&v->destroy.link);
	wl_list_remove(&v->origin_destroy.link);
	wl_list_remove(&v->pending_origin_destroy.link);
	v->xdg->data=NULL;
	wlr_scene_node_destroy(&v->frame->node);
	free(v);
}

static void role_gone(struct wl_resource *r) {
	struct pip_view *v=wl_resource_get_user_data(r);
	if(v) dispose_view(v);
}

static void on_xdg_destroy(struct wl_listener *listener,void *data) {
	(void)data;
	struct pip_view *v=wl_container_of(listener,v,destroy);
	wl_resource_set_user_data(v->resource,NULL);
	dispose_view(v);
}

static void destroy_request(struct wl_client *client,struct wl_resource *resource) {
	(void)client;
	wl_resource_destroy(resource);
}

static void set_app_id(struct wl_client *client,struct wl_resource *r,const char *app) {
	(void)client;
	struct pip_view *v=wl_resource_get_user_data(r);
	if(!v || v->closed) return;
	snprintf(v->app,sizeof(v->app),"%s",app);
	v->shell->wake(v->shell->data);
}

static void set_origin(struct wl_client *client,struct wl_resource *r,struct wl_resource *origin) {
	(void)client;
	struct pip_view *v=wl_resource_get_user_data(r);
	if(!v || v->closed) return;
	struct wlr_surface *surface=wlr_surface_from_resource(origin);
	if(surface==v->xdg->surface) {
		wl_resource_post_error(r,XX_PIP_V1_ERROR_INVALID_ORIGIN,"PiP cannot be its own origin");
		return;
	}
	wl_list_remove(&v->pending_origin_destroy.link);
	wl_list_init(&v->pending_origin_destroy.link);
	if(surface) wl_signal_add(&surface->events.destroy,&v->pending_origin_destroy);
	v->pending_origin=surface;
	v->new_origin=true;
}

static void set_origin_rect(struct wl_client *client,struct wl_resource *r,
		int32_t x,int32_t y,uint32_t width,uint32_t height) {
	(void)client;
	struct pip_view *v=wl_resource_get_user_data(r);
	if(!v || v->closed) return;
	v->pending_rect=(struct wlr_box){x,y,fmin(width,INT32_MAX),fmin(height,INT32_MAX)};
	v->new_rect=true;
}

static void request_drag(struct pip_view *v,struct wl_resource *seat,uint32_t serial,bool resize) {
	if(!v || v->closed || v->dismissing || v->shell->home || !v->placed || v->shell->covered) return;
	v->shell->request_drag(v->shell->data,v->xdg->surface,seat,serial,resize);
}

static void move_request(struct wl_client *client,struct wl_resource *r,struct wl_resource *seat,uint32_t serial) {
	(void)client;
	request_drag(wl_resource_get_user_data(r),seat,serial,false);
}

static void resize_request(struct wl_client *client,struct wl_resource *r,struct wl_resource *seat,
		uint32_t serial,uint32_t edges) {
	(void)client;
	switch(edges) {
	case XX_PIP_V1_RESIZE_EDGE_NONE: return;
	case XX_PIP_V1_RESIZE_EDGE_TOP: case XX_PIP_V1_RESIZE_EDGE_BOTTOM:
	case XX_PIP_V1_RESIZE_EDGE_LEFT: case XX_PIP_V1_RESIZE_EDGE_RIGHT:
	case XX_PIP_V1_RESIZE_EDGE_TOP_LEFT: case XX_PIP_V1_RESIZE_EDGE_TOP_RIGHT:
	case XX_PIP_V1_RESIZE_EDGE_BOTTOM_LEFT: case XX_PIP_V1_RESIZE_EDGE_BOTTOM_RIGHT:
		request_drag(wl_resource_get_user_data(r),seat,serial,true);return;
	default: wl_resource_post_error(r,XX_PIP_V1_ERROR_INVALID_RESIZE_EDGE,"invalid PiP resize edge");
	}
}

static const struct xx_pip_v1_interface role_requests={
	.destroy=destroy_request,.set_app_id=set_app_id,.set_origin=set_origin,
	.set_origin_rect=set_origin_rect,.move=move_request,.resize=resize_request,
};

static void get_pip(struct wl_client *client,struct wl_resource *shell,uint32_t id,struct wl_resource *xdg_r) {
	struct pip_shell *s=wl_resource_get_user_data(shell);
	struct wlr_xdg_surface *xdg=wlr_xdg_surface_from_resource(xdg_r);
	if(!xdg) return;
	if(xdg->role_resource || (xdg->role!=WLR_XDG_SURFACE_ROLE_NONE && xdg->role!=WLR_XDG_SURFACE_ROLE_PIP)) {
		wl_resource_post_error(shell,XX_PIP_SHELL_V1_ERROR_ROLE,"surface already has a role");
		return;
	}
	if(xdg->initialized || wlr_surface_has_buffer(xdg->surface) ||
			wlr_surface_state_has_buffer(&xdg->surface->pending)) {
		wl_resource_post_error(shell,XX_PIP_SHELL_V1_ERROR_ALREADY_CONSTRUCTED,"surface already committed");
		return;
	}
	struct wl_resource *r=wl_resource_create(client,&xx_pip_v1_interface,1,id);
	if(!r) goto oom;
	if(!wlr_xdg_surface_set_pip(xdg,r)) {
		wl_resource_destroy(r);
		wl_resource_post_error(shell,XX_PIP_SHELL_V1_ERROR_ROLE,"surface already has a role");
		return;
	}
	wl_resource_set_implementation(r,&role_requests,NULL,role_gone);
	if(s->view) {
		xx_pip_v1_send_closed(r);
		return;
	}
	struct pip_view *v=calloc(1,sizeof(*v));
	if(!v) goto oom;
	v->shell=s;v->xdg=xdg;v->resource=r;v->aspect=16./9.;v->opacity=1;
	v->frame=wlr_scene_tree_create(s->tree);
	if(v->frame) v->bezel=wlr_scene_buffer_create(v->frame,NULL);
	if(v->bezel) v->content=wlr_scene_tree_create(v->frame);
	if(v->content) v->client=wlr_scene_xdg_surface_create(v->content,xdg);
	if(!v->client) {
		if(v->frame) wlr_scene_node_destroy(&v->frame->node);
		free(v);
		goto oom;
	}
	xdg->data=v->content;
	wlr_scene_node_set_enabled(&v->frame->node,false);
	wl_list_init(&v->origin_destroy.link);
	wl_list_init(&v->pending_origin_destroy.link);
	v->origin_destroy.notify=on_origin_destroy;
	v->pending_origin_destroy.notify=on_pending_origin_destroy;
	v->commit.notify=on_commit;
	wl_signal_add(&xdg->surface->events.commit,&v->commit);
	v->map.notify=on_map;
	wl_signal_add(&xdg->surface->events.map,&v->map);
	v->unmap.notify=on_unmap;
	wl_signal_add(&xdg->surface->events.unmap,&v->unmap);
	v->configure.notify=on_configure;
	wl_signal_add(&xdg->events.configure,&v->configure);
	v->destroy.notify=on_xdg_destroy;
	wl_signal_add(&xdg->events.destroy,&v->destroy);
	wl_resource_set_user_data(r,v);
	s->view=v;
	return;
oom:
	wl_client_post_no_memory(client);
}

static const struct xx_pip_shell_v1_interface shell_requests={.destroy=destroy_request,.get_pip=get_pip};

static void bind(struct wl_client *client,void *data,uint32_t version,uint32_t id) {
	struct wl_resource *r=wl_resource_create(client,&xx_pip_shell_v1_interface,version,id);
	if(!r) {wl_client_post_no_memory(client);return;}
	wl_resource_set_implementation(r,&shell_requests,data,NULL);
}

struct pip_shell *pip_shell_create(struct wl_display *display,struct wlr_scene_tree *tree,
		void *data,void (*wake)(void *),
		struct wlr_surface *(*find_origin)(void *,struct wlr_surface *),
		void (*focus_origin)(void *,struct wlr_surface *),bool (*drag)(void *,struct wlr_surface *,struct wl_resource *,uint32_t,bool)) {
	struct pip_shell *s=calloc(1,sizeof(*s));
	if(!s) return NULL;
	s->tree=tree;s->data=data;s->wake=wake;s->find_origin=find_origin;
	s->focus_origin=focus_origin;s->request_drag=drag;
	s->global=wl_global_create(display,&xx_pip_shell_v1_interface,1,s,bind);
	if(!s->global) {free(s);return NULL;}
	return s;
}

void pip_shell_destroy(struct pip_shell *s) {
	if(!s) return;
	wl_global_destroy(s->global);
	free(s);
}

static struct wlr_xdg_toplevel *origin_window(struct pip_view *v) {
	return v->origin && v->origin->mapped?wlr_xdg_toplevel_try_from_wlr_surface(v->origin):NULL;
}

static bool source_position(struct pip_view *v,struct wlr_box box,int *x,int *y) {
	struct wlr_xdg_toplevel *origin=origin_window(v);
	struct wlr_scene_tree *tree=origin?origin->base->data:NULL;
	int ox,oy;
	if(!tree || !wlr_scene_node_coords(&tree->node,&ox,&oy)) return false;
	struct wlr_box source=v->origin_rect;
	if(wlr_box_empty(&source)) source=origin->base->geometry;
	*x=clamp((double)ox+source.x+(source.width-box.width)/2.,0,fmax(0,v->shell->w-box.width));
	*y=clamp((double)oy+source.y+(source.height-box.height)/2.,0,fmax(0,v->shell->h-box.height));
	return true;
}

static void set_opacity(struct wlr_scene_buffer *buffer,int sx,int sy,void *data) {
	(void)sx;(void)sy;
	wlr_scene_buffer_set_opacity(buffer,*(float *)data);
}

static void start_motion(struct pip_view *v,struct wlr_box to,bool home,int64_t now) {
	struct pip_shell *s=v->shell;
	bool opening=!v->placed;
	bool changing_home=v->placed && home!=v->home;
	int x=v->painted.x,y=v->painted.y;
	if(opening) {
		x=to.x;y=to.y+14;
		source_position(v,to,&x,&y);
	}
	v->placed=true;
	v->home=home;
	v->target=to;
	v->move_start=now;
	v->from_x=x;v->from_y=y;
	v->opening=opening;
	v->move_duration=s->motion && !s->covered && (x!=to.x || y!=to.y)?
		(opening?280:changing_home?220:190):0;
}

static void update_chrome(struct pip_view *v,struct wlr_box box) {
	struct pip_shell *s=v->shell;
	struct wlr_xdg_toplevel *origin=origin_window(v);
	const char *title=origin && origin->title && strlen(origin->title)<sizeof(v->title)?origin->title:
		strstr(v->app,"firefox")?"Firefox":"Picture-in-picture";
	bool left=v->left && !s->home;
	if(v->bezel_generation==shell_generation && v->bezel_w==box.width && v->bezel_h==box.height && v->bezel_scale==s->scale &&
			v->bezel_left==left && v->bezel_home==s->home && v->bezel_origin==(origin!=NULL) &&
			strcmp(v->title,title)==0) return;
	if(!window_chrome_pip(v->bezel,box.width,box.height,s->scale,title,!s->home,left,origin!=NULL)) return;
	v->bezel_w=box.width;v->bezel_h=box.height;v->bezel_scale=s->scale;
	v->bezel_generation=shell_generation;
	v->bezel_left=left;v->bezel_home=s->home;v->bezel_origin=origin!=NULL;
	snprintf(v->title,sizeof(v->title),"%s",title);
}

struct wlr_box pip_shell_render(struct pip_shell *s,int w,int h,int margin,int dock_gap,
		bool home,bool covered,bool motion,double scale,int64_t now) {
	if(!s) return (struct wlr_box){0};
	s->w=w;s->h=h;s->margin=margin;s->dock_gap=dock_gap;s->home=home;
	s->covered=covered;s->motion=motion;s->scale=scale;
	struct pip_view *v=s->view;
	if(!v || v->closed || !v->xdg->surface->mapped) return (struct wlr_box){0};
	if(v->dismissing) {
		if(!v->dismiss_start) v->dismiss_start=now;
		double t=(double)(now-v->dismiss_start)/v->dismiss_duration;
		if(t>=1 || !motion || covered) {
			close_view(v);
			return (struct wlr_box){0};
		}
		double progress=t*t;
		int x=round(v->painted.x+(v->dismiss_x-v->painted.x)*progress);
		int y=round(v->painted.y+(v->dismiss_y-v->painted.y)*progress);
		wlr_scene_node_set_position(&v->frame->node,x,y);
		float opacity=1.-t;
		wlr_scene_node_for_each_buffer(&v->frame->node,set_opacity,&opacity);
		v->opacity=opacity;
		s->wake(s->data);
		return home?v->target:(struct wlr_box){0};
	}
	struct wlr_box target=placement(v,home);
	if(wlr_box_empty(&target)) {
		wlr_scene_node_set_enabled(&v->frame->node,false);
		v->placed=false;
		return (struct wlr_box){0};
	}
	if(home || covered) v->dragging=false;
	float opacity=1;
	if(v->dragging) {
		v->painted=v->drag_box;
		v->move_duration=0;
	} else {
		if(!v->placed || !wlr_box_equal(&v->target,&target)) start_motion(v,target,home,now);
		configure_size(v,target);
		v->painted=target;
		if(v->move_duration && motion && !covered) {
			double t=(double)(now-v->move_start)/v->move_duration;
			if(t>=1) v->move_duration=0;
			else {
				double remaining=pow(1.-fmax(t,0.),3.);
				if(v->opening) opacity=1.-remaining;
				v->painted.x=round(target.x+(v->from_x-target.x)*remaining);
				v->painted.y=round(target.y+(v->from_y-target.y)*remaining);
				s->wake(s->data);
			}
		} else v->move_duration=0;
	}
	struct wlr_box box=v->painted;
	wlr_scene_node_set_position(&v->frame->node,box.x,box.y);
	wlr_scene_node_set_position(&v->content->node,PIP_PAD,PIP_HEADER+PIP_PAD);
	struct wlr_box geometry=v->xdg->geometry;
	struct wlr_box clip={geometry.x,geometry.y,box.width-2*PIP_PAD,box.height-PIP_HEADER-PIP_PAD-PIP_FOOTER};
	if(!wlr_box_equal(&clip,&v->clip)) {
		wlr_scene_subsurface_tree_set_clip(&v->client->node,&clip);
		v->clip=clip;
	}
	if(scale!=v->scale) {
		wlr_fractional_scale_v1_notify_scale(v->xdg->surface,scale);
		wlr_surface_set_preferred_buffer_scale(v->xdg->surface,ceil(scale));
		v->scale=scale;
	}
	update_chrome(v,box);
	wlr_scene_node_set_enabled(&v->frame->node,!covered);
	if(!covered && (v->opening || opacity!=v->opacity)) {
		wlr_scene_node_for_each_buffer(&v->frame->node,set_opacity,&opacity);
		v->opacity=opacity;
	}
	if(!v->move_duration) v->opening=false;
	return home?target:(struct wlr_box){0};
}

bool pip_shell_hit(struct pip_shell *s,double x,double y,struct wlr_surface **surface,
		double *sx,double *sy,enum pip_action *action) {
	struct pip_view *v=s?s->view:NULL;
	if(!v || v->dismissing || !v->frame->node.enabled) return false;
	struct wlr_box b=v->painted;
	if(wlr_box_contains_point(&b,x,y)) {
		int local_x=x-b.x,local_y=y-b.y;
		if(local_y<PIP_HEADER) {
			if(local_x>=b.width-PIP_CONTROL) *action=PIP_CLOSE;
			else if(local_x>=b.width-2*PIP_CONTROL && origin_window(v)) *action=PIP_RETURN;
			else if(!s->home) *action=PIP_MOVE;
			return true;
		}
		if(!s->home && local_y>=b.height-PIP_FOOTER-4 &&
				(v->left?local_x>=b.width-20:local_x<20)) {
			*action=PIP_RESIZE;
			return true;
		}
	}
	struct wlr_scene_node *node=wlr_scene_node_at(&v->content->node,x,y,sx,sy);
	if(node && node->type==WLR_SCENE_NODE_BUFFER) {
		struct wlr_scene_surface *ss=wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(node));
		if(ss) {*surface=ss->surface;return true;}
	}
	return wlr_box_contains_point(&b,x,y);
}

void pip_shell_action(struct pip_shell *s,enum pip_action action) {
	struct pip_view *v=s?s->view:NULL;
	if(!v || v->dismissing || !v->frame->node.enabled || (action!=PIP_CLOSE && action!=PIP_RETURN)) return;
	if(action==PIP_RETURN) {
		struct wlr_xdg_toplevel *origin=origin_window(v);
		if(origin) s->focus_origin(s->data,origin->base->surface);
	}
	if(!s->motion) {
		close_view(v);
		return;
	}
	v->dismissing=true;
	v->dismiss_start=0;
	v->dismiss_duration=130;
	v->dismiss_x=v->painted.x;
	v->dismiss_y=v->painted.y+(v->top && !s->home?-12:12);
	if(action==PIP_RETURN && source_position(v,v->painted,&v->dismiss_x,&v->dismiss_y))
		v->dismiss_duration=240;
	s->wake(s->data);
}

bool pip_shell_dragging(struct pip_shell *s) {
	return s && s->view && s->view->dragging;
}

void pip_shell_start_drag(struct pip_shell *s,bool resize,double x,double y) {
	struct pip_view *v=s?s->view:NULL;
	if(!v || v->dismissing || s->home || !v->frame->node.enabled) return;
	v->dragging=true;v->resizing=resize;
	v->grab_x=x;v->grab_y=y;
	v->drag_box=v->drag_from=v->painted;
}

void pip_shell_drag(struct pip_shell *s,bool done,bool cancel,double x,double y) {
	if(!pip_shell_dragging(s)) return;
	struct pip_view *v=s->view;
	if(!cancel) {
		int dx=round(x-v->grab_x),dy=round(y-v->grab_y);
		struct wlr_box r=v->drag_from;
		int h=shell_dock_top(s->h,s->dock_gap);
		if(v->resizing) {
			int chrome=PIP_HEADER+PIP_PAD+PIP_FOOTER;
			int max=fmin(s->w*.48,fmin(h-20-chrome,r.y+r.height-chrome)*v->aspect)+2*PIP_PAD;
			int width=clamp(r.width+(v->left?dx:-dx),fmin(84,r.width),fmax(r.width,max));
			r.height=round((width-2*PIP_PAD)/v->aspect)+chrome;
			if(!v->left) r.x+=r.width-width;
			if(!v->top) r.y+=v->drag_from.height-r.height;
			r.width=width;
		} else {
			r.x=clamp(r.x+dx,0,s->w-r.width);
			r.y=clamp(r.y+dy,0,h-r.height);
		}
		v->drag_box=r;
		if(done) {
			if(v->resizing) v->node_width=r.width;
			else {
				v->left=r.x+r.width*.5<s->w*.5;
				v->top=r.y+r.height*.5<h*.5;
			}
		}
	}
	if(done || cancel) {
		v->dragging=false;
		v->target=v->drag_box; // Retarget from the displayed drag position.
	}
	s->wake(s->data);
}
