package main

import (
	"bytes"
	"errors"
	"fmt"
	"image"
	"image/jpeg"
	"image/png"
	"math/rand/v2"
	"os"
	"path/filepath"
	"slices"
	"strings"

	"golang.org/x/image/draw"
	"golang.org/x/image/webp"

	"mothership-wm/internal/domainipc"
	"mothership-wm/themes"
)

var defaultMapWallpaper = themes.ClassicWallpaper

const (
	maxWallpaperPixels       = 4096 * 4096
	maxWallpaperBytes        = 128 << 20
	maxWallpaperCatalog      = 512
	defaultWallpaperInterval = 15
	minWallpaperInterval     = 1
	maxWallpaperInterval     = 1440
)

type wallpaperConfig struct {
	Path            string `json:"path"`
	Dir             string `json:"dir,omitempty"`
	Mode            string `json:"mode"`
	VideoEnabled    *bool  `json:"video_enabled,omitempty"`
	Slideshow       bool   `json:"slideshow,omitempty"`
	IntervalMinutes int    `json:"interval_minutes,omitempty"`
	Order           string `json:"order,omitempty"`
}

func (c wallpaperConfig) allowsVideo() bool {
	return c.VideoEnabled == nil || *c.VideoEnabled
}

func (c wallpaperConfig) effectiveMode() string {
	if c.Mode == "contain" {
		return "contain"
	}
	return "cover"
}

func (c wallpaperConfig) effectiveInterval() int {
	if c.IntervalMinutes >= minWallpaperInterval && c.IntervalMinutes <= maxWallpaperInterval {
		return c.IntervalMinutes
	}
	return defaultWallpaperInterval
}

func (c wallpaperConfig) effectiveOrder() string {
	if c.Order == "shuffle" {
		return "shuffle"
	}
	return "name"
}

func (c wallpaperConfig) playable() wallpaperConfig {
	if !c.allowsVideo() && strings.EqualFold(filepath.Ext(c.Path), ".mp4") {
		c.Path = ""
	}
	return c
}

func (c wallpaperConfig) summary() string {
	mode := "Cover"
	if c.effectiveMode() == "contain" {
		mode = "Contain"
	}
	if c.Slideshow && strings.TrimSpace(c.Dir) != "" {
		order := "Name"
		if c.effectiveOrder() == "shuffle" {
			order = "Shuffle"
		}
		return fmt.Sprintf("Slideshow · %s · %dm (%s, %s)", c.Dir, c.effectiveInterval(), order, mode)
	}
	if strings.TrimSpace(c.Path) == "" {
		return fmt.Sprintf("Pack default (%s)", mode)
	}
	return fmt.Sprintf("Single · %s (%s)", filepath.Base(c.Path), mode)
}

func expandHomePath(p, home string) string {
	p = strings.TrimSpace(p)
	if home == "" {
		return p
	}
	if p == "~" {
		return home
	}
	if strings.HasPrefix(p, "~/") {
		return filepath.Join(home, p[2:])
	}
	return p
}

func contractHomePath(abs, home string, preferTilde bool) string {
	if !preferTilde || home == "" {
		return abs
	}
	cleanHome := filepath.Clean(home)
	cleanAbs := filepath.Clean(abs)
	if cleanAbs == cleanHome {
		return "~"
	}
	prefix := cleanHome + string(filepath.Separator)
	if strings.HasPrefix(cleanAbs, prefix) {
		return "~/" + filepath.ToSlash(strings.TrimPrefix(cleanAbs, prefix))
	}
	return abs
}

func resolveWallpaperAssetPath(configPath, dir, asset, home string) string {
	expanded := expandHomePath(asset, home)
	if filepath.IsAbs(expanded) {
		return expanded
	}
	if configPath != "" {
		beside := filepath.Join(filepath.Dir(configPath), expanded)
		if strings.TrimSpace(dir) == "" {
			return beside
		}
		if _, err := os.Stat(beside); err == nil {
			return beside
		}
	}
	if strings.TrimSpace(dir) != "" {
		resolvedDir := resolveWallpaperDirPath(configPath, dir, home)
		if resolvedDir != "" {
			return filepath.Join(resolvedDir, expanded)
		}
	}
	if configPath != "" {
		return filepath.Join(filepath.Dir(configPath), expanded)
	}
	return expanded
}

func resolveWallpaperDirPath(configPath, rawDir, home string) string {
	d := expandHomePath(rawDir, home)
	if d == "" {
		return ""
	}
	if !filepath.IsAbs(d) && configPath != "" {
		d = filepath.Join(filepath.Dir(configPath), d)
	}
	if abs, err := filepath.Abs(d); err == nil {
		return abs
	}
	return d
}

