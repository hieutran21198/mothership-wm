//go:build linux && cgo && wlroots

#include "screencast.h"
#include "ext-image-copy-capture-v1-protocol.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_ext_foreign_toplevel_list_v1.h>
#include <wlr/types/wlr_ext_image_capture_source_v1.h>
#include <wlr/types/wlr_ext_image_copy_capture_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_xdg_shell.h>

struct screencast {
	struct wl_display *display;
	struct wl_event_loop *loop;
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_ext_image_copy_capture_manager_v1 *copy;
	struct wlr_ext_output_image_capture_source_manager_v1 *outputs;
	struct wlr_ext_foreign_toplevel_list_v1 *list;
	struct wlr_ext_foreign_toplevel_image_capture_source_manager_v1 *toplevels;
	const struct screencast_hooks *hooks;
	void *data;
	pid_t authorized;
	uint32_t next_session;
	struct wl_list windows;  // screencast_window.link
	struct wl_list sessions; // cast_session.link
	struct wl_listener new_session, new_request;
};

struct screencast_window {
	struct screencast *cast;
	struct wlr_xdg_toplevel *toplevel;
	uint64_t id;
	struct wlr_ext_foreign_toplevel_handle_v1 *handle;
	struct wl_list captures; // window_capture.link
	struct wl_list link;
};

// One private scene per capture request, holding only the window's surface
// tree. Its virtual output also sends the window frame callbacks, so a
// hidden window keeps drawing for the stream.
struct window_capture {
	struct screencast_window *window;
	struct wlr_scene *scene;
	struct wlr_ext_image_capture_source_v1 *source;
	int sessions;
	bool doomed;
	struct wl_listener source_destroy;
	struct wl_list link;
};

struct cast_session {
	struct screencast *cast;
	struct wlr_ext_image_copy_capture_session_v1 *session;
	struct window_capture *capture;
	uint32_t id;
	uint64_t window;
	char connector[64];
	struct wl_listener destroy;
	struct wl_list link;
};

static void capture_free(struct window_capture *capture) {
	wl_list_remove(&capture->link);
	if(capture->source) wl_list_remove(&capture->source_destroy.link);
	capture->source=NULL;
	// Destroying the scene destroys the source, which stops its sessions.
	if(capture->scene) wlr_scene_node_destroy(&capture->scene->tree.node);
	free(capture);
}

static void capture_reap(void *data) {
	struct window_capture *capture=data;
	if(capture->doomed && capture->sessions==0) capture_free(capture);
	else capture->doomed=false;
}

static void capture_source_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct window_capture *capture=wl_container_of(listener,capture,source_destroy);
	wl_list_remove(&capture->source_destroy.link);
	capture->source=NULL;
}

static void session_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct cast_session *s=wl_container_of(listener,s,destroy);
	struct screencast *cast=s->cast;
	wl_list_remove(&s->destroy.link);
	wl_list_remove(&s->link);
	if(s->capture && --s->capture->sessions==0 && !s->capture->doomed) {
		// Free the private scene after wlroots finishes with its source.
		s->capture->doomed=true;
		wl_event_loop_add_idle(cast->loop,capture_reap,s->capture);
	}
	if(cast->hooks && cast->hooks->session_end) cast->hooks->session_end(cast->data,s->id,s->window);
	free(s);
}

static void new_session(struct wl_listener *listener, void *data) {
	struct screencast *cast=wl_container_of(listener,cast,new_session);
	struct wlr_ext_image_copy_capture_session_v1 *session=data;
	struct cast_session *s=calloc(1,sizeof(*s));
	if(!s) return;
	s->cast=cast;
	s->session=session;
	s->id=++cast->next_session;
	if(!s->id) s->id=++cast->next_session;
	struct screencast_window *w;
	wl_list_for_each(w,&cast->windows,link) {
		struct window_capture *c;
		wl_list_for_each(c,&w->captures,link) if(c->source==session->source) {
			s->capture=c;s->window=w->id;c->sessions++;c->doomed=false;
		}
	}
	if(!s->capture) {
		struct wlr_output *output=wlr_output_try_from_ext_image_capture_source_v1(session->source);
		if(output) snprintf(s->connector,sizeof(s->connector),"%s",output->name);
	}
	s->destroy.notify=session_destroy;
	wl_signal_add(&session->events.destroy,&s->destroy);
	wl_list_insert(cast->sessions.prev,&s->link);
	if(cast->hooks && cast->hooks->session_begin) cast->hooks->session_begin(cast->data,s->id,s->window,s->connector);
}

