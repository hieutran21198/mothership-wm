//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "native.h"
#include "theme-switcher.h"
#include "wallpaper-picker.h"
*/
import "C"

import (
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"time"
	"unsafe"
)

// Board interval presets, in minutes.
var wallpaperIntervals = []int{5, 15, 30, 60, 240}

func userHome() string {
	home, _ := os.UserHomeDir()
	return home
}

// prepareStaticWallpaper decodes a PNG with Cairo and a JPEG or WebP in Go.
// It touches no GTK state, so slideshow and preview decodes run off-thread.
func prepareStaticWallpaper(source, dir, asset string) (unsafe.Pointer, error) {
	data, err := readWallpaperWithDir(source, dir, asset, userHome())
	if err != nil {
		return nil, err
	}
	if asset == "" || strings.EqualFold(filepath.Ext(asset), ".png") {
		prepared := C.wallpaper_prepare((*C.uchar)(unsafe.Pointer(&data[0])), C.size_t(len(data)))
		if prepared == nil {
			return nil, fmt.Errorf("not a renderable PNG")
		}
		return prepared, nil
	}
	img, err := decodeStaticWallpaper(filepath.Ext(asset), data)
	if err != nil {
		return nil, err
	}
	w, h := img.Bounds().Dx(), img.Bounds().Dy()
	px := bgraPixels(img, w, h)
	prepared := C.wallpaper_prepare_pixels((*C.uchar)(unsafe.Pointer(&px[0])), C.int(w), C.int(h))
	if prepared == nil {
		return nil, fmt.Errorf("cannot allocate the wallpaper image")
	}
	return prepared, nil
}

func modeFlag(mode string) C.int {
	if mode == "contain" {
		return 1
	}
	return 0
}

// ---- Slideshow -------------------------------------------------------------

// slideshow is read and written on the GTK thread only.
var slideshow struct {
	deck       *wallpaperDeck
	cfg        wallpaperConfig
	source     string
	current    wallpaperEntry
	paused     bool
	pending    bool // a scheduled tick waited for an open board
	timer      *time.Timer
	due        time.Time
	timerGen   uint64
	decodeGen  uint64
	lastFailed string
}

func slideshowRunning() bool { return slideshow.deck != nil && slideshow.deck.Len() > 0 }

func wallpaperBoardsOpen() bool {
	return C.theme_switcher_visible() != 0 || C.wallpaper_picker_visible() != 0
}

func buildSlideshowDeck(source string, cfg wallpaperConfig) (*wallpaperDeck, error) {
	entries, err := scanWallpaperDir(source, cfg.Dir, userHome())
	if err != nil {
		return nil, err
	}
	current := ""
	if cfg.Path != "" {
		current = resolveWallpaperAssetPath(source, cfg.Dir, cfg.Path, userHome())
	}
	deck := newWallpaperDeck(entries, cfg.allowsVideo(), cfg.effectiveOrder(), current, nil)
	if deck.Len() == 0 {
		return nil, fmt.Errorf("folder %q has no playable wallpapers", cfg.Dir)
	}
	return deck, nil
}

// slideshowDisplay returns the configuration to draw first: the deck's
// current item for a slideshow, or cfg unchanged.
func slideshowDisplay(source string, cfg wallpaperConfig) (wallpaperConfig, *wallpaperDeck) {
	if !cfg.Slideshow || strings.TrimSpace(cfg.Dir) == "" {
		return cfg, nil
	}
	deck, err := buildSlideshowDeck(source, cfg)
	if err != nil {
		configWarning("wallpaper slideshow: %v", err)
		return cfg, nil
	}
	entry, _ := deck.Current()
	cfg.Path = entry.AbsPath
	return cfg, deck
}

func stopSlideshow() {
	slideshow.timerGen++
	slideshow.decodeGen++
	if slideshow.timer != nil {
		slideshow.timer.Stop()
		slideshow.timer = nil
	}
	slideshow.deck = nil
	slideshow.pending = false
}

