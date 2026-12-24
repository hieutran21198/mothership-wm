package main

import (
	"encoding/json"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"mothership-wm/internal/userconfig"
)

func putPreferenceFixture(t *testing.T, path, content string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(path), 0700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
}

func strictPreferenceWarnings(t *testing.T) func(string, ...any) {
	t.Helper()
	return func(fmt string, args ...any) { t.Errorf(fmt, args...) }
}

func TestUserConfigPathSparseAndExplicitValues(t *testing.T) {
	home := t.TempDir()
	path := userconfig.Path(home)
	if want := filepath.Join(home, "config", ".mothership", "config.json"); path != want {
		t.Fatalf("path = %s, want %s", path, want)
	}
	theme := filepath.Join(home, "dev", "theme.json")
	legacy := filepath.Join(home, "xdg", "mothership-wm", "center-map.json")
	wall := filepath.Join(home, "dev", "wall.json")
	putPreferenceFixture(t, theme, `{"opacity":0.7,"font_family":"Monospace","icons":{"Dev":"dev.svg"},"pan_speed_percent":135}`)
	putPreferenceFixture(t, legacy, `{"outer_margin":91,"animation":2,"frosted":true}`)
	putPreferenceFixture(t, wall, `{"path":"dev-wallpaper.png","mode":"cover"}`)
	putPreferenceFixture(t, path, `{
		"center_map":{"opacity":0,"frosted":false,"show_fps":false,"animation":0,"inner_padding":0,"pan_speed_percent":150},
		"wallpaper":{"mode":"contain"}
	}`)
	p := loadPanelPreferences(panelConfigPaths{path, legacy, theme, wall}, strictPreferenceWarnings(t))
	if p.usedLegacy || p.settings.Animation != 0 || p.settings.InnerPadding != 0 || p.settings.Background != "transparent" || p.settings.ShowFPS ||
		p.settings.OuterMargin != defaultMapMargin || p.settings.PanSpeedOverride != 150 ||
		p.theme.FontFamily != "Monospace" || p.theme.PanSpeed != 135 ||
		p.theme.Icons["Dev"] != "dev.svg" || p.iconSource != theme ||
		p.wallpaper.Mode != "contain" || p.wallpaper.Path != "dev-wallpaper.png" || p.wallpaperSource != wall {
		t.Fatalf("unexpected effective configuration: %+v", p)
	}
}

func TestUserConfigFirstSaveRetainsExistingPreferences(t *testing.T) {
	home := t.TempDir()
	paths := panelConfigPaths{
		user: userconfig.Path(home), legacyMap: filepath.Join(home, "old", "center-map.json"),
		theme: filepath.Join(home, "dev", "theme.json"), wallpaper: filepath.Join(home, "dev", "wall.json"),
	}
	legacy := `{"outer_margin":42,"animation":0,"show_fps":true,"pan_speed_percent":160}`
	putPreferenceFixture(t, paths.legacyMap, legacy)
	putPreferenceFixture(t, paths.theme, `{"font_family":"Monospace","border_color":"#123456","icons":{"Dev":"dev.svg"}}`)
	putPreferenceFixture(t, paths.wallpaper, `{"mode":"contain","path":"local.png"}`)
	p := loadPanelPreferences(paths, strictPreferenceWarnings(t))
	if _, err := os.Stat(paths.user); !os.IsNotExist(err) {
		t.Fatalf("startup modified canonical config: %v", err)
	}
	wanted := p.settings
	wanted.InnerPadding = 0
	if err := p.saveMap(paths.user, wanted); err != nil {
		t.Fatal(err)
	}
	again := loadPanelPreferences(paths, strictPreferenceWarnings(t))
	if again.usedLegacy || again.settings != wanted || again.settings.OuterMargin != 42 ||
		again.settings.Animation != 0 || again.settings.PanSpeedOverride != 160 || !again.settings.ShowFPS ||
		again.theme.Icons["Dev"] != "dev.svg" || again.iconSource != paths.theme ||
		again.wallpaper.Mode != "contain" || again.wallpaper.Path != "local.png" || again.wallpaperSource != paths.wallpaper {
		t.Fatalf("transition lost state: %+v", again)
	}
	old, _ := os.ReadFile(paths.legacyMap)
	if string(old) != legacy {
		t.Fatalf("legacy state was changed: %q", old)
	}
	doc, _, err := userconfig.Read(paths.user)
	if err != nil {
		t.Fatal(err)
	}
	center, err := doc.Child("center_map")
	if err != nil || len(center) != 5 || center["border_color"] != nil || doc["wallpaper"] != nil {
		t.Fatalf("Save copied launch defaults or omitted overrides: %v, %v", doc, err)
	}
	again.settings.PanSpeedOverride = 160
	wanted.PanSpeedOverride = 0
	if err := again.saveMap(paths.user, wanted); err != nil {
		t.Fatal(err)
	}
	reset := loadPanelPreferences(paths, strictPreferenceWarnings(t))
	if reset.settings.PanSpeedOverride != 0 || reset.theme.PanSpeed != defaultMapPanSpeed {
		t.Fatalf("reset resurrected legacy speed: %+v", reset)
	}
}

