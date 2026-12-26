package main

import (
	"encoding/json"
	"fmt"
	"strings"

	"mothership-wm/internal/userconfig"
)

const (
	defaultDockGap     = 22
	maxDockGap         = 64
	minPreviewZoom     = 100
	defaultPreviewZoom = 150
	maxPreviewZoom     = 300
	// Keep in step with SHELL_PREVIEW_HEIGHT_* in internal/wayland/map-frame.h.
	minPreviewHeight     = 28
	defaultPreviewHeight = 40
	maxPreviewHeight     = 96
)

type panelConfigPaths struct {
	user, legacyMap, theme, wallpaper string
}

type panelPreferences struct {
	theme             mapTheme
	settings          mapSettings
	wallpaper         wallpaperConfig
	iconSource        string
	wallpaperSource   string
	settingsBase      mapSettings
	usedLegacy        bool
	cursorSize        int
	dockGap           int
	homeGuide         bool
	loadBay           loadBayPrefs
	nodeGuide         bool
	nodeTelemetry     bool
	groupByApp        bool
	frameLoadTotal    bool // a shared frame's scales show all its windows
	nodePreviewZoom   int
	nodePreviewHeight int
	toastMode         int
	defaultNode       bool
	silent            map[string]int // Silent running by Node name or noticeDefault.
	launchOnEntry     map[string]bool
	nightWatch        nightWatchConfig
	windowRules       []windowRule
	musterMode        int
}

