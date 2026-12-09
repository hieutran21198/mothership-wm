#ifndef MOTHERSHIP_STRIP_MOTION_H
#define MOTHERSHIP_STRIP_MOTION_H

#include <stdbool.h>
#include <stdint.h>

// Node Panel preview tray motion: Baseline shelf, owner-approved
// 2026-12-09 at 2.5x the concept's proposed durations. Flow reorder keeps
// its own 190 ms because it moves the desktop frames on the same frames.
enum {
	STRIP_HOVER_RISE_MS = 350,
	STRIP_HOVER_SETTLE_MS = 500,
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

#endif