func TestMapSavePatchesOnlyItsChangedKeys(t *testing.T) {
	path := userconfig.Path(t.TempDir())
	putPreferenceFixture(t, path, `{"center_map":{"icons":{"Dev":"icon.svg"},"font_size":19,"frosted":true,"show_fps":true,"border_color":"#ff00ff"},"wallpaper":{"path":"scene.png"},"future_module":{"meaning":7}}`)
	p := loadPanelPreferences(panelConfigPaths{user: path}, strictPreferenceWarnings(t))
	// A separate editor changes the document after this running Panel read it.
	putPreferenceFixture(t, path, `{"center_map":{"icons":{"Dev":"icon.svg"},"font_size":22,"frosted":true,"show_fps":true,"border_color":"#ff00ff"},"wallpaper":{"path":"scene.png"},"future_module":{"meaning":7}}`)
	wanted := p.settings
	wanted.Background, wanted.BackgroundColor, wanted.ShowFPS = "color", "#25364B", false
	wanted.ShipMode, wanted.FleetSize, wanted.MaxFPS = "docked", 120, 30
	if err := p.saveMap(path, wanted); err != nil {
		t.Fatal(err)
	}
	doc, _, err := userconfig.Read(path)
	if err != nil {
		t.Fatal(err)
	}
	center, _ := doc.Child("center_map")
	extra, _ := doc.Child("future_module")
	if string(center["background"]) != `"color"` || string(center["frosted"]) != "true" ||
		string(center["show_fps"]) != "false" {
		t.Fatalf("background compatibility or Show FPS lost: %v", center)
	}
	next := loadPanelPreferences(panelConfigPaths{user: path}, strictPreferenceWarnings(t))
	if next.settings != wanted || next.theme.BorderColor != defaultMapTheme().BorderColor ||
		string(center["border_color"]) != `"#ff00ff"` || next.theme.FontSize != 22 || next.theme.Icons["Dev"] != "icon.svg" || next.iconSource != path ||
		next.wallpaper.Path != "scene.png" || next.wallpaperSource != path || string(extra["meaning"]) != "7" || len(center) != 10 {
		t.Fatalf("Save overwrote unrelated keys: %+v / %v", next, doc)
	}
}

