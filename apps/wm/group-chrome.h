#ifndef MOTHERSHIP_GROUP_CHROME_H
#define MOTHERSHIP_GROUP_CHROME_H
#include <stdbool.h>
#include "flow-group.h"
struct group_chrome;
struct wlr_scene_tree;
// The grips on a group's ribs. Each member's frame draws its share of the
// group's metal, so a group needs no plate of its own.
struct group_chrome *group_chrome_create(struct wlr_scene_tree *);
void group_chrome_destroy(struct group_chrome *);
struct wlr_scene_tree *group_chrome_tree(struct group_chrome *);
void group_chrome_place_dividers(struct group_chrome *,const struct rect tiles[FLOW_GROUP_MAX],
	int count,double scale);
#endif