func defaultWallpaperDir(home string) string {
	if home == "" {
		return ""
	}
	candidates := []string{
		filepath.Join(home, "Pictures", "Wallpapers"),
		filepath.Join(home, "Pictures", "wallpapers"),
		filepath.Join(home, "Pictures"),
	}
	for _, c := range candidates {
		if info, err := os.Stat(c); err == nil && info.IsDir() {
			return contractHomePath(c, home, true)
		}
	}
	return "~/Pictures/Wallpapers"
}

func loadWallpaperConfig(path string, warn func(string, ...any)) wallpaperConfig {
	defaults := wallpaperConfig{Mode: "cover"}
	if path == "" {
		return defaults
	}
	data, err := readLocalAsset(path, 8<<10)
	if err != nil {
		warn("config %q: %v; using bundled wallpaper in cover mode", path, err)
		return defaults
	}
	cfg, err := domainipc.Decode[wallpaperConfig](data)
	if err != nil {
		warn("config %q: %v; using bundled wallpaper in cover mode", path, err)
		return defaults
	}
	if cfg.Mode != "contain" && cfg.Mode != "cover" {
		if cfg.Mode != "" && warn != nil {
			warn("mode %q is not cover or contain; using cover", cfg.Mode)
		}
		cfg.Mode = defaults.Mode
	}
	if cfg.Order != "" && cfg.Order != "name" && cfg.Order != "shuffle" {
		if warn != nil {
			warn("order %q is not name or shuffle; using name", cfg.Order)
		}
		cfg.Order = ""
	}
	if cfg.IntervalMinutes != 0 && (cfg.IntervalMinutes < minWallpaperInterval || cfg.IntervalMinutes > maxWallpaperInterval) {
		if warn != nil {
			warn("interval_minutes %d must be between %d and %d; using %d", cfg.IntervalMinutes, minWallpaperInterval, maxWallpaperInterval, defaultWallpaperInterval)
		}
		cfg.IntervalMinutes = 0
	}
	return cfg
}

func isStaticWallpaperExt(ext string) (string, bool) {
	switch strings.ToLower(ext) {
	case ".png":
		return "PNG", true
	case ".jpg", ".jpeg":
		return "JPG", true
	case ".webp":
		return "WEBP", true
	default:
		return "", false
	}
}

func decodeStaticWallpaperSize(ext string, data []byte) (int, int, error) {
	var (
		cfg image.Config
		err error
	)
	switch strings.ToLower(ext) {
	case ".png":
		cfg, err = png.DecodeConfig(bytes.NewReader(data))
	case ".jpg", ".jpeg":
		cfg, err = jpeg.DecodeConfig(bytes.NewReader(data))
	case ".webp":
		cfg, err = webp.DecodeConfig(bytes.NewReader(data))
	default:
		return 0, 0, errors.New("expected a local .png, .jpg, .jpeg or .webp file")
	}
	return cfg.Width, cfg.Height, err
}

func decodeStaticWallpaper(ext string, data []byte) (image.Image, error) {
	switch strings.ToLower(ext) {
	case ".png":
		return png.Decode(bytes.NewReader(data))
	case ".jpg", ".jpeg":
		return jpeg.Decode(bytes.NewReader(data))
	case ".webp":
		return webp.Decode(bytes.NewReader(data))
	default:
		return nil, errors.New("expected a local .png, .jpg, .jpeg or .webp file")
	}
}

// fitWithin returns the largest size no bigger than maxW x maxH that keeps
// the source aspect ratio, never enlarging the source.
func fitWithin(w, h, maxW, maxH int) (int, int) {
	if w <= maxW && h <= maxH {
		return w, h
	}
	scale := min(float64(maxW)/float64(w), float64(maxH)/float64(h))
	return max(1, int(float64(w)*scale+.5)), max(1, int(float64(h)*scale+.5))
}

// bgraPixels scales src to w x h and returns premultiplied B, G, R, A rows,
// the memory layout of a little-endian Cairo ARGB32 surface.
func bgraPixels(src image.Image, w, h int) []byte {
	dst := image.NewRGBA(image.Rect(0, 0, w, h))
	if src.Bounds().Dx() == w && src.Bounds().Dy() == h {
		draw.Draw(dst, dst.Bounds(), src, src.Bounds().Min, draw.Src)
	} else {
		draw.ApproxBiLinear.Scale(dst, dst.Bounds(), src, src.Bounds(), draw.Src, nil)
	}
	px := dst.Pix
	for i := 0; i+3 < len(px); i += 4 {
		px[i], px[i+2] = px[i+2], px[i]
	}
	return px
}

