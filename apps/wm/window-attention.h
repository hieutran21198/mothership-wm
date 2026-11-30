#ifndef MOTHERSHIP_WINDOW_ATTENTION_H
#define MOTHERSHIP_WINDOW_ATTENTION_H

#include <stdbool.h>
#include <stdint.h>

// The WM keeps one attention flag per live window beside its focus and
// mapping state. These helpers hold the pulse choice and the corner and
// sweep geometry of a marked preview card.
enum { ATTENTION_ROWS=12, ATTENTION_SWEEP_MS=700, ATTENTION_FADE_MS=150 };

struct attention_row { int x, y, width, height; };

enum attention_pulse { ATTENTION_STILL, ATTENTION_PULSE_CARD, ATTENTION_PULSE_OVERFLOW };

// Where the arrival pulse of a new mark plays: across its visible card, on
// +N for a hidden window of the active Node, or nowhere. Motion Off and a
// silent Node keep only the steady mark.
static inline enum attention_pulse attention_pulse_for(bool in_lane, bool card_visible,
		bool motion, bool quiet) {
	if (!in_lane || !motion || quiet) return ATTENTION_STILL;
	return card_visible ? ATTENTION_PULSE_CARD : ATTENTION_PULSE_OVERFLOW;
}

// A solid 45° triangle filling the top-right corner of an x, y, w × h card,
// stacked from rows with equal x and y runs. It scales with the card and
// uses at most ATTENTION_ROWS rows. Returns the row count, 0 when too small.
static inline int attention_corner(int x, int y, int w, int h,
		struct attention_row rows[ATTENTION_ROWS]) {
	const int edge = w < h ? w : h;
	if (edge < 8) return 0;
	int size = (edge * 27 + 50) / 100;
	if (size < 5) size = 5;
	if (size > 48) size = 48;
	const int step = (size + ATTENTION_ROWS - 1) / ATTENTION_ROWS;
	int count = 0;
	for (int top = 0; top < size && count < ATTENTION_ROWS; top += step) {
		const int width = size - top;
		rows[count++] = (struct attention_row){x + w - width, y + top, width,
			size - top < step ? size - top : step};
	}
	return count;
}

// One band crossing the card left to right over ATTENTION_SWEEP_MS. Writes
// the band's horizontal span inside the card and its ink. Returns false once
// the sweep has finished.
static inline bool attention_sweep(int x, int w, int64_t elapsed_ms,
		int *left, int *right, double *ink) {
	if (w <= 0 || elapsed_ms < 0 || elapsed_ms >= ATTENTION_SWEEP_MS) return false;
	const double t = (double)elapsed_ms / ATTENTION_SWEEP_MS;
	const int band = w / 4 < 3 ? 3 : w / 4;
	const int head = x - band + (int)((w + band) * t + .5);
	*left = head < x ? x : head;
	*right = head + band > x + w ? x + w : head + band;
	*ink = 4 * t * (1 - t);
	return true;
}

#endif
