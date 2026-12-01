// Package themes reads the same versioned shell appearance in Panel and WM.
package themes

import (
	"bytes"
	"embed"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"math"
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
	// Machined finish details. Both default to on.
	Fasteners *bool `json:"fasteners,omitempty"`
	Grain     *bool `json:"grain,omitempty"`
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

// OptionalRoles fall back to a value derived from the required roles, so a
// schema 1 pack written before they existed still loads.
var OptionalRoles = strings.Fields("primary focus_metal ok warn danger link")

// AllRoles lists every color a renderer or stylesheet may use.
func AllRoles() []string { return append(append([]string{}, Roles...), OptionalRoles...) }

func shade(hex string, scale float64) string {
	var r, g, b int
	fmt.Sscanf(hex, "#%02x%02x%02x", &r, &g, &b)
	return fmt.Sprintf("#%02X%02X%02X", int(float64(r)*scale), int(float64(g)*scale), int(float64(b)*scale))
}

func (s *Shell) defaults() {
	for role, value := range map[string]string{
		"primary":     s.Colors["accent"],
		"focus_metal": shade(s.Colors["focus"], .55),
		"ok":          "#76E0AE",
		"warn":        "#F7BE69",
		"danger":      "#FF343E",
		"link":        "#A88CFF",
	} {
		if s.Colors[role] == "" {
			s.Colors[role] = value
		}
	}
}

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
	for _, key := range OptionalRoles {
		if value, ok := p.Shell.Colors[key]; ok && !color.MatchString(value) {
			return p, fmt.Errorf("shell.colors.%s requires #RRGGBB", key)
		}
	}
	p.Shell.defaults()
	if len(p.Shell.Colors) != len(Roles)+len(OptionalRoles) {
		return p, errors.New("unknown shell color role")
	}
	return p, nil
}

func luminance(hex string) float64 {
	var c [3]int
	fmt.Sscanf(hex, "#%02x%02x%02x", &c[0], &c[1], &c[2])
	sum := 0.0
	for i, weight := range []float64{.2126, .7152, .0722} {
		v := float64(c[i]) / 255
		if v <= .03928 {
			v /= 12.92
		} else {
			v = math.Pow((v+.055)/1.055, 2.4)
		}
		sum += weight * v
	}
	return sum
}

// Contrast is the WCAG ratio between two #RRGGBB colors.
func Contrast(a, b string) float64 {
	x, y := luminance(a), luminance(b)
	if x < y {
		x, y = y, x
	}
	return (x + .05) / (y + .05)
}

// Legibility checks the pairs the shell always draws together. A pack that
// fails one would ship unreadable lettering or invisible focus marks.
func (p Pack) Legibility() error {
	c := p.Shell.Colors
	pairs := []struct {
		ink, surface string
		least        float64
	}{
		{"metal_ink", "metal", 4.5}, {"text", "glass", 4.5}, {"accent", "glass", 3},
		{"header_ink", "header", 4.5}, {"active_ink", "active_header", 4.5}, {"focus", "glass", 3},
	}
	if p.Shell.Finish == "machined" {
		// Only this finish draws focus marks and primary keys on metal.
		pairs = append(pairs, struct {
			ink, surface string
			least        float64
		}{"focus_metal", "metal", 3}, struct {
			ink, surface string
			least        float64
		}{"metal_ink", "active_header", 4.5})
	}
	for _, pair := range pairs {
		if got := Contrast(c[pair.ink], c[pair.surface]); got < pair.least {
			return fmt.Errorf("shell.colors.%s on %s has contrast %.1f:1; it needs %.1f:1", pair.ink, pair.surface, got, pair.least)
		}
	}
	return nil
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

// GTKWidgets supplies the shared controls when a pack imports them.
//
//go:embed gtk-widgets
var GTKWidgets embed.FS

func (p Pack) PaletteCSS() string {
	var css strings.Builder
	for _, role := range AllRoles() {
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