// The video decoder streams from a regular local file rather than loading its
// bytes into the GTK process or resolving a network URI.
func videoWallpaperPath(configPath, asset string) (string, bool, error) {
	home, _ := os.UserHomeDir()
	return videoWallpaperPathWithDir(configPath, "", asset, home)
}

func videoWallpaperPathWithDir(configPath, dir, asset, home string) (string, bool, error) {
	if !strings.EqualFold(filepath.Ext(asset), ".mp4") {
		return "", false, nil
	}
	if strings.Contains(asset, "://") {
		return "", true, fmt.Errorf("expected a local MP4 file")
	}
	resolved := resolveWallpaperAssetPath(configPath, dir, asset, home)
	path, err := filepath.Abs(resolved)
	if err != nil {
		return "", true, err
	}
	info, err := os.Stat(path)
	if err != nil {
		return "", true, err
	}
	if !info.Mode().IsRegular() {
		return "", true, fmt.Errorf("expected a regular MP4 file")
	}
	return path, true, nil
}

func readWallpaper(configPath, asset string) ([]byte, error) {
	home, _ := os.UserHomeDir()
	return readWallpaperWithDir(configPath, "", asset, home)
}

func readWallpaperWithDir(configPath, dir, asset, home string) ([]byte, error) {
	if asset == "" {
		return defaultMapWallpaper, nil
	}
	ext := filepath.Ext(asset)
	if strings.Contains(asset, "://") {
		return nil, fmt.Errorf("expected a local .png, .jpg, .jpeg or .webp file")
	}
	if _, ok := isStaticWallpaperExt(ext); !ok {
		return nil, fmt.Errorf("expected a local .png, .jpg, .jpeg or .webp file")
	}
	resolved := resolveWallpaperAssetPath(configPath, dir, asset, home)
	data, err := readLocalAsset(resolved, maxWallpaperBytes)
	if err != nil {
		return nil, err
	}
	w, h, err := decodeStaticWallpaperSize(ext, data)
	if err != nil {
		return nil, err
	}
	if w <= 0 || h <= 0 || w > 4096 || h > 4096 || uint64(w)*uint64(h) > maxWallpaperPixels {
		return nil, fmt.Errorf("wallpaper exceeds the supported pixel size")
	}
	return data, nil
}

type wallpaperEntry struct {
	Name      string
	AbsPath   string
	SavedPath string
	Kind      string
	Video     bool
}

func scanWallpaperDir(configPath, rawDir, home string) ([]wallpaperEntry, error) {
	trimmed := strings.TrimSpace(rawDir)
	if trimmed == "" {
		return nil, errors.New("choose or enter a wallpaper folder")
	}
	if strings.Contains(trimmed, "://") {
		return nil, errors.New("expected a local wallpaper folder")
	}
	dirPath := resolveWallpaperDirPath(configPath, trimmed, home)
	info, err := os.Stat(dirPath)
	if err != nil {
		if os.IsNotExist(err) {
			return nil, fmt.Errorf("folder %q does not exist", trimmed)
		}
		return nil, fmt.Errorf("cannot read folder %q: %w", trimmed, err)
	}
	if !info.IsDir() {
		return nil, fmt.Errorf("%q is not a directory", trimmed)
	}
	dirents, err := os.ReadDir(dirPath)
	if err != nil {
		return nil, fmt.Errorf("cannot list folder %q: %w", trimmed, err)
	}
	preferTilde := strings.HasPrefix(trimmed, "~")
	var out []wallpaperEntry
	for _, de := range dirents {
		name := de.Name()
		if strings.HasPrefix(name, ".") || de.IsDir() {
			continue
		}
		ext := filepath.Ext(name)
		kind, isImg := isStaticWallpaperExt(ext)
		isVid := strings.EqualFold(ext, ".mp4")
		if !isImg && !isVid {
			continue
		}
		if isVid {
			kind = "MP4"
		}
		abs := filepath.Join(dirPath, name)
		st, err := os.Stat(abs)
		if err != nil || !st.Mode().IsRegular() || st.Size() == 0 || (isImg && st.Size() > maxWallpaperBytes) {
			continue
		}
		out = append(out, wallpaperEntry{
			Name:      name,
			AbsPath:   abs,
			SavedPath: contractHomePath(abs, home, preferTilde),
			Kind:      kind,
			Video:     isVid,
		})
	}
	slices.SortFunc(out, func(a, b wallpaperEntry) int {
		la, lb := strings.ToLower(a.Name), strings.ToLower(b.Name)
		if la != lb {
			return strings.Compare(la, lb)
		}
		return strings.Compare(a.Name, b.Name)
	})
	if len(out) > maxWallpaperCatalog {
		out = out[:maxWallpaperCatalog]
	}
	return out, nil
}

