package themes

import (
	_ "embed"
	"fmt"
	"os"
	"path/filepath"
	"strings"
)

//go:embed atlas/pack.json
var atlasManifest []byte

//go:embed atlas/assets/wallpaper.png
var atlasWallpaper []byte

//go:embed atlas/shell.css
var atlasCSS string

//go:embed classic/shell.css
var classicCSS string

func (p Pack) Selection() string {
	if p.Dir != "" {
		return p.Dir
	}
	return p.ID
}

func Resolve(selection string) (Pack, error) {
	switch selection {
	case "classic":
		return Classic(), nil
	case "atlas":
		return parse(atlasManifest)
	default:
		if !filepath.IsAbs(selection) || strings.ContainsAny(selection, "\r\n") {
			return Pack{}, fmt.Errorf("invalid shell theme selection %q", selection)
		}
		return Load(selection)
	}
}

// BundledShell returns the assets that ship inside the binaries. Installed
// packs load their assets from their own directory.
func (p Pack) BundledShell() (css string, wallpaper []byte) {
	if p.ID == "atlas" {
		return atlasCSS, atlasWallpaper
	}
	return classicCSS, ClassicWallpaper
}

func DataHome() (string, error) {
	if d := os.Getenv("XDG_DATA_HOME"); filepath.IsAbs(d) {
		return d, nil
	}
	h, err := os.UserHomeDir()
	return filepath.Join(h, ".local", "share"), err
}

// Catalog keeps the running version visible and chooses the registered
// snapshot for each installed pack. Old retained versions are not extra choices.
func Catalog(current Pack) []Pack {
	atlas, _ := Resolve("atlas")
	packs := []Pack{Classic(), atlas}
	index := map[string]int{"classic": 0, "atlas": 1}
	add := func(p Pack) {
		if i, ok := index[p.ID]; ok {
			packs[i] = p
			return
		}
		index[p.ID] = len(packs)
		packs = append(packs, p)
	}
	home, err := DataHome()
	if err == nil {
		root := filepath.Join(home, "mothership-wm", "packs")
		entries, _ := os.ReadDir(filepath.Join(home, "themes"))
		for _, entry := range entries {
			dir, err := os.Readlink(filepath.Join(home, "themes", entry.Name()))
			if err != nil || filepath.Dir(dir) != root {
				continue
			}
			pack, err := Load(dir)
			if err == nil && pack.GTK == entry.Name() && pack.Legibility() == nil {
				add(pack)
			}
		}
	}
	add(current)
	return packs
}

// SaveSelection commits a plain text locator shared by Panel and WM. Readers
// see either the old or the new selection even when the CLI is in use.
func SaveSelection(pack Pack) error {
	selection := pack.Selection()
	if strings.ContainsAny(selection, "\r\n") {
		return fmt.Errorf("shell theme selection contains a line break")
	}
	path, err := SelectionPath()
	if err != nil {
		return err
	}
	if err = os.MkdirAll(filepath.Dir(path), 0755); err != nil {
		return err
	}
	file, err := os.CreateTemp(filepath.Dir(path), ".shell-theme-*")
	if err != nil {
		return err
	}
	defer os.Remove(file.Name())
	_, writeErr := fmt.Fprintln(file, selection)
	closeErr := file.Close()
	if writeErr != nil {
		return writeErr
	}
	if closeErr != nil {
		return closeErr
	}
	return os.Rename(file.Name(), path)
}
