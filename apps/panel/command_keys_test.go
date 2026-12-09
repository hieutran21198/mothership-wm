package main

import (
	"testing"

	"mothership-wm/internal/domainipc"
)

func TestCommandKeyFollowsTheViewAndTheSavedShortcuts(t *testing.T) {
	saved := domainipc.DefaultShortcuts()
	for _, tc := range []struct {
		name   string
		inNode bool
		want   string
	}{
		{"notices", false, "N"}, {"notices", true, "Meta + N"},
		{"comms", false, "C"}, {"comms", true, "Meta + C"},
		{"help", false, "?"}, {"help", true, "Meta + ?"},
		{"settings", false, ","}, {"settings", true, "Meta + ,"},
		{"nodes connect", false, "2–9"}, {"nodes connect", true, "Meta + 2–9"},
		{"home", false, ""}, {"home", true, "Meta"},
		{"systems", false, "D"}, {"systems", true, ""},
		{"theme", false, "T"}, {"wallpaper", false, "B"}, {"wallpaper next", false, ""}, {"missions", false, "L"}, {"settings reload", false, "R"},
		{"windows close", true, "Meta + Q"}, {"windows close", false, ""},
		{"windows move", true, "Meta + Shift + 2–9"}, {"windows next", true, "Alt + Tab"},
		{"nodes rename", false, ""},
	} {
		if got := commandKey(tc.name, tc.inNode, saved); got != tc.want {
			t.Errorf("commandKey(%q, inNode=%v) = %q, want %q", tc.name, tc.inNode, got, tc.want)
		}
	}
	custom := domainipc.Shortcuts{CloseWindow: "W", NodeSettings: "O", NodeKeys: "function"}
	if got := commandKey("windows close", true, custom); got != "Meta + W" {
		t.Errorf("rebound close = %q", got)
	}
	if got := commandKey("settings", true, custom); got != "Meta + O" {
		t.Errorf("rebound settings = %q", got)
	}
	// The function row replaces the Meta chords; Home keeps its bare digits.
	if in, home := commandKey("nodes connect", true, custom), commandKey("nodes connect", false, custom); in != "Meta + F2–F9" || home != "2–9" {
		t.Errorf("function-row Node keys = %q in a Node, %q on Home", in, home)
	}
	// Every labelled command exists, so a rename cannot leave a stale label.
	for _, spec := range commandRegistry {
		for _, inNode := range []bool{false, true} {
			_ = commandKey(spec.Name, inNode, saved)
		}
	}
	for _, name := range []string{"notices", "comms", "help", "settings", "nodes", "nodes connect", "screenshot", "home", "windows close",
		"windows pin", "windows unpin", "windows reorder", "windows move", "windows home", "windows next", "nodes save-loadout",
		"systems", "missions", "theme", "wallpaper", "settings reload", "arcade"} {
		if _, found := lookupCommand(name); !found {
			t.Errorf("key label names %q, which is not a command", name)
		}
	}
}