// startSlideshow arms rotation over deck; its current item is already drawn.
func startSlideshow(source string, cfg wallpaperConfig, deck *wallpaperDeck) {
	paused := slideshow.paused
	stopSlideshow()
	if deck == nil {
		slideshow.paused = false
		return
	}
	slideshow.deck, slideshow.cfg, slideshow.source = deck, cfg, source
	slideshow.current, _ = deck.Current()
	slideshow.paused = paused
	scheduleSlide()
}

func scheduleSlide() {
	slideshow.timerGen++
	if slideshow.timer != nil {
		slideshow.timer.Stop()
		slideshow.timer = nil
	}
	if !slideshowRunning() || slideshow.paused || slideshow.deck.Len() < 2 {
		return
	}
	gen := slideshow.timerGen
	interval := time.Duration(slideshow.cfg.effectiveInterval()) * time.Minute
	slideshow.due = time.Now().Add(interval)
	slideshow.timer = time.AfterFunc(interval, func() {
		onGTK(func() {
			if gen != slideshow.timerGen {
				return
			}
			slideshow.timer = nil
			if wallpaperBoardsOpen() {
				slideshow.pending = true
				return
			}
			advanceSlide(1)
		})
	})
}

func advanceSlide(direction int) {
	if !slideshowRunning() {
		return
	}
	var entry wallpaperEntry
	if direction < 0 {
		entry, _ = slideshow.deck.Previous()
	} else {
		entry, _ = slideshow.deck.Next()
	}
	showSlide(entry, direction, 1)
}

// showSlide draws entry, skipping an item that fails to load in the same
// direction while the previous slide stays on screen.
func showSlide(entry wallpaperEntry, direction, attempt int) {
	slideshow.decodeGen++
	gen := slideshow.decodeGen
	cfg, source := slideshow.cfg, slideshow.source
	done := func(prepared unsafe.Pointer, video bool, err error) {
		if gen != slideshow.decodeGen || !slideshowRunning() {
			if prepared != nil {
				C.wallpaper_discard_prepared(prepared, cBool(video))
			}
			return
		}
		if err != nil {
			if slideshow.lastFailed != entry.AbsPath {
				configWarning("wallpaper slideshow skipped %q: %v", entry.Name, err)
			}
			slideshow.lastFailed = entry.AbsPath
			if attempt < slideshow.deck.Len() {
				var next wallpaperEntry
				if direction < 0 {
					next, _ = slideshow.deck.Previous()
				} else {
					next, _ = slideshow.deck.Next()
				}
				showSlide(next, direction, attempt+1)
				return
			}
			scheduleSlide()
			return
		}
		if video {
			C.wallpaper_replace_mp4(prepared, modeFlag(cfg.Mode))
		} else {
			C.wallpaper_replace_animated(prepared, modeFlag(cfg.Mode))
		}
		slideshow.current = entry
		scheduleSlide()
	}
	if entry.Video {
		// GStreamer setup stays on the GTK thread.
		prepared, video, err := prepareWallpaper(source, wallpaperConfig{Path: entry.AbsPath, Mode: cfg.Mode, VideoEnabled: cfg.VideoEnabled})
		done(prepared, video, err)
		return
	}
	go func() {
		prepared, err := prepareStaticWallpaper("", "", entry.AbsPath)
		onGTK(func() { done(prepared, false, err) })
	}()
}

func wallpaperNotice(text string) {
	message := C.CString(text)
	defer C.free(unsafe.Pointer(message))
	C.panel_home_notice(message)
}

//export panelWallpaperBoardsClosed
func panelWallpaperBoardsClosed() {
	if slideshow.pending && slideshowRunning() && !slideshow.paused && !wallpaperBoardsOpen() {
		slideshow.pending = false
		advanceSlide(1)
	}
}

