package main

import "testing"

func TestPinNoticeBody(t *testing.T) {
	for _, tc := range []struct{ app, title, want string }{
		{"Firefox", "Standup call", "Firefox — Standup call appears beside its ship on Home. Meta + P unpins."},
		{"Ghostty", "  ", "Ghostty appears beside its ship on Home. Meta + P unpins."},
	} {
		if got := pinNoticeBody(tc.app, tc.title); got != tc.want {
			t.Errorf("pinNoticeBody(%q, %q) = %q, want %q", tc.app, tc.title, got, tc.want)
		}
	}
}
