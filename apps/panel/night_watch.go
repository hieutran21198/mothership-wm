package main

import (
	"encoding/json"
	"fmt"
	"time"

	"mothership-wm/internal/userconfig"
)

// Night watch is a Panel preference applied by the WM as an output gamma
// table. It is stored sparsely as the `night_watch` module of the user
// configuration; Off with the default warmth and watch removes it.
const (
	nightOff = iota
	nightOn
	nightWatch
)

const (
	nightMinKelvin     = 3400
	nightMaxKelvin     = 6500
	nightDefaultKelvin = 4200
	nightDefaultStart  = 20 * 60
	nightDefaultEnd    = 7 * 60
)

var nightModeNames = [...]string{"off", "on", "watch"}

type nightWatchConfig struct {
	Mode       int
	Kelvin     int
	Start, End int // minutes after local midnight
}

func defaultNightWatch() nightWatchConfig {
	return nightWatchConfig{Mode: nightOff, Kelvin: nightDefaultKelvin, Start: nightDefaultStart, End: nightDefaultEnd}
}

func parseClock(s string) (int, bool) {
	t, err := time.Parse("15:04", s)
	if err != nil {
		return 0, false
	}
	return t.Hour()*60 + t.Minute(), true
}

func formatClock(minutes int) string {
	return fmt.Sprintf("%02d:%02d", minutes/60, minutes%60)
}

// loadNightWatch reads `night_watch.mode`, `kelvin`, `start` and `end`.
// An invalid value warns and keeps its default.
func loadNightWatch(doc userconfig.Object, warn func(string, ...any)) nightWatchConfig {
	cfg := defaultNightWatch()
	obj, err := doc.Child("night_watch")
	if err != nil {
		warn("night_watch: %v", err)
		return cfg
	}
	if raw, ok := obj["mode"]; ok {
		var name string
		found := false
		if json.Unmarshal(raw, &name) == nil {
			for i, v := range nightModeNames {
				if v == name {
					cfg.Mode, found = i, true
				}
			}
		}
		if !found {
			warn("night_watch.mode must be off, on or watch")
		}
	}
	if raw, ok := obj["kelvin"]; ok {
		var k int
		if json.Unmarshal(raw, &k) != nil || k < nightMinKelvin || k > nightMaxKelvin {
			warn("night_watch.kelvin must be an integer between %d and %d", nightMinKelvin, nightMaxKelvin)
		} else {
			cfg.Kelvin = k
		}
	}
	for key, dest := range map[string]*int{"start": &cfg.Start, "end": &cfg.End} {
		raw, ok := obj[key]
		if !ok {
			continue
		}
		var s string
		if json.Unmarshal(raw, &s) != nil {
			warn("night_watch.%s must be a time such as 20:00", key)
			continue
		}
		if m, ok := parseClock(s); ok {
			*dest = m
		} else {
			warn("night_watch.%s must be a time such as 20:00", key)
		}
	}
	if cfg.Start == cfg.End {
		warn("night_watch.start and night_watch.end must differ")
		cfg.Start, cfg.End = nightDefaultStart, nightDefaultEnd
	}
	return cfg
}

// saveNightWatch writes the mode and warmth chosen on the board and keeps
// the module sparse: values equal to their defaults are not written.
func (p *panelPreferences) saveNightWatch(path string, mode, kelvin int) error {
	if mode < nightOff || mode > nightWatch {
		return fmt.Errorf("Unknown Night watch mode")
	}
	if kelvin < nightMinKelvin || kelvin > nightMaxKelvin {
		return fmt.Errorf("Night watch warmth must be between %d and %d K", nightMinKelvin, nightMaxKelvin)
	}
	doc, _, err := userconfig.Read(path)
	if err != nil {
		return err
	}
	obj, err := doc.Child("night_watch")
	if err != nil {
		return err
	}
	delete(obj, "mode")
	delete(obj, "kelvin")
	if mode != nightOff {
		if err := obj.Set("mode", nightModeNames[mode]); err != nil {
			return err
		}
	}
	if kelvin != nightDefaultKelvin {
		if err := obj.Set("kelvin", kelvin); err != nil {
			return err
		}
	}
	if len(obj) == 0 {
		delete(doc, "night_watch")
	} else if err := doc.Set("night_watch", obj); err != nil {
		return err
	}
	if err := userconfig.Write(path, doc); err != nil {
		return err
	}
	p.nightWatch.Mode, p.nightWatch.Kelvin = mode, kelvin
	return nil
}
