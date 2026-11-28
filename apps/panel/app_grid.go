//go:build linux

package main

import (
	"strings"
)

func validDesktopID(id string) bool {
	return len(id) > len(".desktop") && len(id) <= 240 && strings.HasSuffix(id, ".desktop") &&
		!strings.ContainsAny(id, "/\\\n\r\t\x00")
}

func gridLaunchAction(id, binary string, dbus bool) (appAction, bool) {
	// Ghostty's installed entry opts into activation and single-instance.
	// This one exact adapter deliberately does neither: it invokes our
	// separate already-proven GTK command with single-instance off.
	if id == "com.mitchellh.ghostty.desktop" && binary == "ghostty" {
		return openTerminal, true
	}
	if dbus {
		return 0, false
	}
	switch {
	case id == "com.system76.CosmicFiles.desktop" && binary == "cosmic-files":
		return openFiles, true
	case id == "com.system76.CosmicTerm.desktop" && binary == "cosmic-term":
		return openCosmicTerminal, true
	case id == "org.kde.ark.desktop" && binary == "ark":
		return openArk, true
	case (id == "brave-browser.desktop" || id == "com.brave.Browser.desktop") && binary == "brave":
		return openBrave, true
	case id == "btop.desktop" && binary == "btop":
		return openBtop, true
	default:
		return 0, false
	}
}
