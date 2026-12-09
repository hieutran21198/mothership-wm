package main

import "mothership-wm/internal/domainipc"

// commandKey returns the key that runs a command in the current view, as a
// guide prints it, or "" when it has none. The WM and the Panel's key
// handlers own the bindings; this table only labels them for Slash, so it
// must change with them. Meta + key works in every view, and on Home the
// same key also works bare.
func commandKey(name string, inNode bool, s domainipc.Shortcuts) string {
	meta := func(key string) string {
		if inNode {
			return "Meta + " + key
		}
		return key
	}
	nodes := "2–9"
	if s.NodeKeys == "function" && inNode {
		nodes = "F2–F9"
	}
	switch name {
	case "notices":
		return meta("N")
	case "comms":
		return meta("C")
	case "help":
		return meta("?")
	case "settings":
		if inNode {
			return "Meta + " + s.NodeSettings
		}
		return ","
	case "nodes", "nodes connect":
		return meta(nodes)
	case "screenshot":
		return "Print"
	}
	if inNode {
		switch name {
		case "home":
			return "Meta"
		case "windows close":
			return "Meta + " + s.CloseWindow
		case "windows pin", "windows unpin":
			return "Meta + P"
		case "windows reorder":
			return "Meta + Shift + Arrows"
		case "windows move":
			return "Meta + Shift + " + nodes
		case "windows home":
			return "Meta + Shift + 1"
		case "windows next":
			return "Alt + Tab"
		case "nodes save-loadout":
			return "Meta + S"
		}
		return ""
	}
	switch name {
	case "systems":
		return "D"
	case "missions":
		return "L"
	case "theme":
		return "T"
	case "wallpaper":
		return "B"
	case "settings reload":
		return "R"
	case "arcade":
		return "G"
	}
	return ""
}