//export panelWallpaperSlideshow
func panelWallpaperSlideshow(op *C.char) *C.char {
	if !slideshowRunning() {
		return C.CString("No folder slideshow is running. Press B on Home to set one up.")
	}
	switch C.GoString(op) {
	case "next":
		advanceSlide(1)
	case "previous":
		advanceSlide(-1)
	case "pause":
		slideshow.paused = true
		scheduleSlide()
		wallpaperNotice("Wallpaper slideshow paused.")
	case "resume":
		slideshow.paused = false
		slideshow.pending = false
		scheduleSlide()
		wallpaperNotice("Wallpaper slideshow resumed.")
	default:
		return C.CString("Unknown wallpaper command.")
	}
	return nil
}

// restartSlideshowForVideo rebuilds the deck after Video wallpaper changes,
// moving off a clip that is no longer playable.
func restartSlideshowForVideo() {
	cfg := preferences.wallpaper
	cfg.Path = slideshow.current.AbsPath
	deck, err := buildSlideshowDeck(preferences.wallpaperSource, cfg)
	if err != nil {
		configWarning("wallpaper slideshow: %v", err)
		stopSlideshow()
		return
	}
	wasVideo := slideshow.current.Video
	startSlideshow(preferences.wallpaperSource, preferences.wallpaper, deck)
	if entry, _ := deck.Current(); wasVideo && !cfg.allowsVideo() {
		showSlide(entry, 1, 1)
	}
}

//export panelWallpaperSummary
func panelWallpaperSummary() *C.char {
	summary := preferences.wallpaper.summary()
	if slideshowRunning() && slideshow.paused {
		summary += " · Paused"
	}
	return C.CString(summary)
}

// ---- Board -----------------------------------------------------------------

type wallpaperBoardState struct {
	draft     wallpaperConfig
	source    int // 0 pack default, 1 single, 2 slideshow
	dir       string
	entries   []wallpaperEntry
	selected  int
	current   int
	message   string
	held      unsafe.Pointer // the static image drawn at open, for Cancel
	gen       uint64         // invalidates an in-flight preview decode
	scanGen   uint64         // invalidates thumbnails from an earlier scan
	stop      chan struct{}  // closed when a rescan or close drops the thumbnails
	committed bool
}

func (b *wallpaperBoardState) stopThumbnails() {
	if b.stop != nil {
		close(b.stop)
		b.stop = nil
	}
}

var wallBoard *wallpaperBoardState

func (b *wallpaperBoardState) eligible(i int) bool {
	return i >= 0 && i < len(b.entries) && (!b.entries[i].Video || b.draft.allowsVideo())
}

func (b *wallpaperBoardState) canApply() bool {
	switch b.source {
	case 1:
		return b.selected >= 0
	case 2:
		for i := range b.entries {
			if b.eligible(i) {
				return true
			}
		}
		return false
	}
	return true
}

func (b *wallpaperBoardState) push() {
	interval := -1
	for i, m := range wallpaperIntervals {
		if m == b.draft.effectiveInterval() {
			interval = i
		}
	}
	order := 0
	if b.draft.effectiveOrder() == "shuffle" {
		order = 1
	}
	meta := ""
	if b.dir != "" && b.message == "" {
		meta = fmt.Sprintf("%d items · %s", len(b.entries), b.dir)
	}
	readout := ""
	switch {
	case slideshowRunning() && slideshow.paused:
		readout = "Paused"
	case slideshowRunning() && slideshow.timer != nil:
		readout = fmt.Sprintf("Next in %s", time.Until(slideshow.due).Round(time.Minute))
	case !slideshowRunning() && b.source == 2:
		readout = "Starts on Apply"
	}
	cMeta, cMessage, cReadout := C.CString(meta), C.CString(b.message), C.CString(readout)
	defer C.free(unsafe.Pointer(cMeta))
	defer C.free(unsafe.Pointer(cMessage))
	defer C.free(unsafe.Pointer(cReadout))
	state := C.struct_wallpaper_picker_state{
		source: C.int(b.source), contain: modeFlag(b.draft.effectiveMode()), video: cBool(b.draft.allowsVideo()),
		interval: C.int(interval), order: C.int(order), selected: C.int(b.selected), current: C.int(b.current),
		paused: cBool(slideshowRunning() && slideshow.paused), can_apply: cBool(b.canApply()),
		meta: cMeta, message: cMessage, readout: cReadout,
	}
	C.wallpaper_picker_state(&state)
}