func loadPanelPreferences(paths panelConfigPaths, warn func(string, ...any)) panelPreferences {
	// Explicit launch inputs still work for existing setups and dev fixtures,
	// but are never written to the user's preferences.
	theme := loadMapTheme(paths.theme, warn)
	wall := loadWallpaperConfig(paths.wallpaper, warn)
	base := defaultMapSettings()
	p := panelPreferences{
		theme: theme, settings: base, wallpaper: wall, iconSource: paths.theme,
		wallpaperSource: paths.wallpaper, settingsBase: base, cursorSize: userconfig.CursorSizeDefault, dockGap: defaultDockGap, homeGuide: true, nodeGuide: true, nodePreviewZoom: defaultPreviewZoom, nodePreviewHeight: defaultPreviewHeight, defaultNode: true,
		nightWatch: defaultNightWatch(), loadBay: defaultLoadBayPrefs(),
	}
	doc, exists, err := userconfig.Read(paths.user)
	if err != nil {
		warn("user config %q: %v; using defaults and explicit launch inputs", paths.user, err)
		return p
	}
	if !exists {
		// Legacy user overrides apply only before the canonical file exists.
		// Deleting a key from a canonical file must not resurrect a legacy value.
		if paths.legacyMap != "" {
			p.settings, err = loadMapSettings(paths.legacyMap, base)
			if err != nil {
				warn("legacy Center Map settings %q: %v", paths.legacyMap, err)
			} else {
				p.usedLegacy = true
			}
		}
		return p
	}

	p.cursorSize = userconfig.CursorSize(doc)
	p.homeGuide = loadHomeGuide(doc, warn)
	p.loadBay = loadLoadBayPrefs(doc, warn)
	if home, err := doc.Child("home_panel"); err == nil {
		if raw, ok := home["dock_gap"]; ok {
			var gap *int
			if err := json.Unmarshal(raw, &gap); err != nil || gap == nil || *gap < 0 || *gap > maxDockGap {
				warn("home_panel.dock_gap must be an integer between 0 and %d", maxDockGap)
			} else {
				p.dockGap = *gap
			}
		}
	}
	if node, err := doc.Child("node_panel"); err != nil {
		warn("node_panel: %v", err)
	} else {
		for key, dest := range map[string]*bool{"show_keyboard_guide": &p.nodeGuide, "show_telemetry": &p.nodeTelemetry, "group_by_app": &p.groupByApp, "frame_load_total": &p.frameLoadTotal} {
			raw, ok := node[key]
			if !ok {
				continue
			}
			var value *bool
			if err := json.Unmarshal(raw, &value); err != nil || value == nil {
				warn("node_panel.%s must be true or false", key)
			} else {
				*dest = *value
			}
		}
		if raw, ok := node["preview_zoom_percent"]; ok {
			var zoom int
			if err := json.Unmarshal(raw, &zoom); err != nil || zoom < minPreviewZoom || zoom > maxPreviewZoom {
				warn("node_panel.preview_zoom_percent must be an integer between %d and %d", minPreviewZoom, maxPreviewZoom)
			} else {
				p.nodePreviewZoom = zoom
			}
		}
		if raw, ok := node["preview_height"]; ok {
			var height int
			if err := json.Unmarshal(raw, &height); err != nil || height < minPreviewHeight || height > maxPreviewHeight {
				warn("node_panel.preview_height must be an integer between %d and %d", minPreviewHeight, maxPreviewHeight)
			} else {
				p.nodePreviewHeight = height
			}
		}
	}
	p.toastMode = loadToastMode(doc, warn)
	p.silent = loadSilentRunning(doc, warn)
	p.launchOnEntry = loadLaunchOnEntry(doc, warn)
	p.nightWatch = loadNightWatch(doc, warn)
	p.windowRules = loadWindowRules(doc, warn)
	p.musterMode = loadMusterMode(doc, warn)
	if home, err := doc.Child("home"); err != nil {
		warn("home: %v", err)
	} else if raw, ok := home["default_node"]; ok {
		var enabled *bool
		if err := json.Unmarshal(raw, &enabled); err != nil || enabled == nil {
			warn("home.default_node must be true or false")
		} else {
			p.defaultNode = *enabled
		}
	}
	if raw, ok := doc["center_map"]; ok {
		var style rawTheme
		if _, err := doc.Child("center_map"); err != nil {
			warn("center_map: %v", err)
		} else if err := json.Unmarshal(raw, &style); err != nil {
			warn("center_map theme: %v", err)
		} else {
			// The user's camera speed is an override, not the theme speed
			// that the existing Reset button returns to.
			style.PanSpeed = nil
			style.BorderColor = nil // The shell theme owns the fleet bezel.
			p.theme = applyMapTheme(theme, style, warn)
			if style.Icons != nil {
				p.iconSource = paths.user
			}
		}
		var settings rawMapSettings
		if err := json.Unmarshal(raw, &settings); err != nil {
			warn("center_map settings: %v", err)
		} else {
			warnInvalidMapSettings(settings, warn)
			p.settings = applyMapSettings(base, settings)
		}
	}
	if raw, ok := doc["wallpaper"]; ok {
		var patch struct {
			Path            *string `json:"path"`
			Dir             *string `json:"dir"`
			Mode            *string `json:"mode"`
			VideoEnabled    *bool   `json:"video_enabled"`
			Slideshow       *bool   `json:"slideshow"`
			IntervalMinutes *int    `json:"interval_minutes"`
			Order           *string `json:"order"`
		}
		if _, err := doc.Child("wallpaper"); err != nil {
			warn("wallpaper: %v", err)
		} else if err := json.Unmarshal(raw, &patch); err != nil {
			warn("wallpaper: %v", err)
		} else {
			if patch.Path != nil {
				p.wallpaper.Path, p.wallpaperSource = *patch.Path, paths.user
			}
			if patch.Dir != nil {
				p.wallpaper.Dir, p.wallpaperSource = *patch.Dir, paths.user
			}
			if patch.VideoEnabled != nil {
				p.wallpaper.VideoEnabled = patch.VideoEnabled
			}
			if patch.Slideshow != nil {
				p.wallpaper.Slideshow = *patch.Slideshow
			}
			if patch.IntervalMinutes != nil {
				if *patch.IntervalMinutes < minWallpaperInterval || *patch.IntervalMinutes > maxWallpaperInterval {
					warn("wallpaper interval_minutes %d must be between %d and %d", *patch.IntervalMinutes, minWallpaperInterval, maxWallpaperInterval)
				} else {
					p.wallpaper.IntervalMinutes = *patch.IntervalMinutes
				}
			}
			if patch.Order != nil {
				switch *patch.Order {
				case "name", "shuffle":
					p.wallpaper.Order = *patch.Order
				default:
					warn("wallpaper order %q is not name or shuffle", *patch.Order)
				}
			}
			if patch.Mode != nil {
				switch *patch.Mode {
				case "cover", "contain":
					p.wallpaper.Mode = *patch.Mode
				default:
					warn("wallpaper mode %q is not cover or contain", *patch.Mode)
				}
			}
		}
	}
	return p
}

