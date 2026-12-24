#include "../window-attention.h"
#include <assert.h>

static void pulse_choice(void) {
	assert(attention_pulse_for(true, true, true, false) == ATTENTION_PULSE_CARD);
	assert(attention_pulse_for(true, false, true, false) == ATTENTION_PULSE_OVERFLOW);
	// Motion Off and a silent Node keep only the steady mark.
	assert(attention_pulse_for(true, true, false, false) == ATTENTION_STILL);
	assert(attention_pulse_for(true, false, false, false) == ATTENTION_STILL);
	assert(attention_pulse_for(true, true, true, true) == ATTENTION_STILL);
	assert(attention_pulse_for(true, false, true, true) == ATTENTION_STILL);
	// A window outside the active Node is marked without a pulse.
	assert(attention_pulse_for(false, false, true, false) == ATTENTION_STILL);
}

// Every row starts on the 45° edge, ends at the card's right edge and stays
// inside the card; rows tile the triangle's height without gaps.
static void check_corner(int x, int y, int w, int h) {
	struct attention_row rows[ATTENTION_ROWS];
	const int count = attention_corner(x, y, w, h, rows);
	assert(count > 0 && count <= ATTENTION_ROWS);
	const int size = rows[0].width;
	assert(rows[0].y == y && size <= w && size <= h);
	int next = y;
	for (int i = 0; i < count; i++) {
		const struct attention_row r = rows[i];
		assert(r.y == next && r.height > 0);
		assert(r.x + r.width == x + w);
		assert(r.x >= x && r.y + r.height <= y + h);
		assert(r.width == size - (r.y - y));
		next += r.height;
	}
	assert(next == y + size);
}

static void corner_geometry(void) {
	check_corner(10, 20, 66, 46);
	assert(attention_corner(0, 0, 66, 46, (struct attention_row[ATTENTION_ROWS]){0}) == 12);
	// It scales with the card height and uses wider steps when large.
	check_corner(-30, 5, 200, 138);
	check_corner(0, 0, 30, 20);
	struct attention_row rows[ATTENTION_ROWS];
	attention_corner(0, 0, 66, 46, rows);
	const int rest = rows[0].width;
	attention_corner(0, 0, 200, 138, rows);
	assert(rows[0].width > rest && rows[0].width <= 48);
	assert(attention_corner(0, 0, 7, 30, rows) == 0);
}

static void sweep_once(void) {
	int left, right;
	double ink;
	assert(attention_sweep(100, 64, 0, &left, &right, &ink));
	assert(left == 100 && right <= 100 && ink == 0);
	assert(attention_sweep(100, 64, 350, &left, &right, &ink));
	assert(left >= 100 && right <= 164 && right > left && ink > .99);
	for (int64_t ms = 0; ms < ATTENTION_SWEEP_MS; ms += 7) {
		assert(attention_sweep(100, 64, ms, &left, &right, &ink));
		assert(left >= 100 && right <= 164 && ink >= 0 && ink <= 1);
	}
	assert(!attention_sweep(100, 64, ATTENTION_SWEEP_MS, &left, &right, &ink));
	assert(!attention_sweep(100, 64, -1, &left, &right, &ink));
	assert(!attention_sweep(100, 0, 100, &left, &right, &ink));
}

int main(void) {
	pulse_choice();
	corner_geometry();
	sweep_once();
	return 0;
}