// scan lists dir and refreshes the cards and their thumbnails.
func (b *wallpaperBoardState) scan(dir string) {
	b.stopThumbnails()
	b.scanGen++
	home := userHome()
	if filepath.IsAbs(dir) {
		dir = contractHomePath(dir, home, true)
	}
	b.dir = strings.TrimSpace(dir)
	b.entries, b.selected, b.current, b.message = nil, -1, -1, ""
	C.wallpaper_picker_reset(nil)
	entries, err := scanWallpaperDir(preferences.wallpaperSource, b.dir, home)
	if err != nil {
		b.message = err.Error() + ". The current wallpaper is unchanged."
		return
	}
	if len(entries) == 0 {
		b.message = "No .png, .jpg, .jpeg, .webp or .mp4 files in this folder."
	}
	b.entries = entries
	shown := displayedWallpaperPath()
	for i, e := range entries {
		name, kind := C.CString(e.Name), C.CString(e.Kind)
		C.wallpaper_picker_add(name, kind)
		C.free(unsafe.Pointer(name))
		C.free(unsafe.Pointer(kind))
		if shown != "" && e.AbsPath == shown {
			b.current = i
		}
	}
	b.selected = b.current
	if b.draft.Path != "" && b.selected < 0 {
		want := resolveWallpaperAssetPath(preferences.wallpaperSource, b.dir, b.draft.Path, home)
		for i, e := range entries {
			if e.AbsPath == want {
				b.selected = i
			}
		}
	}
	b.thumbnails()
}

// thumbnails decodes card images on two workers off the GTK thread.
func (b *wallpaperBoardState) thumbnails() {
	b.stopThumbnails()
	stop := make(chan struct{})
	b.stop = stop
	gen, entries := b.scanGen, b.entries
	jobs := make(chan int)
	for range 2 {
		go func() {
			for i := range jobs {
				e := entries[i]
				data, err := readLocalAsset(e.AbsPath, maxWallpaperBytes)
				if err != nil {
					continue
				}
				img, err := decodeStaticWallpaper(filepath.Ext(e.Name), data)
				if err != nil {
					continue
				}
				w, h := fitWithin(img.Bounds().Dx(), img.Bounds().Dy(), 320, 180)
				px := bgraPixels(img, w, h)
				onGTK(func() {
					if wallBoard != b || b.scanGen != gen {
						return
					}
					C.wallpaper_picker_thumbnail(C.int(i), (*C.uchar)(unsafe.Pointer(&px[0])), C.int(w), C.int(h))
				})
			}
		}()
	}
	go func() {
		defer close(jobs)
		for i, e := range entries {
			if e.Video {
				continue
			}
			select {
			case jobs <- i:
			case <-stop:
				return
			}
		}
	}()
}

// displayedWallpaperPath is the absolute path of the user's asset now drawn.
func displayedWallpaperPath() string {
	if slideshowRunning() {
		return slideshow.current.AbsPath
	}
	cfg := preferences.wallpaper.playable()
	if cfg.Path == "" {
		return ""
	}
	return resolveWallpaperAssetPath(preferences.wallpaperSource, cfg.Dir, cfg.Path, userHome())
}