func patchMapSettings(dst userconfig.Object, before, after mapSettings) error {
	for _, field := range []struct {
		key           string
		before, after any
	}{
		{"outer_margin", before.OuterMargin, after.OuterMargin},
		{"inner_padding", before.InnerPadding, after.InnerPadding},
		{"background", before.Background, after.Background},
		{"background_color", before.BackgroundColor, after.BackgroundColor},
		{"fleet_size_percent", before.FleetSize, after.FleetSize},
		{"ship_mode", before.ShipMode, after.ShipMode},
		{"max_fps", before.MaxFPS, after.MaxFPS},
		{"animation", before.Animation, after.Animation},
		{"show_fps", before.ShowFPS, after.ShowFPS},
		{"pan_speed_percent", before.PanSpeedOverride, after.PanSpeedOverride},
		{"tray_corner", before.TrayCorner, after.TrayCorner},
	} {
		if field.before == field.after {
			continue
		}
		if field.key == "pan_speed_percent" && after.PanSpeedOverride == 0 {
			delete(dst, field.key)
		} else if err := dst.Set(field.key, field.after); err != nil {
			return err
		}
	}
	return nil
}

func (p *panelPreferences) saveMap(path string, wanted mapSettings) error {
	if err := validateMapSettings(wanted); err != nil {
		return err
	}
	doc, exists, err := userconfig.Read(path)
	if err != nil {
		return fmt.Errorf("read existing preferences: %w", err)
	}
	center, err := doc.Child("center_map")
	if err != nil {
		return fmt.Errorf("read center_map: %w", err)
	}
	if !exists && p.usedLegacy {
		// A first, explicit Save carries accepted legacy overrides forward.
		// Do not copy defaults or anything from development theme files.
		if err := patchMapSettings(center, p.settingsBase, p.settings); err != nil {
			return err
		}
	}
	if err := patchMapSettings(center, p.settings, wanted); err != nil {
		return err
	}
	if err := doc.Set("center_map", center); err != nil {
		return err
	}
	if err := userconfig.Write(path, doc); err != nil {
		return err
	}
	p.usedLegacy = false
	p.settings = wanted
	return nil
}

func (p *panelPreferences) saveNodePanel(path string, show, telemetry, groupByApp bool, zoom, height int) error {
	if zoom < minPreviewZoom || zoom > maxPreviewZoom {
		return fmt.Errorf("Preview zoom must be between %d%% and %d%%", minPreviewZoom, maxPreviewZoom)
	}
	if height < minPreviewHeight || height > maxPreviewHeight {
		return fmt.Errorf("Preview height must be between %d and %d px", minPreviewHeight, maxPreviewHeight)
	}
	doc, _, err := userconfig.Read(path)
	if err != nil {
		return err
	}
	module, err := doc.Child("node_panel")
	if err != nil {
		return err
	}
	if err := module.Set("show_keyboard_guide", show); err != nil {
		return err
	}
	if err := module.Set("show_telemetry", telemetry); err != nil {
		return err
	}
	if err := module.Set("group_by_app", groupByApp); err != nil {
		return err
	}
	if err := module.Set("preview_zoom_percent", zoom); err != nil {
		return err
	}
	if err := module.Set("preview_height", height); err != nil {
		return err
	}
	if err := doc.Set("node_panel", module); err != nil {
		return err
	}
	if err := userconfig.Write(path, doc); err != nil {
		return err
	}
	p.nodeGuide, p.nodeTelemetry, p.groupByApp, p.nodePreviewZoom, p.nodePreviewHeight = show, telemetry, groupByApp, zoom, height
	return nil
}

// saveFrameLoadTotal keeps the choice made on a window frame.
func (p *panelPreferences) saveFrameLoadTotal(path string, on bool) error {
	p.frameLoadTotal = on
	doc, _, err := userconfig.Read(path)
	if err != nil {
		return err
	}
	module, err := doc.Child("node_panel")
	if err != nil {
		return err
	}
	if err := module.Set("frame_load_total", on); err != nil {
		return err
	}
	if err := doc.Set("node_panel", module); err != nil {
		return err
	}
	return userconfig.Write(path, doc)
}

