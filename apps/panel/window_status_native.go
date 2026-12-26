//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "map-pointer.h"
*/
import "C"

import (
	"os"
	"runtime"
	"slices"
	"sync"
	"sync/atomic"
	"time"
	"unicode/utf8"
	"unsafe"

	"mothership-wm/internal/domainipc"
)

var windowStatus struct {
	sync.Mutex
	load     map[int]frameStatus
	captures []capture
	// GTK thread only: what the WM was last told.
	sent map[uint64]frameStatus
}

// The sampler belongs to the Home sample goroutine.
var (
	windowLoads      windowLoad
	windowStatusLive atomic.Bool
)

// windowStatusView returns the windows whose frames the user can see: those of
// the shown Node. Home and an offline Panel have none.
func windowStatusView() []domainipc.Window {
	if active == nil {
		return nil
	}
	s := audioSelection(active)
	if !s.WMReady || audioNodeSelected(s) == "" {
		return nil
	}
	return s.Windows
}

// sampleWindowLoad runs on the one-second Home tick and reads processes only
// when a shown frame could need the answer.
func sampleWindowLoad(host homeSample) {
	if !windowStatusLive.Load() {
		onGTK(syncWindowStatus) // the WM pointer may bind after the first windows
		return
	}
	now := time.Now()
	var load map[int]frameStatus
	if windows := windowStatusView(); len(windows) == 0 {
		windowLoads = windowLoad{}
		windowStatus.Lock()
		load = quietLoads(windowStatus.load)
		windowStatus.Unlock()
	} else if !windowLoads.due(now, host.cpuPct) {
		return
	} else {
		load = windowLoads.update(readProcesses("/proc", uint64(os.Getpagesize())), windows, now,
			runtime.NumCPU(), uint64(host.total*(1<<30)))
	}
	windowStatus.Lock()
	changed := !mapsEqual(load, windowStatus.load)
	windowStatus.load = load
	windowStatus.Unlock()
	if changed {
		onGTK(syncWindowStatus)
	}
}

func mapsEqual(a, b map[int]frameStatus) bool {
	if len(a) != len(b) {
		return false
	}
	for k, v := range a {
		if b[k] != v {
			return false
		}
	}
	return true
}

// windowStatusCaptures takes the privacy lamp's live streams.
func windowStatusCaptures(all []capture) {
	windowStatus.Lock()
	same := slices.Equal(all, windowStatus.captures)
	windowStatus.captures = slices.Clone(all)
	windowStatus.Unlock()
	if !same {
		onGTK(syncWindowStatus)
	}
}

// syncWindowStatus sends the WM each window status that changed. GTK thread.
func syncWindowStatus() {
	available := C.map_pointer_window_status_available() != 0
	windowStatusLive.Store(available)
	if !available || active == nil {
		windowStatus.sent = nil
		return
	}
	active.mu.Lock()
	ready := active.online && active.state.WMReady
	s := domainipc.Snapshot{Windows: slices.Clone(active.state.Windows), Agents: slices.Clone(active.state.Agents)}
	active.mu.Unlock()
	if !ready {
		return
	}
	windowStatus.Lock()
	load, captures := windowStatus.load, slices.Clone(windowStatus.captures)
	windowStatus.Unlock()
	want := windowStatuses(s, load, captureOwners(captures, s.Windows, procAudioParent))
	live := make(map[uint64]bool, len(s.Windows))
	for _, w := range s.Windows {
		live[w.ID] = true
	}
	for id := range windowStatus.sent {
		if _, shown := want[id]; !shown && live[id] {
			sendWindowStatus(id, frameStatus{})
		}
	}
	for id, status := range want {
		if windowStatus.sent[id] != status {
			sendWindowStatus(id, status)
		}
	}
	windowStatus.sent = want
}

func sendWindowStatus(id uint64, s frameStatus) {
	note := s.note
	for len(note) > 128 {
		_, size := utf8.DecodeLastRuneInString(note)
		note = note[:len(note)-size]
	}
	text := C.CString(note)
	defer C.free(unsafe.Pointer(text))
	// MOTHERSHIP_MAP_POINTER_V1_WINDOW_FLAG_*
	flags := btoi(s.hotCPU) | btoi(s.hotRAM)<<1 | btoi(s.captures&captureMic != 0)<<2 | btoi(s.captures&captureCam != 0)<<3 |
		btoi(s.load)<<4 | btoi(s.highCPU)<<5 | btoi(s.highRAM)<<6
	C.map_pointer_set_window_status(C.uint64_t(id), C.uint32_t(s.cpu), C.uint32_t(s.ram), C.uint32_t(flags), text)
}
