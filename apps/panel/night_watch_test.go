package main

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"mothership-wm/internal/userconfig"
)

func TestNightWatchDefaultsAndValidation(t *testing.T) {
	var warnings []string
	warn := func(f string, a ...any) { warnings = append(warnings, f) }
	if got := loadNightWatch(userconfig.Object{}, warn); got != defaultNightWatch() || len(warnings) != 0 {
		t.Fatalf("empty config: %+v %v", got, warnings)
	}
	path := filepath.Join(t.TempDir(), "config.json")
	if err := os.WriteFile(path, []byte(`{"night_watch":{"mode":"watch","kelvin":3800,"start":"21:30","end":"06:15"}}`), 0o600); err != nil {
		t.Fatal(err)
	}
	doc, _, err := userconfig.Read(path)
	if err != nil {
		t.Fatal(err)
	}
	want := nightWatchConfig{Mode: nightWatch, Kelvin: 3800, Start: 21*60 + 30, End: 6*60 + 15}
	if got := loadNightWatch(doc, warn); got != want || len(warnings) != 0 {
		t.Fatalf("got %+v, warnings %v", got, warnings)
	}
	if err := os.WriteFile(path, []byte(`{"night_watch":{"mode":"dusk","kelvin":9000,"start":"25:00"}}`), 0o600); err != nil {
		t.Fatal(err)
	}
	doc, _, _ = userconfig.Read(path)
	warnings = nil
	if got := loadNightWatch(doc, warn); got != defaultNightWatch() || len(warnings) != 3 {
		t.Fatalf("invalid values must keep defaults: %+v %v", got, warnings)
	}
}

func TestNightWatchSaveIsSparse(t *testing.T) {
	path := filepath.Join(t.TempDir(), "config.json")
	if err := os.WriteFile(path, []byte(`{"night_watch":{"start":"22:00"},"home":{"default_node":false}}`), 0o600); err != nil {
		t.Fatal(err)
	}
	p := panelPreferences{nightWatch: defaultNightWatch()}
	if err := p.saveNightWatch(path, nightWatch, 4000); err != nil {
		t.Fatal(err)
	}
	data, _ := os.ReadFile(path)
	for _, want := range []string{`"mode": "watch"`, `"kelvin": 4000`, `"start": "22:00"`, `"default_node": false`} {
		if !strings.Contains(string(data), want) {
			t.Fatalf("saved file lacks %s:\n%s", want, data)
		}
	}
	if p.nightWatch.Mode != nightWatch || p.nightWatch.Kelvin != 4000 {
		t.Fatalf("preferences not updated: %+v", p.nightWatch)
	}
	if err := p.saveNightWatch(path, nightOff, nightDefaultKelvin); err != nil {
		t.Fatal(err)
	}
	data, _ = os.ReadFile(path)
	if strings.Contains(string(data), `"mode"`) || strings.Contains(string(data), `"kelvin"`) || !strings.Contains(string(data), `"start": "22:00"`) {
		t.Fatalf("Off with default warmth must drop only those keys:\n%s", data)
	}
	if err := p.saveNightWatch(path, 5, 4000); err == nil {
		t.Fatal("an unknown mode must be refused")
	}
}
