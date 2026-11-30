package main

import (
	"encoding/json"
	"errors"
	"io/fs"
	"slices"

	"mothership-wm/internal/domainipc"
)

const (
	defaultMapMargin    = 24
	defaultMapPadding   = 12
	maxMapMargin        = 96
	maxMapPadding       = 64
	defaultMapAnimation = 1
	minFleetSize        = 50
	defaultFleetSize    = 130
	maxFleetSize        = 150
	defaultMapColor     = "#172531"
	minMapPanSpeed      = 50
	defaultMapPanSpeed  = 100
	maxMapPanSpeed      = 200
)

type mapSettings struct {
	OuterMargin      int    `json:"outer_margin"`
	InnerPadding     int    `json:"inner_padding"`
	Background       string `json:"background"`
	BackgroundColor  string `json:"background_color"`
	FleetSize        int    `json:"fleet_size_percent"`
	ShipMode         string `json:"ship_mode"`
	MaxFPS           int    `json:"max_fps"`
	Animation        int    `json:"animation"`
	ShowFPS          bool   `json:"show_fps,omitempty"`
	PanSpeedOverride int    `json:"pan_speed_percent,omitempty"`
	TrayCorner       string `json:"tray_corner"`
}

// Order matches enum map_tray_corner in map-tray-frame.h.
var mapTrayCorners = [...]string{"top-right", "top-left", "bottom-right", "bottom-left"}

func mapTrayCornerIndex(corner string) int {
	for i, name := range mapTrayCorners {
		if corner == name {
			return i
		}
	}
	return -1
}

// Order matches the native background and ship-mode controls.
var mapBackgrounds = [...]string{"transparent", "blur", "color"}
var mapShipModes = [...]string{"docked", "freely"}
var mapFPSChoices = [...]int{0, 15, 30, 60, 120}

func defaultMapSettings() mapSettings {
	return mapSettings{
		OuterMargin: defaultMapMargin, InnerPadding: defaultMapPadding,
		Background: "blur", BackgroundColor: defaultMapColor, FleetSize: defaultFleetSize,
		ShipMode: "freely", Animation: defaultMapAnimation, TrayCorner: mapTrayCorners[0],
	}
}

func loadMapSettings(path string, base mapSettings) (mapSettings, error) {
	data, err := readLocalAsset(path, 8<<10)
	if errors.Is(err, fs.ErrNotExist) {
		return base, nil
	}
	if err != nil {
		return base, err
	}
	raw, err := domainipc.Decode[rawMapSettings](data)
	if err != nil {
		return base, err
	}
	return applyMapSettings(base, raw), nil
}

type rawMapSettings struct {
	LegacyBorderColor json.RawMessage `json:"border_color"` // Accepted when reading older files.
	OuterMargin       *int            `json:"outer_margin"`
	InnerPadding      *int            `json:"inner_padding"`
	Frosted           *bool           `json:"frosted"`
	Background        json.RawMessage `json:"background"`
	BackgroundColor   json.RawMessage `json:"background_color"`
	FleetSize         json.RawMessage `json:"fleet_size_percent"`
	ShipMode          json.RawMessage `json:"ship_mode"`
	MaxFPS            json.RawMessage `json:"max_fps"`
	Animation         json.RawMessage `json:"animation"`
	ShowFPS           json.RawMessage `json:"show_fps"`
	PanSpeed          json.RawMessage `json:"pan_speed_percent"`
	TrayCorner        json.RawMessage `json:"tray_corner"`
}

func mapTrayCorner(raw json.RawMessage) string {
	var value string
	if json.Unmarshal(raw, &value) == nil && mapTrayCornerIndex(value) >= 0 {
		return value
	}
	return ""
}

func applyMapSettings(base mapSettings, raw rawMapSettings) mapSettings {
	if raw.OuterMargin != nil && *raw.OuterMargin >= 0 && *raw.OuterMargin <= maxMapMargin {
		base.OuterMargin = *raw.OuterMargin
	}
	if raw.InnerPadding != nil && *raw.InnerPadding >= 0 && *raw.InnerPadding <= maxMapPadding {
		base.InnerPadding = *raw.InnerPadding
	}
	if raw.Frosted != nil {
		base.Background = "transparent"
		if *raw.Frosted {
			base.Background = "blur"
		}
	}
	applyMapValue(&base.Background, raw.Background, validMapBackground)
	applyMapValue(&base.BackgroundColor, raw.BackgroundColor, mapColor.MatchString)
	applyMapValue(&base.FleetSize, raw.FleetSize, validFleetSize)
	applyMapValue(&base.ShipMode, raw.ShipMode, validMapShipMode)
	applyMapValue(&base.MaxFPS, raw.MaxFPS, validMapMaxFPS)
	var animation *int
	if json.Unmarshal(raw.Animation, &animation) == nil && animation != nil && validMapAnimation(*animation) {
		base.Animation = *animation
	}
	var showFPS *bool
	if json.Unmarshal(raw.ShowFPS, &showFPS) == nil && showFPS != nil {
		base.ShowFPS = *showFPS
	}
	if v, ok := mapPanSpeed(raw.PanSpeed); ok {
		base.PanSpeedOverride = v
	}
	if corner := mapTrayCorner(raw.TrayCorner); corner != "" {
		base.TrayCorner = corner
	}
	return base
}

