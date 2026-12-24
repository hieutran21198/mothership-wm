#ifndef MOTHERSHIP_STRIP_MOTION_H
#define MOTHERSHIP_STRIP_MOTION_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

// Node Panel preview tray motion: Baseline shelf, owner-approved
// 2026-12-09 at 2.5x the concept's proposed durations. Flow reorder keeps
// its own 190 ms because it moves the desktop frames on the same frames.
enum {
	STRIP_FOCUS_TRAVEL_MS = 450,
	STRIP_FOCUS_FADE_MS = 375,
	// A longer jump, or one from a clipped card, crossfades instead.
	STRIP_FOCUS_TRAVEL_REACH = 3,
	STRIP_ENTER_OPEN_MS = 475,
	STRIP_ENTER_DELAY_MS = 300,
	STRIP_ENTER_MS = 400,
	STRIP_ENTER_RISE = 6,
	STRIP_LEAVE_MS = 300,
	STRIP_LEAVE_SINK = 4,
	STRIP_CLOSE_MS = 475,
	STRIP_MARKER_LEG = 5,
	// Window motion follows a macOS-like critically damped spring: most of
	// the travel lands early and the rest settles without overshoot.
	// Minimize shrinks the window into its card; restore grows it back.
	STRIP_MINIMIZE_MS = 350,
	STRIP_RESTORE_MS = 350,
	// A minimized window's card parks: once the window has mostly landed, the
	// preview fades out while the app icon moves to the center. Restore
	// starts at once.
	STRIP_PARK_DELAY_MS = 150,
	STRIP_PARK_MS = 250,
	// In Flow the other windows slide to their new places meanwhile.
	FLOW_SHIFT_MS = 350,
	// A resized Stage window glides back to the center of the work area.
	STAGE_RECENTER_MS = 350,
	// Stage switch: the outgoing window gets out of the way quickly, then
	// the incoming one springs up from its card.
	STAGE_SWITCH_OUT_MS = 160,
	STAGE_SWITCH_IN_MS = 350,
};

// CSS-style cubic-bezier(x1, y1, x2, y2) evaluated at progress t.
static inline double strip_bezier(double x1, double y1, double x2, double y2, double t) {
	if (t <= 0) return 0;
	if (t >= 1) return 1;
	double lo = 0, hi = 1, u = t;
	for (int i = 0; i < 28; i++) {
		u = (lo + hi) / 2;
		double x = 3 * (1 - u) * (1 - u) * u * x1 + 3 * (1 - u) * u * u * x2 + u * u * u;
		if (x < t) lo = u;
		else hi = u;
	}
	return 3 * (1 - u) * (1 - u) * u * y1 + 3 * (1 - u) * u * u * y2 + u * u * u;
}
static inline double strip_ease_out(double t) { return strip_bezier(.2, .7, .2, 1, t); }
static inline double strip_ease_in_out(double t) { return strip_bezier(.45, 0, .55, 1, t); }
static inline double strip_ease_in(double t) { return strip_bezier(.4, 0, 1, 1, t); }
// Critically damped spring from rest, scaled to settle exactly at t = 1.
static inline double strip_spring(double t) {
	if (t <= 0) return 0;
	if (t >= 1) return 1;
	const double w = 8, end = 1 - (1 + w) * exp(-w);
	return (1 - (1 + w * t) * exp(-w * t)) / end;
}

// Progress of a transition, clamped to 0..1; before start it is 0.
static inline double strip_progress(int64_t now, int64_t start, int duration) {
	if (duration <= 0 || now >= start + duration) return 1;
	if (now <= start) return 0;
	return (double)(now - start) / duration;
}

enum strip_marker_mode {
	STRIP_MARKER_STEADY,
	STRIP_MARKER_TRAVEL,
	STRIP_MARKER_FADE,
};

// How the focus marker moves to a new card. Without motion or a drawn
// source it is placed at once; a far or clipped source crossfades.
static inline enum strip_marker_mode strip_marker_mode(bool motion, bool drawn,
		int from_slot, int to_slot, bool source_visible) {
	if (!motion || !drawn || from_slot < 0 || to_slot < 0) return STRIP_MARKER_STEADY;
	int reach = from_slot > to_slot ? from_slot - to_slot : to_slot - from_slot;
	if (reach > STRIP_FOCUS_TRAVEL_REACH || !source_visible) return STRIP_MARKER_FADE;
	return STRIP_MARKER_TRAVEL;
}

struct strip_box { double x, y, width, height; };

static inline struct strip_box strip_box_mix(struct strip_box a, struct strip_box b, double t) {
	return (struct strip_box){
		a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
		a.width + (b.width - a.width) * t, a.height + (b.height - a.height) * t,
	};
}

// Card offset and opacity while a new window enters the tray: hidden
// while neighbours open the gap, then fades in and rises to the baseline.
static inline double strip_enter_progress(int64_t now, int64_t start) {
	return strip_ease_out(strip_progress(now, start + STRIP_ENTER_DELAY_MS, STRIP_ENTER_MS));
}
static inline bool strip_entering(int64_t now, int64_t start) {
	return start > 0 && now < start + STRIP_ENTER_DELAY_MS + STRIP_ENTER_MS;
}

// A closed window's card sinks and fades before the gap closes.
static inline double strip_leave_progress(int64_t now, int64_t start) {
	return strip_ease_in(strip_progress(now, start, STRIP_LEAVE_MS));
}

// Window scale between its card (0) and its frame (1) while it minimizes
// or restores. A toggle mid-flight reverses from the drawn amount, over the
// share of the full duration that remains.
static inline int strip_flight_duration(bool restoring, double from) {
	const double target = restoring ? 1 : 0;
	const double reach = from > target ? from - target : target - from;
	return (int)(reach * (restoring ? STRIP_RESTORE_MS : STRIP_MINIMIZE_MS) + .5);
}
static inline double strip_flight_amount(bool restoring, double from, double t) {
	const double target = restoring ? 1 : 0;
	return from + (target - from) * strip_spring(t);
}

// Stage switch scale between card (0) and frame (1). A redirect mid-phase
// continues from the drawn amount over the share of the phase that remains.
static inline int stage_switch_duration(bool incoming, double from) {
	const double reach = incoming ? 1 - from : from;
	return (int)(reach * (incoming ? STAGE_SWITCH_IN_MS : STAGE_SWITCH_OUT_MS) + .5);
}
static inline double stage_switch_amount(bool incoming, double from, double t) {
	if (incoming) return from + (1 - from) * strip_spring(t);
	return from * (1 - strip_ease_in(t));
}

#endif
