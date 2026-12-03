package main

import (
	"strings"
	"testing"
	"time"

	"mothership-wm/internal/domainipc"
	"mothership-wm/internal/transmit"
)

func TestTransmitRowsGroupByNode(t *testing.T) {
	sources := transmit.Parse([]string{
		"Window: Brave — Meet (b)",
		"Monitor: DP-1 Dell U2723QE",
		"Window: btop (x)",
		"Window: Ghostty (g)",
		"Window: Files (f)",
		"Window: Unknown (u)",
	})
	ids := map[string]uint64{"b": 1, "x": 2, "g": 3, "f": 4}
	windows := []domainipc.Window{{ID: 1, Domain: "Ops", AppID: "brave"}, {ID: 2, AppID: "btop"},
		{ID: 3, Domain: "Dev", AppID: "com.mitchellh.ghostty"}, {ID: 4, Domain: "dev2", AppID: "files"}}
	rows := transmitRows(sources, ids, windows)
	var got []string
	for _, r := range rows {
		got = append(got, r.Group+":"+r.Title)
	}
	want := "DISPLAYS:DP-1 Dev:Ghostty dev2:Files Ops:Brave — Meet INBOX:btop INBOX:Unknown"
	if strings.Join(got, " ") != want {
		t.Fatalf("rows %q", strings.Join(got, " "))
	}
	if rows[0].Detail != "Dell U2723QE" || rows[1].App != "com.mitchellh.ghostty" || rows[1].Window != 3 {
		t.Fatalf("row details %+v %+v", rows[0], rows[1])
	}
	if rows[1].Line != "Window: Ghostty (g)" {
		t.Fatalf("the backend's own line must be answered back: %q", rows[1].Line)
	}
}

func TestTransmitWireEscapes(t *testing.T) {
	wire := transmitWire([]transmitRow{{Kind: transmit.Window, Group: "Ops", Title: "a\tb\nc", App: "x"},
		{Kind: transmit.Display, Group: transmitDisplays, Title: "DP-1", Detail: "Dell"}})
	if wire != "w\tOps\ta b c\t\tx\nd\tDISPLAYS\tDP-1\tDell\t\n" {
		t.Fatalf("wire %q", wire)
	}
}

func TestRepeatOfferedOnlyForTheSameRecentSource(t *testing.T) {
	at := time.Date(2026, 12, 2, 22, 0, 0, 0, time.UTC)
	sources := transmit.Parse([]string{"Window: Ghostty (g)", "Window: Brave (b)"})
	if !repeatOffered("Window: Ghostty (g)", at, sources, at.Add(5*time.Second)) {
		t.Fatal("Chromium's follow-up for the same window must not ask again")
	}
	if repeatOffered("Window: Ghostty (g)", at, sources, at.Add(61*time.Second)) {
		t.Fatal("an old choice must not be reused")
	}
	if repeatOffered("Window: Files (f)", at, sources, at.Add(time.Second)) {
		t.Fatal("a source no longer offered must not be reused")
	}
	if repeatOffered("", at, sources, at) {
		t.Fatal("no choice, no reuse")
	}
}