func patchWallpaperSettings(dst userconfig.Object, before, after wallpaperConfig, hasLaunchBaseline bool) (bool, error) {
	changed := false
	setOrDelete := func(key string, val any, omit bool) error {
		changed = true
		if omit {
			delete(dst, key)
			return nil
		}
		return dst.Set(key, val)
	}
	if before.Path != after.Path {
		if err := setOrDelete("path", after.Path, after.Path == "" && !hasLaunchBaseline); err != nil {
			return false, err
		}
	}
	if before.Dir != after.Dir {
		if err := setOrDelete("dir", after.Dir, after.Dir == ""); err != nil {
			return false, err
		}
	}
	if before.effectiveMode() != after.effectiveMode() {
		if err := setOrDelete("mode", after.effectiveMode(), after.effectiveMode() == "cover" && !hasLaunchBaseline); err != nil {
			return false, err
		}
	}
	if before.allowsVideo() != after.allowsVideo() {
		if err := setOrDelete("video_enabled", after.allowsVideo(), after.allowsVideo() && !hasLaunchBaseline); err != nil {
			return false, err
		}
	}
	if before.Slideshow != after.Slideshow {
		if err := setOrDelete("slideshow", true, !after.Slideshow); err != nil {
			return false, err
		}
	}
	beforeInt, afterInt := before.effectiveInterval(), after.effectiveInterval()
	if !before.Slideshow && before.IntervalMinutes == 0 {
		beforeInt = defaultWallpaperInterval
	}
	if !after.Slideshow {
		afterInt = defaultWallpaperInterval
	}
	if beforeInt != afterInt || (before.IntervalMinutes != 0 && !after.Slideshow) {
		if err := setOrDelete("interval_minutes", afterInt, !after.Slideshow || afterInt == defaultWallpaperInterval); err != nil {
			return false, err
		}
	}
	beforeOrd, afterOrd := before.effectiveOrder(), after.effectiveOrder()
	if !after.Slideshow {
		afterOrd = "name"
	}
	if beforeOrd != afterOrd || (before.Order != "" && !after.Slideshow) {
		if err := setOrDelete("order", afterOrd, !after.Slideshow || afterOrd == "name"); err != nil {
			return false, err
		}
	}
	return changed, nil
}

func (p *panelPreferences) saveWallpaper(path string, wanted wallpaperConfig, launchWallpaper string) error {
	wanted.Mode = wanted.effectiveMode()
	if wanted.Order != "" && wanted.Order != "name" && wanted.Order != "shuffle" {
		return fmt.Errorf("wallpaper order must be name or shuffle")
	}
	if wanted.IntervalMinutes != 0 && (wanted.IntervalMinutes < minWallpaperInterval || wanted.IntervalMinutes > maxWallpaperInterval) {
		return fmt.Errorf("slideshow interval must be between %d and %d minutes", minWallpaperInterval, maxWallpaperInterval)
	}
	if wanted.Slideshow && strings.TrimSpace(wanted.Dir) == "" {
		return fmt.Errorf("choose a wallpaper folder before enabling Slideshow")
	}
	doc, exists, err := userconfig.Read(path)
	if err != nil {
		return fmt.Errorf("read existing preferences: %w", err)
	}
	wall, err := doc.Child("wallpaper")
	if err != nil {
		return fmt.Errorf("read wallpaper: %w", err)
	}
	migrated := false
	if !exists && p.usedLegacy {
		center, _ := doc.Child("center_map")
		if err := patchMapSettings(center, p.settingsBase, p.settings); err != nil {
			return err
		}
		if len(center) != 0 {
			if err := doc.Set("center_map", center); err != nil {
				return err
			}
			migrated = true
		}
	}
	changed, err := patchWallpaperSettings(wall, p.wallpaper, wanted, launchWallpaper != "")
	if err != nil {
		return err
	}
	if changed {
		if len(wall) == 0 {
			delete(doc, "wallpaper")
		} else if err := doc.Set("wallpaper", wall); err != nil {
			return err
		}
	}
	if !exists && !changed && !migrated {
		return nil
	}
	if exists || len(doc) != 0 {
		if err := userconfig.Write(path, doc); err != nil {
			return err
		}
	}
	p.usedLegacy = false
	if !wanted.Slideshow {
		wanted.IntervalMinutes = 0
		wanted.Order = ""
	}
	p.wallpaper = wanted
	if wanted.Path != "" || wanted.Dir != "" || launchWallpaper == "" {
		p.wallpaperSource = path
	}
	return nil
}
