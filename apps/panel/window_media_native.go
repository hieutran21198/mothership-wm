//go:build linux && cgo && panel

package main

/*
#include <stdint.h>
#include "window-media.h"
*/
import "C"

import (
	"context"
	"time"
	"unsafe"
)

// The GTK thread owns the focus order; the WM reports focus on that thread.
var windowMediaFocus mediaFocusOrder

//export panelFocusedWindow
func panelFocusedWindow(id C.uint64_t) {
	windowMediaFocus.focus(uint64(id))
}

//export panelMediaWindow
func panelMediaWindow(pid C.int) C.uint64_t {
	if active == nil || pid <= 1 {
		return 0
	}
	s := audioSelection(active)
	if !s.WMReady {
		return 0
	}
	windowMediaFocus.prune(s.Windows)
	return C.uint64_t(mediaWindow(s.Windows, windowMediaFocus.at, int(pid), procAudioParent))
}

//export panelWindowMediaArtwork
func panelWindowMediaArtwork(uri *C.char, generation C.uint) {
	if uri == nil || active == nil {
		return
	}
	value := C.GoString(uri)
	parent := active.ctx
	go func() {
		ctx, cancel := context.WithTimeout(parent, 3*time.Second)
		defer cancel()
		data, err := readMediaArtwork(ctx, value)
		if err != nil || len(data) == 0 || ctx.Err() != nil {
			return
		}
		onGTK(func() {
			C.window_media_art(generation, (*C.guint8)(unsafe.Pointer(&data[0])), C.gsize(len(data)))
		})
	}()
}
