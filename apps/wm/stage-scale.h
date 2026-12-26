#ifndef MOTHERSHIP_STAGE_SCALE_H
#define MOTHERSHIP_STAGE_SCALE_H

#include <stdbool.h>
#include <wlr/util/box.h>
#include "owned-preview.h"

struct wlr_scene_tree;
struct wlr_scene_buffer;
struct wlr_surface;

enum { STAGE_SCALE_LAYERS = 48 };

struct stage_scale {
	struct wlr_scene_tree *tree;
	struct wlr_box full;
	struct {
		struct wlr_scene_buffer *buffer;
		struct wlr_box box;
		struct wlr_fbox source;
	} layers[STAGE_SCALE_LAYERS];
	int count;
	bool failed, has_surface;
	struct wlr_surface *owned_surface;
	struct owned_preview copy; // sharp pixels of an explicit-sync app
};

bool stage_scale_capture(struct stage_scale *,struct wlr_scene_tree *parent,
	struct wlr_scene_tree *source,struct wlr_box full,
	struct wlr_surface *surface,struct wlr_output *output,struct wl_event_loop *loop);
void stage_scale_draw(struct stage_scale *,struct wlr_box thumbnail,double amount);
void stage_scale_draw_box(struct stage_scale *,struct wlr_box);
void stage_scale_draw_clip(struct stage_scale *,const struct wlr_box *);
void stage_scale_clear(struct stage_scale *);

#endif
