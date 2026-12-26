#ifndef MOTHERSHIP_NODE_MOTION_H
#define MOTHERSHIP_NODE_MOTION_H

#include "strip-motion.h"

#include <stddef.h>

// Dock and slip: the motion between Home and Nodes, owner-approved
// 2026-12-24. Home and a Node are a depth move through the Node's ship, on
// the dock morph's clock. Two Nodes slip past each other sideways.
enum {
	NODE_DEPTH_US = 260000,
	// A depth move that meets a half-faded slip restores its opacity first.
	NODE_DEPTH_FADE_US = 90000,
	NODE_SLIP_OUT_US = 150000,
	NODE_SLIP_DELAY_US = 30000,
	NODE_SLIP_FADE_US = 130000,
	NODE_SLIP_IN_US = 230000,
	NODE_SLIP_OPEN_US = 120000,
	NODE_SLIP_HUD_US = 90000,
	NODE_SLIP_MAX = 64,
	// How long the compositor holds the old view for the Panel's ship anchor.
	NODE_ANCHOR_WAIT_US = 50000,
	NODE_ORDER_MAX = 4096,
	// The contour's corner cut. App pixels stop short of it by the inset, so
	// their square corners stay inside the cut.
	NODE_CUT = 10,
	NODE_INSET = 6,
};

struct node_tween {
	double from, to;
	int64_t start;
	int duration;
	double (*ease)(double);
};

static inline double node_tween_at(const struct node_tween *t, int64_t now) {
	if (t->duration <= 0 || now >= t->start + t->duration) return t->to;
	if (now <= t->start) return t->from;
	return t->from + (t->to - t->from) * t->ease((double)(now - t->start) / t->duration);
}
static inline bool node_tween_done(const struct node_tween *t, int64_t now) {
	return t->duration <= 0 || now >= t->start + t->duration;
}
static inline struct node_tween node_tween_rest(double value) {
	return (struct node_tween){.from = value, .to = value};
}
// A redirect always continues from the drawn value.
static inline void node_tween_go(struct node_tween *t, double to, int64_t now, int delay, int duration,
		double (*ease)(double)) {
	*t = (struct node_tween){node_tween_at(t, now), to, now + delay, duration, ease};
}

// A ship on Home, in output coordinates.
struct node_ship { double x, y, radius; };

// One Node's windows: sideways offset, opacity, and how far the aperture has
// opened from the ship (0) to the whole output (1).
struct node_layer {
	struct node_tween x, alpha, open;
	struct node_ship ship;
};
static inline struct node_layer node_layer_rest(void) {
	return (struct node_layer){node_tween_rest(0), node_tween_rest(1), node_tween_rest(1), {0, 0, 0}};
}
static inline struct node_layer node_layer_hidden(void) {
	return (struct node_layer){node_tween_rest(0), node_tween_rest(0), node_tween_rest(0), {0, 0, 0}};
}
static inline bool node_layer_done(const struct node_layer *l, int64_t now) {
	return node_tween_done(&l->x, now) && node_tween_done(&l->alpha, now) && node_tween_done(&l->open, now);
}

static inline bool node_motion_deep(bool home, double hud) { return home || hud > .5; }
// Key order picks the side, so the same pair always slips the same way. A
// direction of 0 fades the slip across without moving it.
static inline int node_slip_direction(int from, int to) { return to < from ? -1 : 1; }
static inline double node_slip_reach(int width) { return fmin(NODE_SLIP_MAX, width * .08); }

// Start or redirect one switch. in is NULL when Home arrives and out is NULL
// when Home leaves. Layers already in motion continue from where they are.
static inline void node_motion_start(struct node_tween *hud, struct node_layer *in, struct node_layer *out,
		int64_t now, int direction, double reach) {
	const bool home = in == NULL;
	const bool fresh = in && node_tween_at(&in->alpha, now) < .02;
	if (node_motion_deep(home, node_tween_at(hud, now))) {
		node_tween_go(hud, home, now, 0, NODE_DEPTH_US, strip_ease_in_out);
		if (in) {
			if (fresh) {
				in->x = in->open = node_tween_rest(0);
				in->alpha = node_tween_rest(1);
			} else node_tween_go(&in->alpha, 1, now, 0, NODE_DEPTH_FADE_US, strip_ease_in_out);
			node_tween_go(&in->x, 0, now, 0, NODE_DEPTH_US, strip_ease_in_out);
			node_tween_go(&in->open, 1, now, 0, NODE_DEPTH_US, strip_ease_in_out);
		}
		if (out) {
			node_tween_go(&out->open, 0, now, 0, NODE_DEPTH_US, strip_ease_in_out);
			if (home) {
				node_tween_go(&out->x, 0, now, 0, NODE_DEPTH_US, strip_ease_in_out);
				node_tween_go(&out->alpha, 1, now, 0, NODE_DEPTH_FADE_US, strip_ease_in_out);
			}
		}
		return;
	}
	node_tween_go(hud, 0, now, 0, NODE_SLIP_HUD_US, strip_ease_in_out);
	if (in) {
		if (fresh) {
			in->open = node_tween_rest(1);
			in->x = node_tween_rest(direction * reach);
		}
		node_tween_go(&in->open, 1, now, 0, NODE_SLIP_OPEN_US, strip_ease_in_out);
		node_tween_go(&in->alpha, 1, now, NODE_SLIP_DELAY_US, NODE_SLIP_FADE_US, strip_ease_out);
		node_tween_go(&in->x, 0, now, NODE_SLIP_DELAY_US, NODE_SLIP_IN_US, strip_ease_out);
	}
	if (out) {
		node_tween_go(&out->alpha, 0, now, 0, NODE_SLIP_OUT_US, strip_ease_in);
		node_tween_go(&out->x, -direction * reach, now, 0, NODE_SLIP_OUT_US, strip_ease_in);
	}
}

// The aperture's outer box. Without a ship it opens from the output's center.
static inline struct strip_box node_aperture(struct node_ship ship, int width, int height, double open) {
	double r = ship.radius * .8;
	if (ship.radius <= 0) {
		ship.x = width * .5;
		ship.y = height * .5;
		r = 1;
	}
	return strip_box_mix((struct strip_box){ship.x - r, ship.y - r, 2 * r, 2 * r},
		(struct strip_box){0, 0, width, height}, open);
}
// The contour fades over the last quarter, while app pixels reach the edge.
static inline double node_contour_ink(double open) {
	const double t = (open - .75) / .25;
	return t <= 0 ? 1 : t >= 1 ? 0 : 1 - t;
}

#endif