// wallpaperDeck drives deterministic Name rotation or no-immediate-repeat
// Fisher-Yates Shuffle cycles across eligible folder assets.
type wallpaperDeck struct {
	eligible []wallpaperEntry
	order    string
	perm     []int
	pos      int
	history  []int
	rng      func(int) int
}

func newWallpaperDeck(entries []wallpaperEntry, allowsVideo bool, order, currentAbs string, rng func(int) int) *wallpaperDeck {
	if rng == nil {
		rng = rand.IntN
	}
	var eligible []wallpaperEntry
	for _, e := range entries {
		if e.Video && !allowsVideo {
			continue
		}
		eligible = append(eligible, e)
	}
	d := &wallpaperDeck{
		eligible: eligible,
		order:    order,
		rng:      rng,
	}
	if len(eligible) == 0 {
		return d
	}
	cur := -1
	for i, e := range eligible {
		if currentAbs != "" && (e.AbsPath == currentAbs || e.SavedPath == currentAbs || e.Name == filepath.Base(currentAbs)) {
			cur = i
			break
		}
	}
	n := len(eligible)
	d.perm = make([]int, n)
	for i := range n {
		d.perm[i] = i
	}
	if order == "shuffle" {
		d.shuffleCycle(cur, true)
	} else if cur >= 0 {
		d.pos = cur
	}
	return d
}

func (d *wallpaperDeck) shuffleCycle(anchor int, startWithAnchor bool) {
	n := len(d.perm)
	for i := n - 1; i > 0; i-- {
		j := d.rng(i + 1)
		d.perm[i], d.perm[j] = d.perm[j], d.perm[i]
	}
	if n <= 1 {
		d.pos = 0
		return
	}
	if startWithAnchor && anchor >= 0 {
		for i, v := range d.perm {
			if v == anchor {
				d.perm[0], d.perm[i] = d.perm[i], d.perm[0]
				break
			}
		}
		d.pos = 0
		return
	}
	// Avoid an immediate back-to-back repeat across cycle boundaries.
	if anchor >= 0 && d.perm[0] == anchor {
		swapIdx := 1 + d.rng(n-1)
		d.perm[0], d.perm[swapIdx] = d.perm[swapIdx], d.perm[0]
	}
	d.pos = 0
}

func (d *wallpaperDeck) Len() int {
	if d == nil {
		return 0
	}
	return len(d.eligible)
}

func (d *wallpaperDeck) Current() (wallpaperEntry, bool) {
	if d == nil || len(d.eligible) == 0 {
		return wallpaperEntry{}, false
	}
	return d.eligible[d.perm[d.pos]], true
}

func (d *wallpaperDeck) Next() (wallpaperEntry, bool) {
	if d == nil || len(d.eligible) == 0 {
		return wallpaperEntry{}, false
	}
	n := len(d.eligible)
	prev := d.perm[d.pos]
	d.history = append(d.history, prev)
	if len(d.history) > 64 {
		d.history = d.history[len(d.history)-64:]
	}
	if n == 1 {
		return d.eligible[0], true
	}
	if d.pos+1 < n {
		d.pos++
		return d.eligible[d.perm[d.pos]], true
	}
	if d.order == "shuffle" {
		d.shuffleCycle(prev, false)
	} else {
		d.pos = 0
	}
	return d.eligible[d.perm[d.pos]], true
}

func (d *wallpaperDeck) Previous() (wallpaperEntry, bool) {
	if d == nil || len(d.eligible) == 0 {
		return wallpaperEntry{}, false
	}
	n := len(d.eligible)
	if n == 1 {
		return d.eligible[0], true
	}
	if d.order == "shuffle" && len(d.history) > 0 {
		prev := d.history[len(d.history)-1]
		d.history = d.history[:len(d.history)-1]
		for i, v := range d.perm {
			if v == prev {
				d.pos = i
				return d.eligible[prev], true
			}
		}
	}
	d.pos = (d.pos - 1 + n) % n
	return d.eligible[d.perm[d.pos]], true
}