// preview draws the draft on Home without saving it.
func (b *wallpaperBoardState) preview() {
	b.gen++
	gen, mode := b.gen, b.draft.effectiveMode()
	if b.source == 0 || b.selected < 0 || (b.entries[b.selected].Video && !b.draft.allowsVideo()) {
		if currentShell != nil && currentShell.image != nil {
			C.wallpaper_replace(C.wallpaper_ref_prepared(currentShell.image), modeFlag(mode))
		}
		return
	}
	entry := b.entries[b.selected]
	if entry.Video {
		prepared, video, err := prepareWallpaper("", wallpaperConfig{Path: entry.AbsPath, Mode: mode})
		if err != nil {
			b.message = fmt.Sprintf("Cannot preview %s: %v", entry.Name, err)
			return
		}
		replaceWallpaper(prepared, video, mode)
		return
	}
	go func() {
		prepared, err := prepareStaticWallpaper("", "", entry.AbsPath)
		onGTK(func() {
			if wallBoard != b || b.gen != gen {
				if prepared != nil {
					C.wallpaper_discard_prepared(prepared, 0)
				}
				return
			}
			if err != nil {
				b.message = fmt.Sprintf("Cannot preview %s: %v", entry.Name, err)
				b.push()
				return
			}
			C.wallpaper_replace(prepared, modeFlag(b.draft.effectiveMode()))
		})
	}()
}

//export panelWallpaperOpen
func panelWallpaperOpen() {
	saved := preferences.wallpaper
	b := &wallpaperBoardState{draft: saved, selected: -1, current: -1}
	switch {
	case saved.Slideshow && strings.TrimSpace(saved.Dir) != "":
		b.source = 2
	case saved.Path != "":
		b.source = 1
	}
	b.held = C.wallpaper_hold()
	wallBoard = b
	dir := saved.Dir
	if strings.TrimSpace(dir) == "" && saved.Path != "" && !strings.Contains(saved.Path, "://") {
		dir = contractHomePath(filepath.Dir(resolveWallpaperAssetPath(preferences.wallpaperSource, "", saved.Path, userHome())), userHome(), true)
	}
	if strings.TrimSpace(dir) == "" {
		dir = defaultWallpaperDir(userHome())
	}
	cdir := C.CString(dir)
	C.wallpaper_picker_reset(cdir)
	C.free(unsafe.Pointer(cdir))
	b.scan(dir)
	b.push()
}

//export panelWallpaperScan
func panelWallpaperScan(dir *C.char) {
	b := wallBoard
	if b == nil {
		return
	}
	b.scan(C.GoString(dir))
	if b.source == 2 {
		b.draft.Dir = b.dir
		if b.selected < 0 {
			for i := range b.entries {
				if b.eligible(i) {
					b.selected = i
					b.preview()
					break
				}
			}
		}
	}
	b.push()
}

//export panelWallpaperSelect
func panelWallpaperSelect(index C.int) {
	b := wallBoard
	if b == nil || int(index) < 0 || int(index) >= len(b.entries) {
		return
	}
	b.selected = int(index)
	if b.source == 0 {
		b.source = 1
	}
	b.message = ""
	b.preview()
	b.push()
}

//export panelWallpaperSource
func panelWallpaperSource(source C.int) {
	b := wallBoard
	if b == nil {
		return
	}
	b.source, b.message = int(source), ""
	if b.source == 2 && b.selected < 0 {
		for i := range b.entries {
			if b.eligible(i) {
				b.selected = i
				break
			}
		}
	}
	if b.source == 1 && b.selected < 0 {
		b.message = "Choose a wallpaper from the folder."
	}
	b.preview()
	b.push()
}

//export panelWallpaperFit
func panelWallpaperFit(contain C.int) {
	b := wallBoard
	if b == nil {
		return
	}
	b.draft.Mode = "cover"
	if contain != 0 {
		b.draft.Mode = "contain"
	}
	C.wallpaper_set_contain(contain)
	b.push()
}

//export panelWallpaperVideo
func panelWallpaperVideo(on C.int) {
	b := wallBoard
	if b == nil {
		return
	}
	enabled := on != 0
	b.draft.VideoEnabled = &enabled
	if b.selected >= 0 && b.entries[b.selected].Video {
		b.preview()
	}
	b.push()
}

