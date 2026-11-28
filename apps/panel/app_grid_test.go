//go:build linux

package main

import (
	"testing"
)

func TestGridNeverUsesDesktopActivationOrUnverifiedCommands(t *testing.T) {
	for _, c := range []struct {
		id, exec      string
		dbus, allowed bool
	}{
		{"com.system76.CosmicFiles.desktop", "cosmic-files", false, true},
		{"com.mitchellh.ghostty.desktop", "ghostty", false, true},
		{"com.mitchellh.ghostty.desktop", "ghostty", true, true},
		{"com.mitchellh.ghostty.desktop", "sh", true, false},
		{"com.system76.CosmicTerm.desktop", "cosmic-term", false, true},
		{"com.system76.CosmicTerm.desktop", "cosmic-term", true, false},
		{"org.kde.ark.desktop", "ark", false, true},
		{"org.kde.ark.desktop", "ark", true, false},
		{"brave-browser.desktop", "brave", false, true},
		{"brave-browser.desktop", "brave", true, false},
		{"com.brave.Browser.desktop", "brave", false, true},
		{"btop.desktop", "btop", false, true},
		{"btop.desktop", "sh", false, false},
		{"com.system76.CosmicFiles.desktop", "cosmic-files", true, false},
		{"com.system76.CosmicFiles.desktop", "sh", false, false},
		{"other.desktop", "cosmic-files", false, false},
		{"firefox.desktop", "firefox", false, false},
	} {
		if _, ok := gridLaunchAction(c.id, c.exec, c.dbus); ok != c.allowed {
			t.Fatalf("%+v got %t", c, ok)
		}
	}
}