func warnInvalidMapSettings(raw rawMapSettings, warn func(string, ...any)) {
	warnMapValue(raw.Background, validMapBackground, warn, "center_map.background must be transparent, blur or color")
	warnMapValue(raw.BackgroundColor, mapColor.MatchString, warn, "center_map.background_color must be #RRGGBB")
	warnMapValue(raw.FleetSize, validFleetSize, warn, "center_map.fleet_size_percent must be an integer from 50 through 150")
	warnMapValue(raw.ShipMode, validMapShipMode, warn, "center_map.ship_mode must be docked or freely")
	warnMapValue(raw.MaxFPS, validMapMaxFPS, warn, "center_map.max_fps must be 0, 15, 30, 60 or 120")
	if raw.OuterMargin != nil && (*raw.OuterMargin < 0 || *raw.OuterMargin > maxMapMargin) {
		warn("center_map.outer_margin must be 0 through %d", maxMapMargin)
	}
	if raw.InnerPadding != nil && (*raw.InnerPadding < 0 || *raw.InnerPadding > maxMapPadding) {
		warn("center_map.inner_padding must be 0 through %d", maxMapPadding)
	}
	if len(raw.Animation) != 0 {
		var animation *int
		if json.Unmarshal(raw.Animation, &animation) != nil || (animation != nil && !validMapAnimation(*animation)) {
			warn("center_map.animation must be 0, 1 or 2")
		}
	}
	if len(raw.ShowFPS) != 0 {
		var enabled *bool
		if json.Unmarshal(raw.ShowFPS, &enabled) != nil {
			warn("center_map.show_fps must be a boolean")
		}
	}
	if _, ok := mapPanSpeed(raw.PanSpeed); !ok && len(raw.PanSpeed) != 0 && string(raw.PanSpeed) != "null" {
		warn("center_map.pan_speed_percent must be an integer %d through %d", minMapPanSpeed, maxMapPanSpeed)
	}
	if len(raw.TrayCorner) != 0 && string(raw.TrayCorner) != "null" && mapTrayCorner(raw.TrayCorner) == "" {
		warn("center_map.tray_corner must be top-right, top-left, bottom-right or bottom-left")
	}
}

func applyMapValue[T any](dst *T, raw json.RawMessage, valid func(T) bool) bool {
	var value *T
	if json.Unmarshal(raw, &value) != nil || value == nil || !valid(*value) {
		return false
	}
	*dst = *value
	return true
}

func warnMapValue[T any](raw json.RawMessage, valid func(T) bool, warn func(string, ...any), message string) {
	var value T
	if len(raw) > 0 && string(raw) != "null" && !applyMapValue(&value, raw, valid) {
		warn("%s", message)
	}
}

func validMapBackground(value string) bool { return slices.Contains(mapBackgrounds[:], value) }
func validMapShipMode(value string) bool   { return slices.Contains(mapShipModes[:], value) }
func validMapMaxFPS(value int) bool        { return slices.Contains(mapFPSChoices[:], value) }
func validFleetSize(value int) bool        { return value >= minFleetSize && value <= maxFleetSize }

func validMapPanSpeed(v int) bool { return v >= minMapPanSpeed && v <= maxMapPanSpeed }

func mapPanSpeed(raw json.RawMessage) (int, bool) {
	var v *int
	if json.Unmarshal(raw, &v) != nil || v == nil || !validMapPanSpeed(*v) {
		return 0, false
	}
	return *v, true
}

func validMapAnimation(value int) bool { return value >= 0 && value <= 2 }

func validateMapSettings(settings mapSettings) error {
	if !validMapBackground(settings.Background) || !mapColor.MatchString(settings.BackgroundColor) ||
		!validFleetSize(settings.FleetSize) || !validMapShipMode(settings.ShipMode) || !validMapMaxFPS(settings.MaxFPS) ||
		settings.OuterMargin < 0 || settings.OuterMargin > maxMapMargin ||
		settings.InnerPadding < 0 || settings.InnerPadding > maxMapPadding ||
		!validMapAnimation(settings.Animation) ||
		mapTrayCornerIndex(settings.TrayCorner) < 0 ||
		(settings.PanSpeedOverride != 0 && !validMapPanSpeed(settings.PanSpeedOverride)) {
		return errors.New("invalid Center Map settings")
	}
	return nil
}
