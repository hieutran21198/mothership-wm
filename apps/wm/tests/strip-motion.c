#include "../strip-motion.h"
#include <assert.h>
#include <math.h>

static bool near(double a, double b) { return fabs(a - b) < 1e-3; }

static void easing(void) {
	assert(strip_ease_out(0) == 0 && strip_ease_out(1) == 1);
	assert(strip_ease_in(0) == 0 && strip_ease_in(1) == 1);
	assert(near(strip_ease_in_out(.5), .5));
	// Ease-out leads, ease-in lags.
	assert(strip_ease_out(.3) > .5);
	assert(strip_ease_in(.3) < .3);
	for (double t = 0; t < 1; t += .05) assert(strip_ease_out(t + .05) >= strip_ease_out(t));
}

static void progress(void) {
	assert(strip_progress(100, 200, 400) == 0);
	assert(near(strip_progress(400, 200, 400), .5));
	assert(strip_progress(700, 200, 400) == 1);
	assert(strip_progress(0, 200, 0) == 1);
}

static void marker_mode(void) {
	assert(strip_marker_mode(true, true, 1, 2, true) == STRIP_MARKER_TRAVEL);
	assert(strip_marker_mode(true, true, 4, 1, true) == STRIP_MARKER_TRAVEL);
	assert(strip_marker_mode(true, true, 0, 4, true) == STRIP_MARKER_FADE);
	assert(strip_marker_mode(true, true, 1, 2, false) == STRIP_MARKER_FADE);
	assert(strip_marker_mode(false, true, 1, 2, true) == STRIP_MARKER_STEADY);
	assert(strip_marker_mode(true, false, 1, 2, true) == STRIP_MARKER_STEADY);
	assert(strip_marker_mode(true, true, -1, 2, true) == STRIP_MARKER_STEADY);
}

static void enter_leave(void) {
	const int64_t start = 1000;
	assert(strip_enter_progress(start + STRIP_ENTER_DELAY_MS - 1, start) == 0);
	assert(strip_enter_progress(start + STRIP_ENTER_DELAY_MS + STRIP_ENTER_MS, start) == 1);
	assert(strip_entering(start + 10, start));
	assert(!strip_entering(start + STRIP_ENTER_DELAY_MS + STRIP_ENTER_MS, start));
	assert(!strip_entering(start, 0));
	assert(strip_leave_progress(start, start) == 0);
	assert(strip_leave_progress(start + STRIP_LEAVE_MS, start) == 1);
	struct strip_box a = {0, 10, 66, 30}, b = {78, 10, 73, 32};
	struct strip_box m = strip_box_mix(a, b, .5);
	assert(near(m.x, 39) && near(m.width, 69.5) && near(m.height, 31));
}

int main(void) {
	easing();
	progress();
	marker_mode();
	enter_leave();
	return 0;
}
