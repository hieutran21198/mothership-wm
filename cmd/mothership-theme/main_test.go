//go:build gtk

package main

import (
	"errors"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"mothership-wm/themes"
)

func write(t *testing.T, path, data string) {
	t.Helper()
	if err := os.WriteFile(path, []byte(data), 0644); err != nil {
		t.Fatal(err)
	}
}

func authorPack(t *testing.T) string {
	t.Helper()
	dir := t.TempDir()
	if err := os.Mkdir(filepath.Join(dir, "gtk-4.0"), 0755); err != nil {
		t.Fatal(err)
	}
	b, err := os.ReadFile("../../themes/atlas/pack.json")
	if err != nil {
		t.Fatal(err)
	}
	manifest := strings.NewReplacer(`"atlas"`, `"studio"`, "Mothership-Atlas", "StudioGTK").Replace(string(b))
	write(t, filepath.Join(dir, "pack.json"), manifest)
	write(t, filepath.Join(dir, "shell.css"), "button { color: @mht_focus; }")
	write(t, filepath.Join(dir, "gtk-4.0/gtk.css"), `@import "mothership-palette.css"; button { color: @mht_focus; }`)
	return dir
}

func TestInvalidPacks(t *testing.T) {
	for _, tc := range []struct {
		label, path, content string
		remove, link         bool
	}{
		{"missing shell", "shell.css", "", true, false},
		{"missing GTK", "gtk-4.0/gtk.css", "", true, false},
		{"invalid manifest", "pack.json", `{"schema":7}`, false, false},
		{"malformed shell CSS", "shell.css", "button {broken-property:0;}", false, false},
		{"malformed GTK CSS", "gtk-4.0/gtk.css", "button {broken-property:0;}", false, false},
		{"missing texture", "shell.css", `button {background-image:url("unavailable.png");}`, false, false},
		{"escaping import", "gtk-4.0/gtk.css", `@import "../../external.css";`, false, false},
		{"external asset", "shell.css", `button {background-image:url("https://example.invalid/a.svg");}`, false, false},
		{"symlink", "gtk-4.0/extra.css", "", false, true},
		{"cyclic import", "shell.css", `@import "shell.css";`, false, false},
		{"empty GTK rules", "gtk-4.0/gtk.css", "/* missing */", false, false},
		{"unknown shell role", "shell.css", "button {color:@mht_foucs;}", false, false},
		{"invalid SVG", "gtk-4.0/icon.svg", "<svg><path></svg>", false, false},
		{"invalid PNG", "gtk-4.0/icon.png", "invalid image", false, false},
	} {
		t.Run(tc.label, func(t *testing.T) {
			dir := authorPack(t)
			path := filepath.Join(dir, tc.path)
			switch {
			case tc.remove:
				if err := os.Remove(path); err != nil {
					t.Fatal(err)
				}
			case tc.link:
				if err := os.Symlink("/dev/null", path); err != nil {
					t.Fatal(err)
				}
			default:
				write(t, path, tc.content)
			}
			if err := run("validate", dir); err == nil {
				t.Fatal("validator accepted invalid pack")
			}
		})
	}
}

func TestUserPackLifecycle(t *testing.T) {
	t.Setenv("XDG_CONFIG_HOME", t.TempDir())
	t.Setenv("XDG_DATA_HOME", t.TempDir())
	t.Setenv("MOTHERSHIP_THEME_PACK", "")
	dir := authorPack(t)
	if err := run("validate", dir); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(filepath.Join(dir, "gtk-4.0/mothership-palette.css")); !errors.Is(err, os.ErrNotExist) {
		t.Fatal("validator modified source")
	}
	if err := run("install", dir); err != nil {
		t.Fatal(err)
	}
	selected, err := themes.Selected()
	if err != nil || selected.ID != "classic" {
		t.Fatalf("install changed shell selection: %v %v", selected.ID, err)
	}
	if err = run("select", dir); err != nil {
		t.Fatal(err)
	}
	selected, err = themes.Selected()
	if err != nil || selected.ID != "studio" {
		t.Fatalf("selection: %v %v", selected.ID, err)
	}
	if _, err = os.Stat(filepath.Join(os.Getenv("XDG_CONFIG_HOME"), "gtk-4.0/settings.ini")); !errors.Is(err, os.ErrNotExist) {
		t.Fatal("shell selection changed client settings")
	}
	if err = run("install", selected.Dir); err != nil {
		t.Fatal(err)
	}
	alias := filepath.Join(os.Getenv("XDG_DATA_HOME"), "themes", "StudioGTK")
	got, err := os.Readlink(alias)
	if err != nil || got != selected.Dir {
		t.Fatal("reinstall did not reuse snapshot", got, err)
	}
	if err = os.WriteFile(filepath.Join(dir, "shell.css"), []byte("bad {bad-property:0}"), 0644); err != nil {
		t.Fatal(err)
	}
	if err = run("select", dir); err == nil {
		t.Fatal("selected broken update")
	}
	got, err = os.Readlink(alias)
	if err != nil || got != selected.Dir {
		t.Fatal("broken update changed GTK alias")
	}
	after, err := themes.Selected()
	if err != nil || after.Dir != selected.Dir {
		t.Fatal("broken update changed active pack")
	}
}

func TestExistingGTKNameProtectsBothVariants(t *testing.T) {
	home := t.TempDir()
	t.Setenv("XDG_DATA_HOME", home)
	t.Setenv("XDG_CONFIG_HOME", t.TempDir())
	dir := authorPack(t)
	conflict := filepath.Join(home, "themes", "StudioGTK-Framed")
	if err := os.MkdirAll(conflict, 0755); err != nil {
		t.Fatal(err)
	}
	marker := filepath.Join(conflict, "local")
	write(t, marker, "my existing theme")
	if err := run("install", dir); err == nil {
		t.Fatal("overwrote an unrelated GTK theme")
	}
	if content, err := os.ReadFile(marker); err != nil || string(content) != "my existing theme" {
		t.Fatal("changed existing theme", err)
	}
	if _, err := os.Lstat(filepath.Join(home, "themes", "StudioGTK")); !errors.Is(err, os.ErrNotExist) {
		t.Fatal("published a partial install", err)
	}
}

func TestManagedGTKSettingsRetainShellSelection(t *testing.T) {
	config := t.TempDir()
	t.Setenv("XDG_DATA_HOME", t.TempDir())
	t.Setenv("XDG_CONFIG_HOME", config)
	t.Setenv("MOTHERSHIP_THEME_PACK", "")
	if err := os.Mkdir(filepath.Join(config, "gtk-4.0"), 0755); err != nil {
		t.Fatal(err)
	}
	managed := filepath.Join(config, "managed.ini")
	write(t, managed, "[Settings]\ngtk-theme-name=Existing\n")
	if err := os.Symlink(managed, filepath.Join(config, "gtk-4.0", "settings.ini")); err != nil {
		t.Fatal(err)
	}
	if err := run("apply", authorPack(t)); err == nil {
		t.Fatal("applied over managed settings")
	}
	selected, err := themes.Selected()
	if err != nil || selected.ID != "classic" {
		t.Fatal("failed apply changed shell", err)
	}
	content, err := os.ReadFile(managed)
	if err != nil || !strings.Contains(string(content), "=Existing") {
		t.Fatal("changed managed GTK preference", err)
	}
}
