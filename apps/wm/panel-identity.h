#ifndef MOTHERSHIP_PANEL_IDENTITY_H
#define MOTHERSHIP_PANEL_IDENTITY_H

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

// The session launcher writes one newline-terminated PID for each Panel it
// starts, including a replacement. Only the latest Panel is authenticated.
// A line "i<PID>" names the session's input method (Fcitx 5) instead; "i0"
// withdraws it. A line "c<PID>" names the ScreenCast portal backend that may
// bind the capture globals; "c0" withdraws it. Neither changes the Panel.
struct panel_identity {
	char line[16];
	size_t len;
	bool overflow;
	pid_t input_method;
	bool input_method_changed;
	pid_t capture;
	bool capture_changed;
};

// Consume bytes from the identity pipe. Returns the last valid PID that
// ends in data, or 0. A partial line is kept for the next read; an invalid
// line is ignored and leaves the current Panel in place. An input-method
// line updates input_method and sets input_method_changed.
static inline pid_t panel_identity_feed(struct panel_identity *id, const char *data, size_t n) {
	pid_t latest = 0;
	for (size_t i = 0; i < n; i++) {
		if (data[i] != '\n') {
			if (id->len < sizeof(id->line)) id->line[id->len++] = data[i];
			else id->overflow = true;
			continue;
		}
		bool input_method = id->len > 0 && id->line[0] == 'i';
		bool capture = id->len > 0 && id->line[0] == 'c';
		size_t first = input_method || capture ? 1 : 0;
		long pid = 0;
		bool valid = id->len > first && !id->overflow;
		for (size_t j = first; valid && j < id->len; j++) {
			if (id->line[j] < '0' || id->line[j] > '9') valid = false;
			else if ((pid = pid * 10 + (id->line[j] - '0')) > INT_MAX) valid = false;
		}
		if (valid && input_method) {
			id->input_method = (pid_t)pid;
			id->input_method_changed = true;
		} else if (valid && capture) {
			id->capture = (pid_t)pid;
			id->capture_changed = true;
		} else if (valid && pid > 0) latest = (pid_t)pid;
		id->len = 0;
		id->overflow = false;
	}
	return latest;
}

#endif
