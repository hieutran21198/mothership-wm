package main

import (
	"bytes"
	"encoding/base64"
	"encoding/json"
	"image"
	"image/color"
	"image/jpeg"
	"image/png"
	"os"
	"path/filepath"
	"slices"
	"testing"

	"mothership-wm/internal/userconfig"
)

// A 1 x 1 lossless WebP.
const tinyWebP = "UklGRhoAAABXRUJQVlA4TA0AAAAvAAAAEAcQERGIiP4HAA=="

func encodedImages(t *testing.T) map[string][]byte {
	t.Helper()
	img := image.NewRGBA(image.Rect(0, 0, 4, 2))
	for i := range img.Pix {
		img.Pix[i] = 0xff
	}
	var p, j bytes.Buffer
	if err := png.Encode(&p, img); err != nil {
		t.Fatal(err)
	}
	if err := jpeg.Encode(&j, img, nil); err != nil {
		t.Fatal(err)
	}
	w, err := base64.StdEncoding.DecodeString(tinyWebP)
	if err != nil {
		t.Fatal(err)
	}
	return map[string][]byte{".png": p.Bytes(), ".jpg": j.Bytes(), ".jpeg": j.Bytes(), ".webp": w}
}

func TestStaticWallpaperFormatsDecode(t *testing.T) {
	sizes := map[string][2]int{".png": {4, 2}, ".jpg": {4, 2}, ".jpeg": {4, 2}, ".webp": {1, 1}}
	for ext, data := range encodedImages(t) {
		w, h, err := decodeStaticWallpaperSize(ext, data)
		if err != nil || w != sizes[ext][0] || h != sizes[ext][1] {
			t.Fatalf("%s size %dx%d: %v", ext, w, h, err)
		}
		img, err := decodeStaticWallpaper(ext, data)
		if err != nil || img.Bounds().Dx() != w {
			t.Fatalf("%s decode: %v", ext, err)
		}
	}
	if _, _, err := decodeStaticWallpaperSize(".gif", nil); err == nil {
		t.Fatal("GIF must be rejected")
	}
}

func TestReadWallpaperAcceptsFolderFormats(t *testing.T) {
	dir := t.TempDir()
	for ext, data := range encodedImages(t) {
		name := "sample" + ext
		if err := os.WriteFile(filepath.Join(dir, name), data, 0600); err != nil {
			t.Fatal(err)
		}
		// A bare name resolves inside the wallpaper folder.
		if _, err := readWallpaperWithDir("", dir, name, ""); err != nil {
			t.Fatalf("%s: %v", name, err)
		}
	}
	if _, err := readWallpaperWithDir("", dir, "https://example.com/a.png", ""); err == nil {
		t.Fatal("a URL must be rejected")
	}
}

func TestBGRAPixelsArePremultipliedCairoOrder(t *testing.T) {
	img := image.NewNRGBA(image.Rect(0, 0, 1, 1))
	img.Set(0, 0, color.NRGBA{R: 200, G: 100, B: 50, A: 128})
	px := bgraPixels(img, 1, 1)
	// Premultiplied by alpha 128/255, then stored as B, G, R, A.
	if px[3] != 128 || px[2] < 99 || px[2] > 101 || px[1] < 49 || px[1] > 51 || px[0] < 24 || px[0] > 26 {
		t.Fatalf("pixel = %v", px)
	}
	if got := len(bgraPixels(image.NewRGBA(image.Rect(0, 0, 640, 360)), 320, 180)); got != 320*180*4 {
		t.Fatalf("scaled length = %d", got)
	}
}

func TestFitWithinKeepsAspectWithoutEnlarging(t *testing.T) {
	for _, c := range []struct{ w, h, ww, wh int }{
		{3840, 2160, 320, 180}, {1000, 2000, 90, 180}, {100, 50, 100, 50},
	} {
		if w, h := fitWithin(c.w, c.h, 320, 180); w != c.ww || h != c.wh {
			t.Fatalf("fit %dx%d = %dx%d", c.w, c.h, w, h)
		}
	}
}

func TestScanWallpaperDirListsTopLevelSupportedFiles(t *testing.T) {
	home := t.TempDir()
	dir := filepath.Join(home, "Pictures", "Wallpapers")
	if err := os.MkdirAll(filepath.Join(dir, "nested"), 0700); err != nil {
		t.Fatal(err)
	}
	for name, data := range map[string]string{
		"b.JPG": "x", "a.png": "x", "c.webp": "x", "d.mp4": "x", "notes.txt": "x",
		".hidden.png": "x", "empty.png": "", "nested/inner.png": "x",
	} {
		if err := os.WriteFile(filepath.Join(dir, name), []byte(data), 0600); err != nil {
			t.Fatal(err)
		}
	}
	entries, err := scanWallpaperDir("", "~/Pictures/Wallpapers", home)
	if err != nil {
		t.Fatal(err)
	}
	var names, kinds []string
	for _, e := range entries {
		names, kinds = append(names, e.Name), append(kinds, e.Kind)
	}
	if !slices.Equal(names, []string{"a.png", "b.JPG", "c.webp", "d.mp4"}) ||
		!slices.Equal(kinds, []string{"PNG", "JPG", "WEBP", "MP4"}) {
		t.Fatalf("entries = %v %v", names, kinds)
	}
	if entries[1].SavedPath != "~/Pictures/Wallpapers/b.JPG" || !entries[3].Video {
		t.Fatalf("entry = %+v", entries)
	}
	if _, err := scanWallpaperDir("", "~/missing", home); err == nil {
		t.Fatal("a missing folder must report an error")
	}
}

