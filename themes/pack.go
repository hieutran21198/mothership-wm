// Package themes reads the same versioned shell appearance in Panel and WM.
package themes

import (
	"bytes"
	_ "embed"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"regexp"
	"strings"
)

//go:embed classic/pack.json
var classicManifest []byte

type Shell struct {
	UI      string            `json:"ui_font"`
	Display string            `json:"display_font"`
	Finish  string            `json:"finish"`
	Colors  map[string]string `json:"colors"`
}
type Pack struct {
	Scheme string `json:"gtk_scheme"`
	Schema int    `json:"schema"`
	ID     string `json:"id"`
	GTK    string `json:"gtk_theme"`
	Shell  Shell  `json:"shell"`
	Dir    string `json:"-"`
}

var Roles = strings.Fields("metal metal_ink well glass text edge member_edge header header_ink active_header active_ink focus accent map_text map_border")
var identifier = regexp.MustCompile(`^[A-Za-z][A-Za-z0-9_-]{0,63}$`)
var fontName = regexp.MustCompile(`^[\pL\pN][\pL\pN _-]{0,79}$`)
var color = regexp.MustCompile(`^#[0-9a-fA-F]{6}$`)

func parse(data []byte) (Pack, error) {
	var p Pack
	dec := json.NewDecoder(bytes.NewReader(data))
	dec.DisallowUnknownFields()
	if err := dec.Decode(&p); err != nil {
		return p, err
	}
	if err := dec.Decode(new(any)); err != io.EOF {
		return p, errors.New("expected one JSON object")
	}
	if p.Schema != 1 {
		return p, fmt.Errorf("unsupported schema %d", p.Schema)
	}
	if !identifier.MatchString(p.ID) || !identifier.MatchString(p.GTK) {
		return p, errors.New("invalid or missing id or gtk_theme")
	}
	if strings.EqualFold(p.GTK, "Default") {
		return p, errors.New("gtk_theme Default is reserved for the Panel base")
	}
	if p.Scheme != "light" && p.Scheme != "dark" {
		return p, errors.New("gtk_scheme must be light or dark")
	}
	for _, font := range []string{p.Shell.UI, p.Shell.Display} {
		if !fontName.MatchString(font) {
			return p, errors.New("invalid shell font family")
		}
	}
	if p.Shell.Finish != "glass" && p.Shell.Finish != "machined" {
		return p, errors.New("shell.finish must be glass or machined")
	}
	for _, key := range Roles {
		if !color.MatchString(p.Shell.Colors[key]) {
			return p, fmt.Errorf("shell.colors.%s requires #RRGGBB", key)
		}
	}
	if len(p.Shell.Colors) != len(Roles) {
		return p, errors.New("unknown shell color role")
	}
	return p, nil
}

func Load(dir string) (Pack, error) {
	var empty Pack
	root, err := os.OpenRoot(dir)
	if err != nil {
		return empty, err
	}
	defer root.Close()
	var p Pack
	for _, name := range []string{"pack.json", "shell.css", "gtk-4.0/gtk.css"} {
		info, err := root.Lstat(name)
		if err != nil {
			return empty, err
		}
		if !info.Mode().IsRegular() || info.Size() == 0 || info.Size() > 1<<20 {
			return empty, fmt.Errorf("%s must be a nonempty regular file of at most 1 MiB", name)
		}
		if name == "pack.json" {
			data, err := root.ReadFile(name)
			if err != nil {
				return empty, err
			}
			p, err = parse(data)
			if err != nil {
				return empty, fmt.Errorf("pack.json: %w", err)
			}
		}
	}
	p.Dir, err = filepath.Abs(dir)
	return p, err
}

func SelectionPath() (string, error) {
	dir, err := os.UserConfigDir()
	return filepath.Join(dir, "mothership-wm", "shell-theme"), err
}

func Selected() (Pack, error) {
	dir := os.Getenv("MOTHERSHIP_THEME_PACK")
	if dir == "" {
		path, err := SelectionPath()
		if err != nil {
			return Pack{}, err
		}
		data, err := os.ReadFile(path)
		if errors.Is(err, os.ErrNotExist) {
			return parse(classicManifest)
		}
		if err != nil {
			return Pack{}, err
		}
		dir = strings.TrimSpace(string(data))
		if !filepath.IsAbs(dir) {
			return Pack{}, fmt.Errorf("invalid pack path in %s", path)
		}
	}
	return Load(dir)
}

// Runtime falls back as a unit so a damaged selection still permits login.
func Classic() Pack {
	p, err := parse(classicManifest)
	if err != nil {
		panic(err)
	}
	return p
}

func Runtime() Pack {
	p, err := Selected()
	if err == nil {
		return p
	}
	fmt.Fprintln(os.Stderr, "mothership: theme:", err, "(using Classic)")
	return Classic()
}

//go:embed panel-base.css
var panelBase string

func (p Pack) PaletteCSS() string {
	var css strings.Builder
	for _, role := range Roles {
		fmt.Fprintf(&css, "@define-color mht_%s %s;\n", role, p.Shell.Colors[role])
	}
	return css.String()
}
func (p Pack) PanelCSS(settingsDuration int) string {
	return p.PaletteCSS() + strings.NewReplacer("{font-family}", p.Shell.UI, "{display-font}", p.Shell.Display, "{settings-duration}", fmt.Sprint(settingsDuration)).Replace(panelBase)
}

//go:embed apply-gtk.sh
var ApplyGTKScript string

//go:embed classic/assets/wallpaper.png
var ClassicWallpaper []byte
