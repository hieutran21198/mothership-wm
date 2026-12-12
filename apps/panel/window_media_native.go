//go:build linux && cgo && panel

package main

/*
#include <stdint.h>
#include "window-media.h"
*/
import "C"

import (
	"context"
	"strconv"
	"sync"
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

type windowVolumeRequest struct {
	window uint64
	steps  int
}

var (
	windowVolumeRequests = make(chan windowVolumeRequest, 32)
	windowVolumeStart    sync.Once
)

//export panelWindowMediaVolume
func panelWindowMediaVolume(window C.uint64_t, steps C.int) {
	if active == nil {
		return
	}
	windowVolumeStart.Do(func() { go runWindowVolume(active.ctx) })
	select {
	case windowVolumeRequests <- windowVolumeRequest{uint64(window), int(steps)}:
	default:
	}
}

// One worker applies wheel steps in order; steps queued for the same window
// while pactl runs are applied together.
func runWindowVolume(ctx context.Context) {
	for {
		var r windowVolumeRequest
		select {
		case <-ctx.Done():
			return
		case r = <-windowVolumeRequests:
		}
		for queued := true; queued; {
			select {
			case next := <-windowVolumeRequests:
				if next.window != r.window {
					applyWindowVolume(ctx, r)
					r = next
				} else {
					r.steps += next.steps
				}
			default:
				queued = false
			}
		}
		applyWindowVolume(ctx, r)
	}
}

func applyWindowVolume(ctx context.Context, r windowVolumeRequest) {
	s := audioSelection(active)
	if !s.WMReady || r.steps == 0 {
		return
	}
	pid := 0
	for _, w := range s.Windows {
		if w.ID == r.window && w.Mapped {
			pid = w.PID
		}
	}
	if pid <= 1 {
		return
	}
	all, err := captureAudio(ctx)
	if err != nil {
		return
	}
	routed := routeAudio(all, s.Windows, procAudioParent)
	next, muted, ok := windowVolumeStep(routed, pid, r.steps)
	if !ok {
		return
	}
	value := strconv.Itoa(next) + "%"
	for _, item := range routed {
		if item.owner == pid {
			_ = audioSet(ctx, item.key, "set-sink-input-volume", value)
		}
	}
	onGTK(func() {
		C.window_media_volume_result(C.uint64_t(r.window), C.int(next), C.gboolean(btoi(muted)))
	})
}
