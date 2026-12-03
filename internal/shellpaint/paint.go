//go:build linux && cgo && (panel || wlroots)

// Package shellpaint supplies a process-local palette for each native renderer.
package shellpaint

/*
#cgo pkg-config: cairo glib-2.0
#cgo LDFLAGS: -lm
#include "paint.h"
#include <stdlib.h>
*/
import "C"
import (
	"mothership-wm/themes"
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
	on := func(option *bool) C.bool { return C.bool(option == nil || *option) }
	C.shell = C.struct_shell_palette{metal: rgb("metal"), metal_ink: rgb("metal_ink"), well: rgb("well"), glass: rgb("glass"), text: rgb("text"), edge: rgb("edge"), member_edge: rgb("member_edge"), header: rgb("header"), header_ink: rgb("header_ink"), active_header: rgb("active_header"), active_ink: rgb("active_ink"), focus: rgb("focus"), accent: rgb("accent"), primary: rgb("primary"), focus_metal: rgb("focus_metal"), ok: rgb("ok"), warn: rgb("warn"), danger: rgb("danger"), link: rgb("link"), ice: rgb("ice"), machined: C.bool(p.Shell.Finish == "machined"), fasteners: on(p.Shell.Fasteners), grain: on(p.Shell.Grain)}
	C.shell_generation++
}
