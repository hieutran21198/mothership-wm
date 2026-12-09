//go:build linux

package main

import (
	"context"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
	"time"

	"mothership-wm/internal/userconfig"
)

func TestHomePanelFirstSaveMigratesLegacyMap(t *testing.T) {
	root := t.TempDir()
	path := userconfig.Path(root)
	legacy := filepath.Join(root, "old", "center-map.json")
	putPreferenceFixture(t, legacy, `{"animation":0,"outer_margin":74}`)
	paths := panelConfigPaths{user: path, legacyMap: legacy}
	p := loadPanelPreferences(paths, strictPreferenceWarnings(t))
	if !p.usedLegacy {
		t.Fatalf("missing legacy Map preferences: %+v", p)
	}
	off := false
	if err := p.saveHomePreferences(path, nil, &off, nil, nil, nil, nil); err != nil {
		t.Fatal(err)
	}
	next := loadPanelPreferences(paths, strictPreferenceWarnings(t))
	if next.homeGuide || next.settings.Animation != 0 || next.settings.OuterMargin != 74 || next.usedLegacy {
		t.Fatalf("first Save lost module overrides: %+v", next)
	}
	legacyAfter, _ := os.ReadFile(legacy)
	if string(legacyAfter) != `{"animation":0,"outer_margin":74}` {
		t.Fatal("legacy file was changed")
	}
	doc, _, err := userconfig.Read(path)
	if err != nil {
		t.Fatal(err)
	}
	home, _ := doc.Child("home_panel")
	if _, ok := home["width"]; ok {
		t.Fatal("save added the retired width key")
	}
}

func TestHomeKeyboardGuideDefaultAndSave(t *testing.T) {
	path := userconfig.Path(t.TempDir())
	paths := panelConfigPaths{user: path}
	warn := strictPreferenceWarnings(t)
	putPreferenceFixture(t, path, `{"home_panel":{"width":0,"future":true},"center_map":{"show_fps":true}}`)
	p := loadPanelPreferences(paths, warn)
	if !p.homeGuide {
		t.Fatal("missing guide preference must default to on")
	}
	off := false
	if err := p.saveHomePreferences(path, nil, &off, nil, nil, nil, nil); err != nil {
		t.Fatal(err)
	}
	p = loadPanelPreferences(paths, warn)
	if p.homeGuide || !p.settings.ShowFPS {
		t.Fatalf("guide save overwrote other preferences: %+v", p)
	}
	doc, _, err := userconfig.Read(path)
	if err != nil {
		t.Fatal(err)
	}
	home, _ := doc.Child("home_panel")
	if string(home["future"]) != "true" || string(home["width"]) != "0" {
		t.Fatal("guide save overwrote a retired or unknown key")
	}
	on := true
	if err := p.saveHomePreferences(path, nil, &on, nil, nil, nil, nil); err != nil {
		t.Fatal(err)
	}
	if !loadPanelPreferences(paths, warn).homeGuide {
		t.Fatal("guide did not stay on after restart")
	}
}

func TestHomeTelemetryIsDerivedFromRealCounterDeltas(t *testing.T) {
	old := cpuCounters(strings.NewReader("cpu 100 0 50 100 20 0 0 0 19 0\ncpu10 20 0 10 100 0 0 0 0\ncpu2 10 0 20 100 0 0 0 0\n"))
	new := cpuCounters(strings.NewReader("cpu 125 0 75 148 22 0 0 0 19 0\ncpu10 40 0 20 130 0 0 0 0\ncpu2 20 0 30 180 0 0 0 0\n"))
	if cpuPercent(old, new, "cpu") != 50 || cpuPercent(old, new, "cpu2") != 20 || cpuPercent(old, new, "cpu32") != -1 ||
		!reflect.DeepEqual(orderedCPUs(old), []string{"cpu2", "cpu10"}) {
		t.Fatalf("wrong CPU delta: old=%v current=%v", old, new)
	}
	if physical := physicalCPUUsage(old, new, map[string]string{"cpu2": "0/0", "cpu10": "0/0"}); !reflect.DeepEqual(physical, []int{31}) {
		t.Fatalf("siblings must combine deltas in one core bar: %v", physical)
	}
	if used, total, ok := ramUsage(strings.NewReader("MemTotal: 2048 kB\nMemAvailable: 768 kB\n")); !ok || used != 1280 || total != 2048 {
		t.Fatalf("wrong RAM: %d/%d, %v", used, total, ok)
	}
	routes := "vpn 00000000 12345678 0003 0 0 5 00000000\neth1 00000000 12345678 0003 0 0 20 00000000\nwlan0 00000000 12345678 0003 0 0 10 00000000\n"
	if best := bestInterface(strings.NewReader(routes), func(n string) bool { return n != "vpn" }); best != "wlan0" {
		t.Fatalf("route=%q", best)
	}
	t0 := time.Now()
	a := linkCounter{name: "wlan0", at: t0, rx: 800, tx: 200}
	b := linkCounter{name: "wlan0", at: t0.Add(2 * time.Second), rx: 2500800, tx: 200}
	if rx, tx, ok := linkRates(a, b); !ok || rx != 10 || tx != 0 {
		t.Fatalf("wrong rates %.3f/%.3f %v", rx, tx, ok)
	}
	for _, sample := range []linkCounter{
		{name: "other", at: b.at, rx: b.rx, tx: b.tx}, {name: b.name, at: b.at, rx: 0, tx: b.tx},
	} {
		if _, _, ok := linkRates(a, sample); ok {
			t.Fatal("changed/reset interface should require warm-up")
		}
	}
}