//export panelWallpaperInterval
func panelWallpaperInterval(index C.int) {
	if b := wallBoard; b != nil && int(index) >= 0 && int(index) < len(wallpaperIntervals) {
		b.draft.IntervalMinutes = wallpaperIntervals[index]
		b.push()
	}
}

//export panelWallpaperOrder
func panelWallpaperOrder(index C.int) {
	if b := wallBoard; b != nil {
		b.draft.Order = "name"
		if index == 1 {
			b.draft.Order = "shuffle"
		}
		b.push()
	}
}

// panelWallpaperTransport steps the previewed card (-1, +1) or pauses and
// resumes the running slideshow (0).
//
//export panelWallpaperTransport
func panelWallpaperTransport(op C.int) {
	b := wallBoard
	if b == nil {
		return
	}
	if op == 0 {
		if slideshowRunning() {
			slideshow.paused = !slideshow.paused
			slideshow.pending = false
			scheduleSlide()
		}
		b.push()
		return
	}
	n := len(b.entries)
	for step := 1; step <= n; step++ {
		i := ((max(b.selected, 0)+step*int(op))%n + n) % n
		if b.eligible(i) {
			b.selected = i
			b.preview()
			break
		}
	}
	b.push()
}

//export panelWallpaperApply
func panelWallpaperApply() *C.char {
	b := wallBoard
	if b == nil {
		return C.CString("The wallpaper board is closed.")
	}
	wanted := b.draft
	switch b.source {
	case 0:
		wanted.Path, wanted.Slideshow = "", false
	case 1:
		if b.selected < 0 {
			return C.CString("Choose a wallpaper from the folder.")
		}
		wanted.Path, wanted.Dir, wanted.Slideshow = b.entries[b.selected].SavedPath, b.dir, false
	case 2:
		wanted.Dir, wanted.Slideshow = b.dir, true
		if b.selected >= 0 {
			wanted.Path = b.entries[b.selected].SavedPath
		}
	}
	var deck *wallpaperDeck
	if wanted.Slideshow {
		var err error
		if deck, err = buildSlideshowDeck(preferences.wallpaperSource, wanted); err != nil {
			return C.CString(err.Error())
		}
	}
	if err := preferences.saveWallpaper(preferencePaths.user, wanted, preferencePaths.wallpaper); err != nil {
		return C.CString("Could not save wallpaper: " + err.Error())
	}
	b.committed = true
	C.panel_set_video_enabled(cBool(preferences.wallpaper.allowsVideo()))
	startSlideshow(preferences.wallpaperSource, preferences.wallpaper, deck)
	if deck != nil {
		if entry, _ := deck.Current(); b.selected < 0 || b.entries[b.selected].AbsPath != entry.AbsPath {
			showSlide(entry, 1, 1)
		}
	}
	return nil
}

//export panelWallpaperClose
func panelWallpaperClose(commit C.int) {
	b := wallBoard
	if b == nil {
		return
	}
	wallBoard = nil
	b.gen++
	b.stopThumbnails()
	if commit != 0 && b.committed {
		if b.held != nil {
			C.wallpaper_discard_prepared(b.held, 0)
		}
		return
	}
	// Restore what was drawn at open, without decoding a still image again.
	mode := preferences.wallpaper.effectiveMode()
	if b.held != nil {
		C.wallpaper_replace(b.held, modeFlag(mode))
		return
	}
	cfg := preferences.wallpaper
	if slideshowRunning() {
		cfg.Path = slideshow.current.AbsPath
	}
	prepared, video, err := prepareWallpaper(preferences.wallpaperSource, cfg)
	if err != nil {
		configWarning("wallpaper: could not restore %q: %v", cfg.Path, err)
		return
	}
	replaceWallpaper(prepared, video, mode)
}
