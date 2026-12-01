package main

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/xml"
	"errors"
	"fmt"
	"image/png"
	"io"
	"io/fs"
	"mothership-wm/themes"
	"os"
	"path/filepath"
	"regexp"
	"strings"
)

var references = regexp.MustCompile(`(?i)url\(\s*["']?([^"')]+?)["']?\s*\)|@import\s+["']([^"']+)["']`)
var roleReference = regexp.MustCompile(`@mht_([A-Za-z0-9_-]+)`)
var comments = regexp.MustCompile(`(?s)/\*.*?\*/`)

const gtkWidgetsImport = "mothership-widgets/mothership-widgets.css"

// Snapshot only pack data. Author tools and unrelated files never get installed.
func snapshot(from, to string) (string, error) {
	root, err := os.OpenRoot(from)
	if err != nil {
		return "", err
	}
	defer root.Close()
	digest := sha256.New()
	total, count := 0, 0
	write := func(path string, data []byte) error {
		total += len(data)
		count++
		if total > 64<<20 || count > 1024 {
			return errors.New("pack exceeds 64 MiB or 1024 files")
		}
		fmt.Fprintf(digest, "%d:%s:%d:", len(path), path, len(data))
		digest.Write(data)
		return os.WriteFile(filepath.Join(to, filepath.FromSlash(path)), data, 0644)
	}
	err = fs.WalkDir(root.FS(), ".", func(path string, e fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if path == "." || path == "gtk-4.0/mothership-palette.css" {
			return nil
		}
		top, _, _ := strings.Cut(path, "/")
		if top != "pack.json" && top != "shell.css" && top != "assets" && top != "gtk-4.0" {
			if e.IsDir() {
				return fs.SkipDir
			}
			return nil
		}
		dest := filepath.Join(to, filepath.FromSlash(path))
		if e.IsDir() {
			return os.MkdirAll(dest, 0755)
		}
		info, err := e.Info()
		if err != nil {
			return err
		}
		if !info.Mode().IsRegular() || info.Size() > 8<<20 {
			return fmt.Errorf("invalid pack file %s", path)
		}
		data, err := root.ReadFile(path)
		if err != nil {
			return err
		}
		return write(path, data)
	})
	if err == nil {
		err = addGTKWidgets(to, write)
	}
	return hex.EncodeToString(digest.Sum(nil)), err
}

func addGTKWidgets(dir string, write func(string, []byte) error) error {
	gtkDir := filepath.Join(dir, "gtk-4.0")
	entry, err := os.ReadFile(filepath.Join(gtkDir, "gtk.css"))
	if errors.Is(err, fs.ErrNotExist) {
		return nil // The required-file check reports this.
	}
	if err != nil {
		return err
	}
	requested := false
	for _, reference := range references.FindAllStringSubmatch(comments.ReplaceAllString(string(entry), ""), -1) {
		if reference[1] == gtkWidgetsImport || reference[2] == gtkWidgetsImport {
			requested = true
			break
		}
	}
	if !requested {
		return nil
	}
	// Local copies stay portable, including packs exported after installation.
	if _, err := os.Stat(filepath.Join(gtkDir, "mothership-widgets")); !errors.Is(err, fs.ErrNotExist) {
		return err
	}
	return fs.WalkDir(themes.GTKWidgets, "gtk-widgets", func(path string, file fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		name := "gtk-4.0/mothership-widgets" + strings.TrimPrefix(path, "gtk-widgets")
		if file.IsDir() {
			return os.MkdirAll(filepath.Join(dir, filepath.FromSlash(name)), 0755)
		}
		data, err := themes.GTKWidgets.ReadFile(path)
		if err != nil {
			return err
		}
		return write(name, data)
	})
}