func TestHostActionsNeverClaimLockBeforeConfirmation(t *testing.T) {
	for _, c := range []struct {
		name, identity, after, want string
		callLock, wantError         bool
	}{
		{"valid", "1000", "yes", "Host session locked.", true, false},
		{"foreign", "998", "yes", "Lock unavailable", false, true},
		{"still open", "1000", "no", "confirmation unavailable", true, true},
	} {
		t.Run(c.name, func(t *testing.T) {
			ctx, cancel := context.WithTimeout(context.Background(), 20*time.Millisecond)
			defer cancel()
			requested := false
			mock := func(_ context.Context, bin string, args ...string) (string, error) {
				if bin != "loginctl" || args[1] != "self" {
					t.Fatal("unexpected command", bin, args)
				}
				if args[0] == "lock-session" {
					requested = true
					return "", nil
				}
				state := "no"
				if requested {
					state = c.after
				}
				return "User=" + c.identity + "\nType=wayland\nRemote=no\nActive=yes\nLockedHint=" + state, nil
			}
			message, err := lockHost(ctx, "", 1000, mock)
			if (err != nil) != c.wantError {
				t.Fatalf("request result = %v, want error %v", err, c.wantError)
			}
			if err != nil {
				message = err.Error()
			}
			if !strings.Contains(message, c.want) || requested != c.callLock {
				t.Fatalf("%q requested=%v", message, requested)
			}
		})
	}
}

func TestHomeCursorSizeSave(t *testing.T) {
	path := filepath.Join(t.TempDir(), "config.json")
	if err := os.WriteFile(path, []byte("{\"home_panel\":{\"width\":960},\"other\":{\"keep\":true}}"), 0600); err != nil {
		t.Fatal(err)
	}
	p := loadPanelPreferences(panelConfigPaths{user: path}, func(string, ...any) {})
	if p.cursorSize != 24 {
		t.Fatalf("default cursor size %d", p.cursorSize)
	}
	invalid, selected := 65, 48
	if err := p.saveHomePreferences(path, nil, nil, nil, &invalid, nil, nil); err == nil {
		t.Fatal("invalid cursor size accepted")
	}
	if err := p.saveHomePreferences(path, nil, nil, nil, &selected, nil, nil); err != nil {
		t.Fatal(err)
	}
	next := loadPanelPreferences(panelConfigPaths{user: path}, func(string, ...any) {})
	if next.cursorSize != selected {
		t.Fatalf("reloaded cursor %d", next.cursorSize)
	}
	b, err := os.ReadFile(path)
	if err != nil || !strings.Contains(string(b), "\"keep\": true") {
		t.Fatalf("unrelated config changed: %s, %v", b, err)
	}
}

func TestHomePanelGap(t *testing.T) {
	path := filepath.Join(t.TempDir(), "config.json")
	paths := panelConfigPaths{user: path}
	warn := func(message string, args ...any) { t.Errorf(message, args...) }
	p := loadPanelPreferences(paths, warn)
	if p.dockGap != defaultDockGap {
		t.Fatalf("default panel gap = %d", p.dockGap)
	}
	for _, gap := range []int{0, maxDockGap} {
		if err := p.saveHomePreferences(path, nil, nil, nil, nil, &gap, nil); err != nil {
			t.Fatal(err)
		}
		if next := loadPanelPreferences(paths, warn); next.dockGap != gap {
			t.Fatalf("reloaded panel gap = %d, want %d", next.dockGap, gap)
		}
	}
	invalid := maxDockGap + 1
	if err := p.saveHomePreferences(path, nil, nil, nil, nil, &invalid, nil); err == nil {
		t.Fatal("invalid panel gap accepted")
	}
	if next := loadPanelPreferences(paths, warn); next.dockGap != maxDockGap {
		t.Fatalf("invalid save changed the panel gap to %d", next.dockGap)
	}
	if err := os.WriteFile(path, []byte(`{"home_panel":{"dock_gap":null}}`), 0600); err != nil {
		t.Fatal(err)
	}
	warnings := 0
	next := loadPanelPreferences(paths, func(string, ...any) { warnings++ })
	if next.dockGap != defaultDockGap || warnings != 1 {
		t.Fatalf("invalid config gave gap %d with %d warnings", next.dockGap, warnings)
	}
}

func TestLoadBayPrefs(t *testing.T) {
	path := filepath.Join(t.TempDir(), "config.json")
	paths := panelConfigPaths{user: path}
	p := loadPanelPreferences(paths, strictPreferenceWarnings(t))
	if p.loadBay != defaultLoadBayPrefs() || p.loadBay.Pinned {
		t.Fatalf("default Load bay = %+v", p.loadBay)
	}
	want := loadBayPrefs{Pinned: true, MinCPU: 1.5, MinRAM: 0}
	if err := p.saveHomePreferences(path, nil, nil, nil, nil, nil, &want); err != nil {
		t.Fatal(err)
	}
	if next := loadPanelPreferences(paths, strictPreferenceWarnings(t)); next.loadBay != want || !next.homeGuide {
		t.Fatalf("reloaded Load bay = %+v, guide = %v", next.loadBay, next.homeGuide)
	}
	bad := loadBayPrefs{MinCPU: -1, MinRAM: 10}
	if err := p.saveHomePreferences(path, nil, nil, nil, nil, nil, &bad); err == nil {
		t.Fatal("negative CPU threshold accepted")
	}
	if err := os.WriteFile(path, []byte(`{"home_panel":{"pin_load_bay":"yes","load_bay_min_cpu_percent":101,"load_bay_min_ram_mib":2.5}}`), 0600); err != nil {
		t.Fatal(err)
	}
	warnings := 0
	if next := loadPanelPreferences(paths, func(string, ...any) { warnings++ }); next.loadBay != defaultLoadBayPrefs() || warnings != 3 {
		t.Fatalf("invalid config gave %+v with %d warnings", next.loadBay, warnings)
	}
}
