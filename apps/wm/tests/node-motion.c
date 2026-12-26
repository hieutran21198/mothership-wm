#include "../node-motion.h"
#include <assert.h>
#include <math.h>

static bool near(double a, double b) { return fabs(a - b) < 1e-6; }
static const struct node_ship ship = {300, 200, 25};

static void depth(void) {
	struct node_tween hud = node_tween_rest(1);
	struct node_layer in = node_layer_hidden();
	node_motion_start(&hud, &in, NULL, 1000, 1, 64);
	// Opens at full opacity from the ship, in place, while the map fades.
	assert(near(node_tween_at(&in.alpha, 1000), 1) && near(node_tween_at(&in.open, 1000), 0));
	assert(near(node_tween_at(&in.x, 100000), 0));
	assert(near(node_tween_at(&in.open, 1000 + NODE_DEPTH_US / 2), .5));
	assert(near(node_tween_at(&hud, 1000 + NODE_DEPTH_US / 2), .5));
	assert(!node_layer_done(&in, NODE_DEPTH_US) && node_layer_done(&in, 1000 + NODE_DEPTH_US));
	assert(near(node_tween_at(&hud, 1000 + NODE_DEPTH_US), 0));

	// Turning back halfway closes from the drawn aperture, not from full size.
	const int64_t turn = 1000 + NODE_DEPTH_US / 2;
	struct node_layer out = in;
	node_motion_start(&hud, NULL, &out, turn, 1, 64);
	assert(near(node_tween_at(&out.open, turn), .5) && near(node_tween_at(&hud, turn), .5));
	assert(near(node_tween_at(&out.open, turn + NODE_DEPTH_US), 0));
	assert(near(node_tween_at(&hud, turn + NODE_DEPTH_US), 1));
	// And forward again resumes from there too.
	const int64_t again = turn + NODE_DEPTH_US / 2;
	const double drawn = node_tween_at(&out.open, again);
	node_motion_start(&hud, &out, NULL, again, 1, 64);
	assert(near(node_tween_at(&out.open, again), drawn));
	assert(near(node_tween_at(&out.open, again + NODE_DEPTH_US), 1));
}

static void slip(void) {
	assert(node_slip_direction(3, 5) == 1 && node_slip_direction(5, 3) == -1);
	assert(near(node_slip_reach(2560), 64) && near(node_slip_reach(500), 40));
	struct node_tween hud = node_tween_rest(0);
	struct node_layer in = node_layer_hidden(), out = node_layer_rest();
	node_motion_start(&hud, &in, &out, 0, 1, 64);
	assert(near(node_tween_at(&in.x, 0), 64) && near(node_tween_at(&in.alpha, 0), 0));
	assert(near(node_tween_at(&in.alpha, NODE_SLIP_DELAY_US), 0));
	assert(near(node_tween_at(&in.open, 0), 1) && near(node_tween_at(&out.open, 0), 1));
	assert(near(node_tween_at(&out.x, NODE_SLIP_OUT_US), -64) && near(node_tween_at(&out.alpha, NODE_SLIP_OUT_US), 0));
	assert(node_layer_done(&in, NODE_DEPTH_US) && near(node_tween_at(&in.x, NODE_DEPTH_US), 0));
	// The desktop never shows only wallpaper between two Nodes.
	for (int64_t t = 0; t <= NODE_DEPTH_US; t += 5000)
		assert(node_tween_at(&in.alpha, t) + node_tween_at(&out.alpha, t) > .75);

	// A second switch redirects the arriving Node from where it is drawn.
	const int64_t turn = 80000;
	const double x = node_tween_at(&in.x, turn), a = node_tween_at(&in.alpha, turn);
	struct node_layer next = node_layer_hidden();
	node_motion_start(&hud, &next, &in, turn, -1, 64);
	assert(near(node_tween_at(&in.x, turn), x) && near(node_tween_at(&in.alpha, turn), a));
	assert(near(node_tween_at(&in.x, turn + NODE_SLIP_OUT_US), 64));
	assert(near(node_tween_at(&next.x, turn), -64));
	// Home from a half-faded Node still closes it into its ship.
	node_motion_start(&hud, NULL, &next, turn + 60000, 1, 64);
	assert(near(node_tween_at(&next.open, turn + 60000 + NODE_DEPTH_US), 0));
	assert(near(node_tween_at(&next.alpha, turn + 60000 + NODE_DEPTH_FADE_US), 1));

	// Without key order the slip fades across and nothing moves.
	hud = node_tween_rest(0);
	in = node_layer_hidden();
	out = node_layer_rest();
	node_motion_start(&hud, &in, &out, 0, 0, 64);
	for (int64_t t = 0; t <= NODE_DEPTH_US; t += 20000)
		assert(near(node_tween_at(&in.x, t), 0) && near(node_tween_at(&out.x, t), 0));
	assert(near(node_tween_at(&in.alpha, NODE_DEPTH_US), 1) && near(node_tween_at(&out.alpha, NODE_DEPTH_US), 0));
}

static void aperture(void) {
	struct strip_box b = node_aperture(ship, 1280, 720, 0);
	assert(near(b.x, 280) && near(b.y, 180) && near(b.width, 40) && near(b.height, 40));
	b = node_aperture(ship, 1280, 720, 1);
	assert(near(b.x, 0) && near(b.y, 0) && near(b.width, 1280) && near(b.height, 720));
	b = node_aperture((struct node_ship){0}, 1280, 720, 0);
	assert(near(b.x, 639) && near(b.y, 359));
	assert(near(node_contour_ink(.5), 1) && near(node_contour_ink(.875), .5) && near(node_contour_ink(1), 0));
	// Square app corners stay inside the cut.
	assert(2 * NODE_INSET >= NODE_CUT);
}

int main(void) {
	depth();
	slip();
	aperture();
	return 0;
}