func check(dir string) (themes.Pack, error) {
	p, err := themes.Load(dir)
	if err != nil {
		return p, err
	}
	if err = p.Legibility(); err != nil {
		return p, err
	}
	// The generated role file lets GTK and shell CSS reference the same source values.
	if err = os.WriteFile(filepath.Join(dir, "gtk-4.0", "mothership-palette.css"), []byte(p.PaletteCSS()), 0644); err != nil {
		return p, err
	}
	var styles []string
	imports := map[string][]string{}
	err = filepath.WalkDir(dir, func(path string, e fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if e.IsDir() {
			return nil
		}
		if strings.HasSuffix(path, ".svg") {
			data, err := os.ReadFile(path)
			if err != nil {
				return err
			}
			dec := xml.NewDecoder(bytes.NewReader(data))
			var doc struct {
				XMLName xml.Name `xml:"svg"`
			}
			if err = dec.Decode(&doc); err != nil {
				return fmt.Errorf("%s: %w", path, err)
			}
			for {
				tok, err := dec.Token()
				if err == io.EOF {
					break
				}
				if err != nil {
					return fmt.Errorf("%s: %w", path, err)
				}
				if _, ok := tok.(xml.StartElement); ok {
					return fmt.Errorf("%s: multiple XML roots", path)
				}
			}
		}
		if strings.HasSuffix(path, ".png") {
			data, err := os.ReadFile(path)
			if err != nil {
				return err
			}
			cfg, err := png.DecodeConfig(bytes.NewReader(data))
			if err != nil || cfg.Width > 8192 || cfg.Height > 8192 || int64(cfg.Width)*int64(cfg.Height) > 16<<20 {
				return fmt.Errorf("invalid or oversized PNG: %s", path)
			}
			if path == filepath.Join(dir, "assets", "wallpaper.png") && (cfg.Width > 4096 || cfg.Height > 4096) {
				return fmt.Errorf("%s: wallpaper exceeds 4096 px", path)
			}
			if _, err = png.Decode(bytes.NewReader(data)); err != nil {
				return fmt.Errorf("%s: %w", path, err)
			}
		}
		if !strings.HasSuffix(path, ".css") {
			return nil
		}
		data, err := os.ReadFile(path)
		if err != nil {
			return err
		}
		css := comments.ReplaceAllString(string(data), "")
		if path == filepath.Join(dir, "gtk-4.0", "gtk.css") && strings.TrimSpace(css) == "" {
			return errors.New("GTK stylesheet contains no rules or imports")
		}
		for _, m := range roleReference.FindAllStringSubmatch(css, -1) {
			if _, ok := p.Shell.Colors[m[1]]; !ok {
				return fmt.Errorf("%s: unknown color %s", path, m[0])
			}
		}
		for _, m := range references.FindAllStringSubmatch(css, -1) {
			ref := m[1]
			if ref == "" {
				ref = m[2]
			}
			if strings.HasPrefix(ref, "resource:///org/gtk/libgtk/") {
				continue
			}
			asset := filepath.Join(filepath.Dir(path), filepath.FromSlash(ref))
			rel, err := filepath.Rel(dir, asset)
			if err != nil || !filepath.IsLocal(rel) || filepath.IsAbs(ref) || strings.ContainsAny(ref, ":\\") {
				return fmt.Errorf("%s: invalid pack reference %q", path, ref)
			}
			if strings.HasSuffix(asset, ".css") {
				imports[path] = append(imports[path], asset)
			}
			info, err := os.Stat(asset)
			if err != nil || !info.Mode().IsRegular() {
				return fmt.Errorf("%s: missing asset %q", path, ref)
			}
		}
		styles = append(styles, path)
		return nil
	})
	if err != nil {
		return p, err
	}
	visiting, done := map[string]bool{}, map[string]bool{}
	var visit func(string) error
	visit = func(path string) error {
		if visiting[path] {
			return fmt.Errorf("cyclic CSS import at %s", path)
		}
		if done[path] {
			return nil
		}
		visiting[path] = true
		for _, link := range imports[path] {
			if err := visit(link); err != nil {
				return err
			}
		}
		delete(visiting, path)
		done[path] = true
		return nil
	}
	for _, path := range styles {
		if err := visit(path); err != nil {
			return p, err
		}
	}
	base := filepath.Join(dir, ".panel-base.css")
	if err = os.WriteFile(base, []byte(p.PanelCSS(100)), 0600); err != nil {
		return p, err
	}
	defer os.Remove(base)
	styles = append(styles, base)
	for _, path := range styles {
		if err = checkCSS(path); err != nil {
			return p, err
		}
	}
	return p, nil
}
