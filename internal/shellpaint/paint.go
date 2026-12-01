//go:build linux && cgo && (panel || wlroots)

// Package shellpaint supplies one startup palette per native renderer process.
package shellpaint

/*
#cgo pkg-config: cairo glib-2.0
#include "paint.h"
#include <stdlib.h>
*/
import "C"
import (
	"mothership-wm/themes"
	"path/filepath"
	"strconv"
	"unsafe"
)

func Apply(p themes.Pack) {
	ui, display := C.CString(p.Shell.UI), C.CString(p.Shell.Display)
	C.shell_fonts(ui, display)
	C.free(unsafe.Pointer(ui))
	C.free(unsafe.Pointer(display))
	rgb := func(role string) C.uint {
		v, err := strconv.ParseUint(p.Shell.Colors[role][1:], 16, 24)
		if err != nil {
			panic(err)
		}
		return C.uint(v)
	}
	C.shell = C.struct_shell_palette{metal: rgb("metal"), metal_ink: rgb("metal_ink"), well: rgb("well"), glass: rgb("glass"), text: rgb("text"), edge: rgb("edge"), member_edge: rgb("member_edge"), header: rgb("header"), header_ink: rgb("header_ink"), active_header: rgb("active_header"), active_ink: rgb("active_ink"), focus: rgb("focus"), accent: rgb("accent"), machined: C.bool(p.Shell.Finish == "machined")}
	asset := func(name string) *C.char {
		if p.Dir == "" {
			return nil
		}
		return C.CString(filepath.Join(p.Dir, "assets", name))
	}
	frame, key := asset("frame.png"), asset("key.png")
	defer C.free(unsafe.Pointer(frame))
	defer C.free(unsafe.Pointer(key))
	C.shell_load_materials(frame, key)
}