func TestUserConfigInvalidIsNotOverwritten(t *testing.T) {
	for _, broken := range []string{`{"center_map":`, `{"center_map":7}`, `{"center_map":null}`} {
		path := userconfig.Path(t.TempDir())
		putPreferenceFixture(t, path, broken)
		p := loadPanelPreferences(panelConfigPaths{user: path}, func(string, ...any) {})
		if err := p.saveMap(path, p.settings); err == nil {
			t.Fatalf("saved over invalid config %s", broken)
		}
		raw, _ := os.ReadFile(path)
		if string(raw) != broken {
			t.Fatalf("invalid file changed: %q", raw)
		}
	}
	d := t.TempDir()
	path := userconfig.Path(d)
	target := filepath.Join(d, "managed.conf")
	putPreferenceFixture(t, target, "{}")
	if err := os.MkdirAll(filepath.Dir(path), 0700); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(target, path); err != nil {
		t.Fatal(err)
	}
	p := loadPanelPreferences(panelConfigPaths{user: path}, strictPreferenceWarnings(t))
	if err := p.saveMap(path, p.settings); err == nil {
		t.Fatal("Save replaced a managed symlink")
	}
	var after map[string]json.RawMessage
	raw, _ := os.ReadFile(target)
	if len(raw) != 2 || json.Unmarshal(raw, &after) != nil {
		t.Fatalf("managed config modified: %q", raw)
	}
}

func TestDefaultNodePreference(t *testing.T) {
	path := userconfig.Path(t.TempDir())
	paths := panelConfigPaths{user: path}
	if p := loadPanelPreferences(paths, strictPreferenceWarnings(t)); !p.defaultNode {
		t.Fatal("Default Node must be enabled without a user override")
	}
	putPreferenceFixture(t, path, `{"home":{"default_node":false}}`)
	if p := loadPanelPreferences(paths, strictPreferenceWarnings(t)); p.defaultNode {
		t.Fatal("explicit false must disable Default Node")
	}
	putPreferenceFixture(t, path, `{"home":{"default_node":null}}`)
	var warned bool
	p := loadPanelPreferences(paths, func(string, ...any) { warned = true })
	if !warned || !p.defaultNode {
		t.Fatal("invalid override must warn and retain the code default")
	}
}

func TestNodeKeyboardGuideDoesNotChangeHomeGuide(t *testing.T) {
	path := filepath.Join(t.TempDir(), "config.json")
	if err := os.WriteFile(path, []byte(`{"home_panel":{"show_keyboard_guide":false},"node_panel":{"keep":3}}`), 0600); err != nil {
		t.Fatal(err)
	}
	paths := panelConfigPaths{user: path}
	warn := func(f string, a ...any) { t.Fatalf(f, a...) }
	p := loadPanelPreferences(paths, warn)
	if p.homeGuide || !p.nodeGuide || p.nodeTelemetry || p.nodePreviewZoom != defaultPreviewZoom || p.nodeHoverZoom != defaultHoverZoom {
		t.Fatal("wrong guide defaults")
	}
	if err := p.saveNodePanel(path, false, true, 178, 240, defaultPreviewHeight); err != nil {
		t.Fatal(err)
	}
	p = loadPanelPreferences(paths, warn)
	if p.homeGuide || p.nodeGuide || !p.nodeTelemetry || p.nodePreviewZoom != 178 || p.nodeHoverZoom != 240 {
		t.Fatal("wrong saved settings")
	}
	data, err := os.ReadFile(path)
	if err != nil || !strings.Contains(string(data), `"keep": 3`) {
		t.Fatalf("lost sibling settings: %s %v", data, err)
	}
}

