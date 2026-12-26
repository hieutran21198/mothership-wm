//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "map-pointer.h"
*/
import "C"

import (
	"maps"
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
	units    map[uint64]uint64 // from the WM: the shared frame each window is in
	regroup  bool              // units changed since the last read
	totals   map[uint64]frameStatus
	// GTK thread only: what the WM was last told.
	sent, sentTotals map[uint64]frameStatus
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
	windowStatus.Lock()
	regroup, units := windowStatus.regroup, maps.Clone(windowStatus.units)
	windowStatus.Unlock()
	var load map[int]frameStatus
	var totals map[uint64]frameStatus
	if windows := windowStatusView(); len(windows) == 0 {
		windowLoads = windowLoad{}
		windowStatus.Lock()
		load, totals = quietLoads(windowStatus.load), quietLoads(windowStatus.totals)
		windowStatus.Unlock()
	} else if !regroup && !windowLoads.due(now, host.cpuPct) {
		return
	} else {
		windowLoads.units = units
		load = windowLoads.update(readProcesses("/proc", uint64(os.Getpagesize())), windows, now,
			runtime.NumCPU(), uint64(host.total*(1<<30)))
		totals = windowLoads.totals
	}
	windowStatus.Lock()
	changed := !maps.Equal(load, windowStatus.load) || !maps.Equal(totals, windowStatus.totals)
	windowStatus.load, windowStatus.totals = load, totals
	if maps.Equal(units, windowStatus.units) {
		windowStatus.regroup = false
	}
	windowStatus.Unlock()
	if changed {
		onGTK(syncWindowStatus)
	}
}

// panelWindowUnit records which shared frame the WM shows a window in. The
// next Home tick measures the frame.
//
//export panelWindowUnit
func panelWindowUnit(window, unit C.uint64_t) {
	windowStatus.Lock()
	_, shared := windowStatus.units[uint64(window)]
	if unit == 0 {
		delete(windowStatus.units, uint64(window))
	} else {
		if windowStatus.units == nil {
			windowStatus.units = make(map[uint64]uint64)
		}
		windowStatus.units[uint64(window)] = uint64(unit)
		windowStatus.regroup = true
	}
	windowStatus.Unlock()
	if shared && unit == 0 {
		onGTK(syncWindowStatus) // a window alone has no total
	}
}

// panelSaveFrameLoadTotal keeps the choice made on a frame. The WM already
// shows it, so a failed save only costs the next start.
//
//export panelSaveFrameLoadTotal
func panelSaveFrameLoadTotal(on C.gboolean) {
	if err := preferences.saveFrameLoadTotal(preferencePaths.user, on != 0); err != nil {
		configWarning("could not save the frame's CPU and RAM choice: %v", err)
	}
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
		windowStatus.sent, windowStatus.sentTotals = nil, nil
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
	totals := windowTotals(s.Windows, windowStatus.units, windowStatus.totals, windowStatus.sentTotals)
	for id := range windowStatus.sentTotals {
		if _, live := totals[id]; !live {
			delete(windowStatus.units, id) // its window is gone
		}
	}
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
	if C.map_pointer_window_total_available() == 0 {
		windowStatus.sentTotals = nil
		return
	}
	for id, total := range totals {
		if old, told := windowStatus.sentTotals[id]; !told || old != total {
			C.map_pointer_set_window_total(C.uint64_t(id), C.uint32_t(total.cpu), C.uint32_t(total.ram), C.uint32_t(total.flags()))
		}
	}
	windowStatus.sentTotals = totals
}

// flags are MOTHERSHIP_MAP_POINTER_V1_WINDOW_FLAG_* bits.
func (s frameStatus) flags() int {
	return btoi(s.hotCPU) | btoi(s.hotRAM)<<1 | btoi(s.captures&captureMic != 0)<<2 | btoi(s.captures&captureCam != 0)<<3 |
		btoi(s.load)<<4 | btoi(s.highCPU)<<5 | btoi(s.highRAM)<<6
}

func sendWindowStatus(id uint64, s frameStatus) {
	note := s.note
	for len(note) > 128 {
		_, size := utf8.DecodeLastRuneInString(note)
		note = note[:len(note)-size]
	}
	text := C.CString(note)
	defer C.free(unsafe.Pointer(text))
	C.map_pointer_set_window_status(C.uint64_t(id), C.uint32_t(s.cpu), C.uint32_t(s.ram), C.uint32_t(s.flags()), text)
}
