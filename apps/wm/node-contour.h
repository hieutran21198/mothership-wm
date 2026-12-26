#ifndef MOTHERSHIP_NODE_CONTOUR_H
#define MOTHERSHIP_NODE_CONTOUR_H
#include <stdbool.h>
#include "strip-motion.h"

struct wlr_scene_buffer;
struct wlr_scene_tree;

// The cut-corner outline around a Node's aperture. Its scene nodes belong to
// the parent tree, so there is nothing to free.
struct node_contour {
	struct wlr_scene_tree *tree;
	struct wlr_scene_buffer *corners[4], *edges[4];
	double scale;
	unsigned generation;
};
bool node_contour_init(struct node_contour *,struct wlr_scene_tree *parent);
// An alpha of 0, or a box too small for its corners, hides the outline.
void node_contour_draw(struct node_contour *,struct strip_box,double alpha,double scale);
#endif
