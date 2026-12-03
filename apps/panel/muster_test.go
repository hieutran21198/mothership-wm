package main

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"mothership-wm/internal/domainipc"
	"mothership-wm/internal/userconfig"
)

func musterSnapshot() domainipc.Snapshot {
	return domainipc.Snapshot{
		WMReady: true, Session: "s1", Domains: []string{"Dev", "Mail", "Ops"},
		Selection: domainipc.Selection{State: "acknowledged", Domain: "Ops", Mode: "flow"},
		Windows: []domainipc.Window{
			{ID: 3, Domain: "Dev", Mapped: true, AppID: "com.mitchellh.ghostty"},
			{ID: 5, Domain: "Dev", Mapped: true, AppID: "com.mitchellh.ghostty"},
			{ID: 4, Domain: "Dev", Mapped: true, AppID: "org.gnome.Nautilus"},
			{ID: 6, Domain: "Dev", Mapped: true, AppID: "unknown.thing"},
			{ID: 7, Domain: "Ops", Mapped: true, AppID: "brave-browser"},
			{ID: 8, Domain: "", Mapped: true, AppID: "brave-browser"},
			{ID: 9, Domain: "Ops", Mapped: false, AppID: "brave-browser"},
		},
	}
}

func musterEntry(w domainipc.Window) string {
	switch w.AppID {
	case "com.mitchellh.ghostty":
		return "com.mitchellh.ghostty.desktop"
	case "org.gnome.Nautilus":
		return "org.gnome.Nautilus.desktop"
	case "brave-browser":
		return "brave-browser.desktop"
	}
	return ""
}

func TestBuildMusterKeepsLayoutOrderSizesAndNoIdentity(t *testing.T) {
	geom := map[uint64]musterGeom{
		3: {order: 2, width: 900, height: 600},
		4: {order: 1},
		5: {order: 0},
		7: {order: 1, width: 1200, height: 800},
	}
	roll := buildMuster(musterSnapshot(), musterEntry, geom, map[string]string{"Dev": "flow-vertical"}, 100)
	if roll.Shown != "Ops" || len(roll.Nodes) != 2 {
		t.Fatalf("roll = %+v", roll)
	}
	dev := roll.Nodes[0]
	if dev.Node != "Dev" || dev.Layout != "flow-vertical" || dev.Skipped != 1 {
		t.Fatalf("Dev = %+v", dev)
	}
	got := []string{}
	for _, a := range dev.Apps {
		got = append(got, a.Entry)
	}
	want := "org.gnome.Nautilus.desktop com.mitchellh.ghostty.desktop com.mitchellh.ghostty.desktop"
	if strings.Join(got, " ") != want || dev.Apps[1].Width != 900 {
		t.Fatalf("Dev apps = %+v", dev.Apps)
	}
	if len(roll.Nodes[1].Apps) != 1 {
		t.Fatalf("Ops records only mapped members: %+v", roll.Nodes[1])
	}
	path := filepath.Join(t.TempDir(), "state", musterFile)
	if err := writeMuster(path, roll); err != nil {
		t.Fatal(err)
	}
	info, err := os.Stat(path)
	if err != nil || info.Mode().Perm() != 0o600 {
		t.Fatalf("muster file mode = %v, %v", info, err)
	}
	data, _ := os.ReadFile(path)
	for _, leak := range []string{"ghostty\"", "\"id\"", "title", "unknown.thing", "window"} {
		if strings.Contains(string(data), leak) {
			t.Fatalf("roll stores %q:\n%s", leak, data)
		}
	}
	back, ok, err := readMuster(path)
	if err != nil || !ok || !sameMuster(back, roll) {
		t.Fatalf("read back %+v %v %v", back, ok, err)
	}
}

func TestReadMusterSetsACorruptRollAside(t *testing.T) {
	path := filepath.Join(t.TempDir(), musterFile)
	if err := os.WriteFile(path, []byte(`{"version":9,"nodes":[]}`), 0o600); err != nil {
		t.Fatal(err)
	}
	_, ok, err := readMuster(path)
	if ok || err == nil {
		t.Fatalf("newer roll accepted: %v", err)
	}
	if _, err := os.Stat(path + ".bad"); err != nil {
		t.Fatal("corrupt roll was not set aside")
	}
	if _, ok, err := readMuster(path); ok || err != nil {
		t.Fatalf("missing roll = %v %v", ok, err)
	}
}

func TestCarryMusterKeepsUnmusteredNodesOnly(t *testing.T) {
	prev := musterRoll{Version: 1, Shown: "Ops", Nodes: []musterNode{
		{Node: "Dev", Apps: []musterApp{{Entry: "a.desktop"}}},
		{Node: "Ops", Apps: []musterApp{{Entry: "b.desktop"}}},
		{Node: "Gone", Apps: []musterApp{{Entry: "c.desktop"}}},
	}}
	cur := musterRoll{Version: 1, Nodes: []musterNode{{Node: "Dev", Apps: []musterApp{{Entry: "d.desktop"}}}}}
	out := carryMuster(cur, prev, map[string]bool{"Dev": true}, func(n string) bool { return n != "Gone" })
	if len(out.Nodes) != 2 || out.Nodes[0].Apps[0].Entry != "d.desktop" || out.Nodes[1].Node != "Ops" || out.Shown != "Ops" {
		t.Fatalf("carried = %+v", out)
	}
}

func TestMusterPlanAndSizesMatchByEntryInOrder(t *testing.T) {
	n := musterNode{Node: "Dev", Apps: []musterApp{
		{Entry: "t.desktop", Width: 800, Height: 500},
		{Entry: "f.desktop"},
		{Entry: "t.desktop", Width: 600, Height: 400},
	}}
	if got := musterPlan(n, []string{"t.desktop"}); strings.Join(got, ",") != "f.desktop,t.desktop" {
		t.Fatalf("plan = %v", got)
	}
	members := []loadoutMember{
		{window: domainipc.Window{ID: 10}, entry: "t.desktop"},
		{window: domainipc.Window{ID: 11}, entry: "f.desktop"},
		{window: domainipc.Window{ID: 12}, entry: "t.desktop"},
		{window: domainipc.Window{ID: 13}, entry: ""},
	}
	sizes := musterSizes(n, members)
	if sizes[10].Width != 800 || sizes[12].Width != 600 || len(sizes) != 2 {
		t.Fatalf("sizes = %+v", sizes)
	}
	order := musterOrder(musterRoll{Shown: "B", Nodes: []musterNode{{Node: "A"}, {Node: "B"}, {Node: "C"}}},
		map[string]bool{"A": true, "B": true})
	if len(order) != 2 || order[0].Node != "B" || order[1].Node != "A" {
		t.Fatalf("order = %+v", order)
	}
}

func TestMusterModeIsSparse(t *testing.T) {
	path := filepath.Join(t.TempDir(), "config.json")
	var p panelPreferences
	if err := p.saveMusterMode(path, musterOff); err != nil {
		t.Fatal(err)
	}
	doc, _, _ := userconfig.Read(path)
	if loadMusterMode(doc, t.Errorf) != musterOff {
		t.Fatal("Off was not saved")
	}
	if err := p.saveMusterMode(path, musterAsk); err != nil {
		t.Fatal(err)
	}
	doc, _, _ = userconfig.Read(path)
	if _, ok := doc["muster"]; ok || loadMusterMode(doc, t.Errorf) != musterAsk {
		t.Fatalf("Ask should remove the module: %v", doc)
	}
}