func TestNodePreviewZoomBounds(t *testing.T) {
	path := filepath.Join(t.TempDir(), "config.json")
	paths := panelConfigPaths{user: path}
	for _, raw := range []string{"99", "301", "155.5", "null", `"150"`} {
		putPreferenceFixture(t, path, `{"node_panel":{"preview_zoom_percent":`+raw+`}}`)
		var warned bool
		p := loadPanelPreferences(paths, func(string, ...any) { warned = true })
		if !warned || p.nodePreviewZoom != defaultPreviewZoom {
			t.Fatalf("invalid preview zoom %s loaded as %d, warned %v", raw, p.nodePreviewZoom, warned)
		}
	}
	p := panelPreferences{nodePreviewZoom: defaultPreviewZoom}
	for _, zoom := range []int{minPreviewZoom, maxPreviewZoom} {
		if err := p.saveNodePanel(path, true, false, zoom, defaultHoverZoom, defaultPreviewHeight); err != nil {
			t.Fatal(err)
		}
		q := loadPanelPreferences(paths, func(f string, a ...any) { t.Fatalf(f, a...) })
		if q.nodePreviewZoom != zoom {
			t.Fatalf("saved zoom %d loaded as %d", zoom, q.nodePreviewZoom)
		}
	}
	if err := p.saveNodePanel(path, false, true, maxPreviewZoom+1, defaultHoverZoom, defaultPreviewHeight); err == nil {
		t.Fatal("invalid zoom was saved")
	}
	q := loadPanelPreferences(paths, func(f string, a ...any) { t.Fatalf(f, a...) })
	if !q.nodeGuide || q.nodeTelemetry || q.nodePreviewZoom != maxPreviewZoom {
		t.Fatalf("failed save changed settings: guide=%v telemetry=%v zoom=%d", q.nodeGuide, q.nodeTelemetry, q.nodePreviewZoom)
	}
}

func TestNodeHoverZoomBounds(t *testing.T) {
	path := filepath.Join(t.TempDir(), "config.json")
	paths := panelConfigPaths{user: path}
	for _, raw := range []string{"99", "301", "120.5", "null", `"150"`} {
		putPreferenceFixture(t, path, `{"node_panel":{"hover_zoom_percent":`+raw+`}}`)
		var warned bool
		p := loadPanelPreferences(paths, func(string, ...any) { warned = true })
		if !warned || p.nodeHoverZoom != defaultHoverZoom {
			t.Fatalf("invalid hover zoom %s loaded as %d, warned %v", raw, p.nodeHoverZoom, warned)
		}
	}
	p := panelPreferences{}
	for _, zoom := range []int{minHoverZoom, maxHoverZoom} {
		if err := p.saveNodePanel(path, true, false, defaultPreviewZoom, zoom, defaultPreviewHeight); err != nil {
			t.Fatal(err)
		}
		q := loadPanelPreferences(paths, func(f string, a ...any) { t.Fatalf(f, a...) })
		if q.nodeHoverZoom != zoom {
			t.Fatalf("saved hover zoom %d loaded as %d", zoom, q.nodeHoverZoom)
		}
	}
	if err := p.saveNodePanel(path, true, false, defaultPreviewZoom, maxHoverZoom+1, defaultPreviewHeight); err == nil {
		t.Fatal("invalid hover zoom was saved")
	}
}

func TestNodePreviewHeightBounds(t *testing.T) {
	path := filepath.Join(t.TempDir(), "config.json")
	paths := panelConfigPaths{user: path}
	for _, raw := range []string{"27", "97", "40.5", "null", `"40"`} {
		putPreferenceFixture(t, path, `{"node_panel":{"preview_height":`+raw+`}}`)
		var warned bool
		p := loadPanelPreferences(paths, func(string, ...any) { warned = true })
		if !warned || p.nodePreviewHeight != defaultPreviewHeight {
			t.Fatalf("invalid preview height %s loaded as %d, warned %v", raw, p.nodePreviewHeight, warned)
		}
	}
	p := panelPreferences{}
	for _, height := range []int{minPreviewHeight, maxPreviewHeight} {
		if err := p.saveNodePanel(path, true, false, defaultPreviewZoom, defaultHoverZoom, height); err != nil {
			t.Fatal(err)
		}
		q := loadPanelPreferences(paths, func(f string, a ...any) { t.Fatalf(f, a...) })
		if q.nodePreviewHeight != height {
			t.Fatalf("saved preview height %d loaded as %d", height, q.nodePreviewHeight)
		}
	}
	for _, height := range []int{minPreviewHeight - 1, maxPreviewHeight + 1} {
		if err := p.saveNodePanel(path, true, false, defaultPreviewZoom, defaultHoverZoom, height); err == nil {
			t.Fatalf("invalid preview height %d was saved", height)
		}
	}
}
