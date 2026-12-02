package themes

import (
	"bytes"
	"os"
	"testing"
)

func TestManifest(t *testing.T) {
	for _, tc := range []struct{ old, new string }{
		{`"schema": 1`, `"schema": 8`}, {`"metal":`, `"meatl":`}, {`"glass"`, `"unsupported"`}, {`"classic"`, `"../classic"`}, {`"Chakra Petch"`, `"invalid; font"`}, {`"gtk_scheme"`, `"unknown_field"`},
	} {
		data := bytes.Replace(classicManifest, []byte(tc.old), []byte(tc.new), 1)
		if bytes.Equal(data, classicManifest) {
			t.Fatalf("fixture missing %s", tc.old)
		}
		if _, err := parse(data); err == nil {
			t.Errorf("accepted %s", tc.new)
		}
	}
	for _, id := range []string{"classic", "atlas"} {
		p, err := Load(id)
		if err != nil || p.ID != id {
			t.Fatal(id, err)
		}
		if err := p.Legibility(); err != nil {
			t.Error(id, err)
		}
		// Roles a pack leaves out still resolve, so every renderer has a value.
		for _, role := range AllRoles() {
			if !color.MatchString(p.Shell.Colors[role]) {
				t.Errorf("%s: role %s has no color", id, role)
			}
		}
	}
	dim := bytes.Replace(classicManifest, []byte(`"text": "#D8EDF8"`), []byte(`"text": "#1A2A36"`), 1)
	if p, err := parse(dim); err != nil || p.Legibility() == nil {
		t.Error("accepted display text that cannot be read on glass", err)
	}
}

func TestShellSelectionRoundTrip(t *testing.T) {
	t.Setenv("XDG_CONFIG_HOME", t.TempDir())
	t.Setenv("MOTHERSHIP_THEME_PACK", "")

	initial, err := Selected()
	if err != nil || initial.Selection() != "classic" {
		t.Fatalf("empty configuration selected %q: %v", initial.Selection(), err)
	}
	atlas, err := Resolve("atlas")
	if err != nil {
		t.Fatal(err)
	}
	installed, err := Load("classic")
	if err != nil {
		t.Fatal(err)
	}
	for _, want := range []Pack{atlas, installed, initial} {
		if err := SaveSelection(want); err != nil {
			t.Fatal(err)
		}
		got, err := Selected()
		if err != nil || got.Selection() != want.Selection() {
			t.Fatalf("saved %q, loaded %q: %v", want.Selection(), got.Selection(), err)
		}
	}

	path, err := SelectionPath()
	if err != nil {
		t.Fatal(err)
	}
	if err := os.Remove(path); err != nil {
		t.Fatal(err)
	}
	if err := os.Mkdir(path, 0700); err != nil {
		t.Fatal(err)
	}
	if err := SaveSelection(atlas); err == nil {
		t.Fatal("saved over a directory")
	}
}