static void new_request(struct wl_listener *listener, void *data) {
	struct screencast *cast=wl_container_of(listener,cast,new_request);
	struct wlr_ext_foreign_toplevel_image_capture_source_manager_v1_request *request=data;
	struct screencast_window *window=request->toplevel_handle?request->toplevel_handle->data:NULL;
	if(!window || !window->toplevel || !window->toplevel->base->surface->mapped) return;
	struct window_capture *capture=calloc(1,sizeof(*capture));
	if(!capture) return;
	capture->window=window;
	capture->scene=wlr_scene_create();
	struct wlr_scene_tree *tree=capture->scene?wlr_scene_xdg_surface_create(&capture->scene->tree,window->toplevel->base):NULL;
	capture->source=tree?wlr_ext_image_capture_source_v1_create_with_scene_node(&tree->node,cast->loop,
		cast->allocator,cast->renderer):NULL;
	if(!capture->source) {
		if(capture->scene) wlr_scene_node_destroy(&capture->scene->tree.node);
		free(capture);
		return;
	}
	capture->source_destroy.notify=capture_source_destroy;
	wl_signal_add(&capture->source->events.destroy,&capture->source_destroy);
	wl_list_insert(&window->captures,&capture->link);
	if(!wlr_ext_foreign_toplevel_image_capture_source_manager_v1_request_accept(request,capture->source))
		capture_free(capture);
}

struct screencast *screencast_create(struct wl_display *display, struct wlr_renderer *renderer,
		struct wlr_allocator *allocator, const struct screencast_hooks *hooks, void *data) {
	struct screencast *cast=calloc(1,sizeof(*cast));
	if(!cast) return NULL;
	cast->display=display;
	cast->loop=wl_display_get_event_loop(display);
	cast->renderer=renderer;
	cast->allocator=allocator;
	cast->hooks=hooks;
	cast->data=data;
	wl_list_init(&cast->windows);
	wl_list_init(&cast->sessions);
	cast->copy=wlr_ext_image_copy_capture_manager_v1_create(display,1);
	cast->outputs=wlr_ext_output_image_capture_source_manager_v1_create(display,1);
	cast->list=wlr_ext_foreign_toplevel_list_v1_create(display,1);
	cast->toplevels=wlr_ext_foreign_toplevel_image_capture_source_manager_v1_create(display,1);
	if(!cast->copy || !cast->outputs || !cast->list || !cast->toplevels) {
		free(cast);
		return NULL;
	}
	cast->new_session.notify=new_session;
	wl_signal_add(&cast->copy->events.new_session,&cast->new_session);
	cast->new_request.notify=new_request;
	wl_signal_add(&cast->toplevels->events.new_request,&cast->new_request);
	return cast;
}

void screencast_destroy(struct screencast *cast) {
	if(!cast) return;
	struct screencast_window *w,*tmp;
	wl_list_for_each_safe(w,tmp,&cast->windows,link) screencast_window_remove(w);
	wl_list_remove(&cast->new_session.link);
	wl_list_remove(&cast->new_request.link);
	free(cast);
}

void screencast_authorize(struct screencast *cast, pid_t pid) {
	if(cast) cast->authorized=pid;
}

bool screencast_global_allowed(struct screencast *cast, const struct wl_client *client,
		const struct wl_global *global) {
	if(!cast) return true;
	if(global!=cast->copy->global && global!=cast->outputs->global && global!=cast->list->global &&
			global!=cast->toplevels->global) return true;
	if(cast->authorized<=0) return false;
	pid_t pid;uid_t uid;gid_t gid;
	wl_client_get_credentials((struct wl_client *)client,&pid,&uid,&gid);
	return pid==cast->authorized && uid==getuid();
}

