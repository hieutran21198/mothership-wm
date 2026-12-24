#include "../strip-motion.h"
#include "../../../internal/wayland/map-frame.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>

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

static void spring(void) {
	assert(strip_spring(0) == 0 && strip_spring(1) == 1);
	// Starts from rest, lands most of the travel by half time, never overshoots.
	assert(strip_spring(.02) < .02);
	assert(strip_spring(.5) > .9);
	for (double t = 0; t < 1; t += .02) {
		assert(strip_spring(t + .02) >= strip_spring(t));
		assert(strip_spring(t) <= 1);
	}
}

static void flight(void) {
	assert(strip_flight_duration(true, 0) == STRIP_RESTORE_MS);
	assert(strip_flight_duration(false, 1) == STRIP_MINIMIZE_MS);
	assert(strip_flight_duration(false, .5) == STRIP_MINIMIZE_MS / 2);
	assert(strip_flight_duration(true, 1) == 0);
	assert(strip_flight_amount(true, .4, 0) == .4);
	assert(strip_flight_amount(true, .4, 1) == 1);
	assert(strip_flight_amount(false, .4, 1) == 0);
	// Both land most of the way early, then settle.
	assert(strip_flight_amount(true, 0, .3) > .6);
	assert(strip_flight_amount(false, 1, .3) < .4);
}

static void stage_switch(void) {
	assert(stage_switch_duration(false, 1) == STAGE_SWITCH_OUT_MS);
	assert(stage_switch_duration(true, 0) == STAGE_SWITCH_IN_MS);
	assert(stage_switch_duration(true, .5) == STAGE_SWITCH_IN_MS / 2);
	assert(stage_switch_amount(false, 1, 0) == 1 && stage_switch_amount(false, 1, 1) == 0);
	assert(stage_switch_amount(true, .3, 0) == .3 && stage_switch_amount(true, .3, 1) == 1);
	// Out starts slowly and ends fast; in starts fast and settles.
	assert(stage_switch_amount(false, 1, .3) > .7);
	assert(stage_switch_amount(true, 0, .3) > .5);
}

// The rail, cards and lane stay consistent across the whole height setting.
static void card_height(void) {
	assert(shell_preview_height(40, 800) == 40 && shell_preview_pitch(40) == 78);
	assert(shell_preview_lane(40) == 55 && shell_preview_rise(40) == 0);
	assert(shell_preview_height(10, 800) == SHELL_PREVIEW_HEIGHT_MIN);
	assert(shell_preview_height(200, 2000) == SHELL_PREVIEW_HEIGHT_MAX);
	// A short output limits growth but never the default.
	assert(shell_preview_height(96, 560) == 70 && shell_preview_height(96, 240) == 40);
	for (int card = SHELL_PREVIEW_HEIGHT_MIN; card <= SHELL_PREVIEW_HEIGHT_MAX; card++) {
		int dock = SHELL_DOCK_HEIGHT + shell_preview_rise(card);
		int bottom = shell_preview_lane(card) - SHELL_PREVIEW_BOTTOM, top = bottom - card;
		int below = dock - bottom;
		assert(top >= 11 && below >= 11 && abs(top - below) <= 1);
		// Standing cards keep the default card's baseline on the rail.
		if (card >= SHELL_PREVIEW_HEIGHT_DEFAULT) assert(top == 11 && below == 11);
	}
}

int main(void) {
	card_height();
	easing();
	progress();
	marker_mode();
	enter_leave();
	spring();
	flight();
	stage_switch();
	return 0;
}
