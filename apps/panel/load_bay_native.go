//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "load-bay.h"
*/
import "C"

import (
	"os"
	"sync"
	"time"
	"unsafe"

	"mothership-wm/internal/domainipc"
)

var bay struct {
	sync.Mutex
	state loadBay
	last  time.Time
}

// sampleLoadBay reads every process once and posts the ranked rows. It runs
// on the one-second Home tick only while the bay is open.
func sampleLoadBay() {
	stat, err := os.ReadFile("/proc/stat")
	if err != nil {
		return
	}
	procs := readProcesses("/proc", uint64(os.Getpagesize()))
	active.mu.Lock()
	windows := append([]domainipc.Window(nil), active.state.Windows...)
	active.mu.Unlock()
	bay.Lock()
	// The opening read and the next tick can land close together; a short
	// delta would turn one clock tick into a large share.
	if time.Since(bay.last) < 500*time.Millisecond {
		bay.Unlock()
		return
	}
	bay.last = time.Now()
	bay.state.update(procs, windows, hostCPUTicks(string(stat)))
	rows := bay.state.rank(false)
	postLoadBayLocked(rows)
	bay.Unlock()
}

func postLoadBayLocked(rows []loadRow) {
	text := C.CString(loadRowsText(rows))
	C.load_bay_post(text, C.int(bay.state.apps), C.int(bay.state.processes), C.int(bay.state.mode), C.int(bay.state.sort))
	C.free(unsafe.Pointer(text))
}

func loadBaySampling() bool { return C.load_bay_sampling() != 0 }

//export panelLoadBayOpened
func panelLoadBayOpened() {
	// Rows appear at once; CPU shares need the next tick for a delta, not
	// one measured across the time the bay was closed.
	bay.Lock()
	bay.state.prevTicks = nil
	bay.last = time.Time{}
	bay.Unlock()
	go sampleLoadBay()
}

//export panelLoadBayView
func panelLoadBayView(mode, by C.int) {
	bay.Lock()
	defer bay.Unlock()
	bay.state.setView(loadMode(mode), loadSort(by))
	postLoadBayLocked(bay.state.rank(true))
}

// panelLoadBayTerminal opens the system monitor through the installed app
// launch policy; the window lands in the Home Inbox like any Home launch.
//
//export panelLoadBayTerminal
func panelLoadBayTerminal() {
	_, session := launchDestination()
	if err := launchPanelApp(nil, "btop.desktop", "btop", false, "", session); err != nil {
		panelNotice("Terminal: " + err.Error())
	}
}
