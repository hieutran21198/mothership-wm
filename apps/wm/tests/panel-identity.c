#include "../panel-identity.h"
#include <assert.h>
#include <string.h>

static pid_t feed(struct panel_identity *id, const char *text) {
	return panel_identity_feed(id, text, strlen(text));
}

int main(void) {
	struct panel_identity id = {0};
	assert(feed(&id, "1234\n") == 1234);
	// A replacement Panel arrives on the same pipe; the latest line wins.
	assert(feed(&id, "41\n42\n") == 42);
	// Lines can be split across reads.
	assert(feed(&id, "98") == 0);
	assert(feed(&id, "76\n") == 9876);
	// Invalid lines are ignored and do not reset the current Panel.
	assert(feed(&id, "\n") == 0);
	assert(feed(&id, "-5\n") == 0);
	assert(feed(&id, "0\n") == 0);
	assert(feed(&id, "12a\n") == 0);
	assert(feed(&id, "99999999999999999999999\n") == 0);
	assert(feed(&id, "2147483648\n") == 0);
	assert(feed(&id, "2147483647\n") == 2147483647);
	// The parser recovers after an overlong line.
	assert(feed(&id, "12345678901234567890\n7\n") == 7);
	// The input method's line names Fcitx without replacing the Panel.
	assert(!id.input_method_changed);
	assert(feed(&id, "i555\n") == 0);
	assert(id.input_method == 555 && id.input_method_changed);
	id.input_method_changed = false;
	assert(feed(&id, "i2147483647\n8\n") == 8);
	assert(id.input_method == 2147483647);
	// "i0" withdraws it; malformed input-method lines change nothing.
	id.input_method_changed = false;
	assert(feed(&id, "i\nix1\ni2147483648\n") == 0);
	assert(id.input_method == 2147483647 && !id.input_method_changed);
	assert(feed(&id, "i0\n") == 0);
	assert(id.input_method == 0 && id.input_method_changed);
	// The ScreenCast backend's line names it without touching the Panel or Fcitx.
	id.input_method_changed = false;
	assert(feed(&id, "c4321\n") == 0);
	assert(id.capture == 4321 && id.capture_changed && !id.input_method_changed);
	id.capture_changed = false;
	assert(feed(&id, "cx\nc\n") == 0 && !id.capture_changed);
	assert(feed(&id, "c0\n9\n") == 9);
	assert(id.capture == 0 && id.capture_changed);
	return 0;
}
