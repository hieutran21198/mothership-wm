//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "native.h"
#include "map-pointer.h"
#include "theme-switcher.h"
*/
import "C"

import (
	"errors"
	"fmt"
	"io/fs"
	"path/filepath"
	"strconv"
	"unsafe"

	"mothership-wm/internal/shellpaint"
	"mothership-wm/themes"
)

type panelShellTheme struct {
	pack          themes.Pack
	styles, image unsafe.Pointer
	wallpaper     []byte
	mapAppearance mapTheme
}

var currentShell, previewShell *panelShellTheme
var shellChoices []themes.Pack

func setShellPalette(pack themes.Pack) {
	shellpaint.Apply(pack)
	family := C.CString(pack.Shell.UI)
	defer C.free(unsafe.Pointer(family))
	C.panel_use_shell_family(family)
}

func shellWallpaper(pack themes.Pack) ([]byte, error) {
	if pack.Dir == "" {
		_, image := pack.BundledShell()
		return image, nil
	}
	image, err := readWallpaper("", filepath.Join(pack.Dir, "assets", "wallpaper.png"))
	if errors.Is(err, fs.ErrNotExist) {
		return themes.ClassicWallpaper, nil
	}
	return image, err
}

func prepareShellStyles(pack themes.Pack, includePack bool) unsafe.Pointer {
	css, path := "", ""
	if includePack {
		if pack.Dir == "" {
			css, _ = pack.BundledShell()
		} else {
			path = filepath.Join(pack.Dir, "shell.css")
		}
	}
	base := C.CString(pack.PanelCSS(int(C.panel_settings_motion_ms())))
	custom := C.CString(css)
	source := C.CString(path)
	defer C.free(unsafe.Pointer(base))
	defer C.free(unsafe.Pointer(custom))
	defer C.free(unsafe.Pointer(source))
	return C.panel_theme_prepare(base, custom, source)
}

func prepareShellTheme(pack themes.Pack) (*panelShellTheme, error) {
	if err := pack.Legibility(); err != nil {
		return nil, err
	}
	image, err := shellWallpaper(pack)
	if err != nil {
		return nil, err
	}
	theme := prepareShellImage(pack, image)
	if theme.image == nil {
		return nil, fmt.Errorf("cannot decode the pack wallpaper")
	}
	theme.styles = prepareShellStyles(pack, true)
	if theme.styles == nil {
		theme.release()
		return nil, fmt.Errorf("cannot load the pack's shell styles")
	}
	return theme, nil
}

func prepareShellImage(pack themes.Pack, png []byte) *panelShellTheme {
	return &panelShellTheme{pack: pack, wallpaper: png,
		image: C.wallpaper_prepare((*C.uchar)(unsafe.Pointer(&png[0])), C.size_t(len(png)))}
}

func startShellTheme(pack themes.Pack) {
	var err error
	currentShell, err = prepareShellTheme(pack)
	if err != nil {
		configWarning("theme %q: %v; using the base styles and bundled wallpaper", pack.ID, err)
		currentShell = prepareShellImage(pack, themes.ClassicWallpaper)
		currentShell.styles = prepareShellStyles(pack, false)
	}
	mapBase = pack.Shell
	defaultMapWallpaper = currentShell.wallpaper
	C.panel_theme_install(currentShell.styles)
}

func (theme *panelShellTheme) show() {
	setShellPalette(theme.pack)
	C.panel_theme_install(theme.styles)
	configureMapAppearance(theme.mapAppearance)
	if theme.image != nil && preferences.wallpaper.playable().Path == "" && !slideshowRunning() {
		replaceWallpaper(C.wallpaper_ref_prepared(theme.image), false, preferences.wallpaper.Mode)
	}
	C.panel_theme_redraw()
}

func (theme *panelShellTheme) release() {
	C.panel_theme_free(theme.styles)
	C.wallpaper_discard_prepared(theme.image, 0)
}

func addShellChoice(pack themes.Pack) {
	name, description := pack.ID, "Glass finish"
	switch pack.ID {
	case "classic":
		name, description = "Classic", "Graphite and blue glass"
	case "atlas":
		name, description = "Atlas", "Machined ivory and smoked glass"
	default:
		if pack.Shell.Finish == "machined" {
			description = "Machined metal and glass"
		}
	}
	displayName, detail := C.CString(name), C.CString(description)
	defer C.free(unsafe.Pointer(displayName))
	defer C.free(unsafe.Pointer(detail))
	rgb := func(role string) C.uint {
		value, _ := strconv.ParseUint(pack.Shell.Colors[role][1:], 16, 24)
		return C.uint(value)
	}
	// The bundled cards show the supplied wallpaper. Other packs use a
	// palette sample until browsed, when Home draws their actual assets.
	var data *C.uchar
	var size C.size_t
	if pack.ID == "classic" || pack.ID == "atlas" {
		_, png := pack.BundledShell()
		data, size = (*C.uchar)(unsafe.Pointer(&png[0])), C.size_t(len(png))
	}
	C.theme_switcher_add(displayName, detail, C.gboolean(cBool(pack.Shell.Finish == "machined")),
		rgb("metal"), rgb("glass"), rgb("edge"), rgb("focus"), data, size)
}

//export panelThemeOpen
func panelThemeOpen() C.int {
	currentShell.mapAppearance = preferences.theme
	shellChoices = themes.Catalog(currentShell.pack)
	current := 0
	for i, pack := range shellChoices {
		addShellChoice(pack)
		if pack.Selection() == currentShell.pack.Selection() {
			current = i
		}
	}
	return C.int(current)
}

//export panelThemePreview
func panelThemePreview(index C.int) *C.char {
	pack := shellChoices[int(index)]
	if pack.Selection() == currentShell.pack.Selection() {
		cancelThemePreview()
		return nil
	}
	next, err := prepareShellTheme(pack)
	if err != nil {
		return C.CString(fmt.Sprintf("Could not preview %s: %v", pack.ID, err))
	}
	// Resolve current user overrides against the draft defaults without
	// replacing configuration, icon handles, or an active video.
	mapBase = pack.Shell
	next.mapAppearance = loadPanelPreferences(preferencePaths, configWarning).theme
	mapBase = currentShell.pack.Shell
	next.show()
	if previewShell != nil {
		previewShell.release()
	}
	previewShell = next
	return nil
}

func cancelThemePreview() {
	if previewShell == nil {
		return
	}
	currentShell.show()
	previewShell.release()
	previewShell = nil
}

//export panelThemeApply
func panelThemeApply(serial C.uint32_t) C.int {
	if previewShell == nil {
		return 0
	}
	selection := C.CString(previewShell.pack.Selection())
	defer C.free(unsafe.Pointer(selection))
	return C.int(C.map_pointer_set_shell_theme(serial, selection))
}

//export panelThemeClose
func panelThemeClose(commit C.int) {
	if commit != 0 && previewShell != nil {
		currentShell.release()
		currentShell, previewShell = previewShell, nil
		mapBase = currentShell.pack.Shell
		defaultMapWallpaper = currentShell.wallpaper
		preferences.theme = currentShell.mapAppearance
	} else {
		cancelThemePreview()
	}
	shellChoices = nil
}
