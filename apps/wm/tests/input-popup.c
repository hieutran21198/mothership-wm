#include "../input-popup.h"
#include <assert.h>

static void same(struct input_popup_rect r, int x, int y) {
	assert(r.x == x && r.y == y);
}

int main(void) {
	const struct input_popup_rect output = {0, 0, 1280, 720};
	// Below the caret, aligned with its left edge.
	same(input_popup_place((struct input_popup_rect){100, 200, 2, 18}, 300, 120, output), 100, 218);
	// Near the bottom edge it flips above the caret.
	same(input_popup_place((struct input_popup_rect){100, 680, 2, 18}, 300, 120, output), 100, 560);
	// Near the right edge it slides left to stay inside.
	same(input_popup_place((struct input_popup_rect){1200, 200, 2, 18}, 300, 120, output), 980, 218);
	// Bottom-right corner: flipped and slid.
	same(input_popup_place((struct input_popup_rect){1270, 700, 2, 18}, 300, 120, output), 980, 580);
	// A caret left of or above the output is pulled inside.
	same(input_popup_place((struct input_popup_rect){-40, -30, 2, 18}, 300, 120, output), 0, 0);
	// Too little room either side: stay below, clamped to the bottom.
	same(input_popup_place((struct input_popup_rect){10, 50, 2, 18}, 100, 700, output), 10, 20);
	// Taller than the output: keep the top-left corner visible.
	same(input_popup_place((struct input_popup_rect){10, 50, 2, 18}, 2000, 900, output), 0, 0);
	// An offset output (layout coordinates) keeps the same rules.
	const struct input_popup_rect right = {1280, 0, 960, 540};
	same(input_popup_place((struct input_popup_rect){2200, 500, 2, 18}, 200, 100, right), 2040, 400);
	// Empty caret (no cursor rectangle) still yields a placement inside.
	same(input_popup_place((struct input_popup_rect){0, 0, 0, 0}, 300, 120, output), 0, 0);
	return 0;
}