func deckEntries(names ...string) []wallpaperEntry {
	var out []wallpaperEntry
	for _, n := range names {
		out = append(out, wallpaperEntry{Name: n, AbsPath: "/w/" + n, Video: filepath.Ext(n) == ".mp4"})
	}
	return out
}

func TestWallpaperDeckNameOrderWrapsAndSkipsVideo(t *testing.T) {
	deck := newWallpaperDeck(deckEntries("a.png", "b.mp4", "c.jpg"), false, "name", "/w/c.jpg", nil)
	if deck.Len() != 2 {
		t.Fatalf("len = %d", deck.Len())
	}
	if cur, _ := deck.Current(); cur.Name != "c.jpg" {
		t.Fatalf("current = %s", cur.Name)
	}
	if next, _ := deck.Next(); next.Name != "a.png" {
		t.Fatalf("next = %s", next.Name)
	}
	if prev, _ := deck.Previous(); prev.Name != "c.jpg" {
		t.Fatalf("previous = %s", prev.Name)
	}
}

func TestWallpaperDeckShuffleNeverRepeatsBackToBack(t *testing.T) {
	seed := 7
	rng := func(n int) int { seed = (seed*1103515245 + 12345) & 0x7fffffff; return seed % n }
	deck := newWallpaperDeck(deckEntries("a.png", "b.png", "c.png", "d.png"), true, "shuffle", "/w/b.png", rng)
	prev, _ := deck.Current()
	if prev.Name != "b.png" {
		t.Fatalf("shuffle must start on the current item, got %s", prev.Name)
	}
	seen := map[string]int{}
	for range 40 {
		next, _ := deck.Next()
		if next.Name == prev.Name {
			t.Fatalf("immediate repeat of %s", next.Name)
		}
		seen[next.Name]++
		prev = next
	}
	if len(seen) != 4 {
		t.Fatalf("shuffle visited %v", seen)
	}
}

func TestSaveWallpaperPatchesOnlyWallpaperKeys(t *testing.T) {
	home := t.TempDir()
	path := userconfig.Path(home)
	putPreferenceFixture(t, path, `{"night_watch":{"enabled":true},"wallpaper":{"custom":"keep","mode":"cover"}}`)
	p := loadPanelPreferences(panelConfigPaths{user: path}, strictPreferenceWarnings(t))
	wanted := p.wallpaper
	wanted.Dir, wanted.Path, wanted.Slideshow = "~/Pictures/Wallpapers", "~/Pictures/Wallpapers/a.png", true
	wanted.IntervalMinutes, wanted.Order, wanted.Mode = 30, "shuffle", "contain"
	if err := p.saveWallpaper(path, wanted, ""); err != nil {
		t.Fatal(err)
	}
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	var doc struct {
		NightWatch map[string]any `json:"night_watch"`
		Wallpaper  map[string]any `json:"wallpaper"`
	}
	if err := json.Unmarshal(data, &doc); err != nil {
		t.Fatal(err)
	}
	w := doc.Wallpaper
	if doc.NightWatch["enabled"] != true || w["custom"] != "keep" || w["dir"] != "~/Pictures/Wallpapers" ||
		w["slideshow"] != true || w["interval_minutes"] != 30.0 || w["order"] != "shuffle" || w["mode"] != "contain" {
		t.Fatalf("config = %s", data)
	}
	// Turning the slideshow off drops its timing keys again.
	wanted.Slideshow = false
	if err := p.saveWallpaper(path, wanted, ""); err != nil {
		t.Fatal(err)
	}
	data, _ = os.ReadFile(path)
	doc.Wallpaper = nil
	if err := json.Unmarshal(data, &doc); err != nil {
		t.Fatal(err)
	}
	if _, ok := doc.Wallpaper["slideshow"]; ok || doc.Wallpaper["interval_minutes"] != nil || doc.Wallpaper["order"] != nil {
		t.Fatalf("slideshow keys remained: %s", data)
	}
	if err := p.saveWallpaper(path, wallpaperConfig{Slideshow: true}, ""); err == nil {
		t.Fatal("a slideshow without a folder must be refused")
	}
}