static void handle_state(struct wlr_ext_foreign_toplevel_handle_v1_state *state,const char *title,const char *app_id) {
	state->title=title && *title?title:"Window";
	state->app_id=app_id?app_id:"";
}

struct screencast_window *screencast_window_add(struct screencast *cast, struct wlr_xdg_toplevel *toplevel,
		uint64_t id, const char *title, const char *app_id) {
	if(!cast) return NULL;
	struct screencast_window *w=calloc(1,sizeof(*w));
	if(!w) return NULL;
	struct wlr_ext_foreign_toplevel_handle_v1_state state;
	handle_state(&state,title,app_id);
	w->handle=wlr_ext_foreign_toplevel_handle_v1_create(cast->list,&state);
	if(!w->handle) {free(w);return NULL;}
	w->cast=cast;w->toplevel=toplevel;w->id=id;
	w->handle->data=w;
	wl_list_init(&w->captures);
	wl_list_insert(cast->windows.prev,&w->link);
	if(cast->hooks && cast->hooks->window_named) cast->hooks->window_named(cast->data,id,w->handle->identifier);
	return w;
}

void screencast_window_update(struct screencast_window *w, const char *title, const char *app_id) {
	if(!w) return;
	struct wlr_ext_foreign_toplevel_handle_v1_state state;
	handle_state(&state,title,app_id);
	wlr_ext_foreign_toplevel_handle_v1_update_state(w->handle,&state);
}

void screencast_window_remove(struct screencast_window *w) {
	if(!w) return;
	struct window_capture *c,*tmp;
	wl_list_for_each_safe(c,tmp,&w->captures,link) {
		struct cast_session *s;
		wl_list_for_each(s,&w->cast->sessions,link) if(s->capture==c) s->capture=NULL;
		if(!c->doomed) {capture_free(c);continue;}
		// A reap is already queued: end the stream now, free the record there.
		wl_list_remove(&c->link);wl_list_init(&c->link);
		if(c->source) {wl_list_remove(&c->source_destroy.link);c->source=NULL;}
		wlr_scene_node_destroy(&c->scene->tree.node);
		c->scene=NULL;c->sessions=0;
	}
	if(w->cast->hooks && w->cast->hooks->window_gone) w->cast->hooks->window_gone(w->cast->data,w->id);
	w->handle->data=NULL;
	wlr_ext_foreign_toplevel_handle_v1_destroy(w->handle);
	wl_list_remove(&w->link);
	free(w);
}

void screencast_replay(struct screencast *cast) {
	if(!cast || !cast->hooks) return;
	struct screencast_window *w;
	if(cast->hooks->window_named) wl_list_for_each(w,&cast->windows,link)
		cast->hooks->window_named(cast->data,w->id,w->handle->identifier);
	struct cast_session *s;
	if(cast->hooks->session_begin) wl_list_for_each(s,&cast->sessions,link)
		cast->hooks->session_begin(cast->data,s->id,s->window,s->connector);
}

void screencast_stop(struct screencast *cast, uint32_t session) {
	if(!cast) return;
	struct cast_session *s;
	// The backend ends its PipeWire stream when it sees `stopped`.
	wl_list_for_each(s,&cast->sessions,link)
		if(!session || s->id==session) ext_image_copy_capture_session_v1_send_stopped(s->session->resource);
}

bool screencast_window_live(struct screencast *cast, uint64_t id) {
	if(!cast) return false;
	struct cast_session *s;
	wl_list_for_each(s,&cast->sessions,link) if(s->window==id) return true;
	return false;
}

bool screencast_display_live(struct screencast *cast) {
	if(!cast) return false;
	struct cast_session *s;
	wl_list_for_each(s,&cast->sessions,link) if(!s->window) return true;
	return false;
}
