#ifndef MOTHERSHIP_PIP_SHELL_H
#define MOTHERSHIP_PIP_SHELL_H

#include <stdbool.h>
#include <stdint.h>
#include <wlr/util/box.h>

struct wl_display;
struct wl_resource;
struct wlr_scene_tree;
struct wlr_surface;
struct pip_shell;

enum pip_action { PIP_NONE, PIP_MOVE, PIP_RESIZE, PIP_RETURN, PIP_CLOSE };

struct pip_shell *pip_shell_create(struct wl_display *, struct wlr_scene_tree *,
	void *data, void (*wake)(void *),
	struct wlr_surface *(*find_origin)(void *,struct wlr_surface *),
	void (*focus_origin)(void *,struct wlr_surface *),
	bool (*request_drag)(void *,struct wlr_surface *,struct wl_resource *,uint32_t,bool));
void pip_shell_destroy(struct pip_shell *);
struct wlr_box pip_shell_render(struct pip_shell *,int w,int h,int map_margin,int dock_gap,
	bool home,bool covered,bool motion,double scale,int64_t now);
bool pip_shell_hit(struct pip_shell *,double x,double y,struct wlr_surface **surface,
	double *sx,double *sy,enum pip_action *);
void pip_shell_action(struct pip_shell *,enum pip_action);
bool pip_shell_dragging(struct pip_shell *);
void pip_shell_start_drag(struct pip_shell *,bool resize,double x,double y);
void pip_shell_drag(struct pip_shell *,bool done,bool cancelled,double x,double y);

#endif
