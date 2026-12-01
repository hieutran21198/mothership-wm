//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "fcitx-bus.h"
void home_dock_input_method_post(const char *label,const char *accessible,int switchable);
*/
import "C"

import "unsafe"

// panelInputMethodReport receives each Fcitx read on the GTK thread; an
// empty report means Fcitx left the bus.
//
//export panelInputMethodReport
func panelInputMethodReport(text *C.char) {
	keycap := parseFcitxReport(C.GoString(text)).keycap()
	next := C.CString(keycap.next)
	C.fcitx_bus_set_next(next)
	C.free(unsafe.Pointer(next))
	label, accessible := C.CString(keycap.label), C.CString(keycap.accessible)
	switchable := C.int(0)
	if keycap.next != "" {
		switchable = 1
	}
	C.home_dock_input_method_post(label, accessible, switchable)
	C.free(unsafe.Pointer(label))
	C.free(unsafe.Pointer(accessible))
}
