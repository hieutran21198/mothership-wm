//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "readout-board.h"
*/
import "C"

import (
	"time"
	"unsafe"
)

// postReadout hands the Load history and the clock's long date to the
// Panel after each one-second sample.
func postReadout(h *readoutHistory, now time.Time) {
	cpu, ram := h.series()
	var ccpu, cram [readoutHistoryLen]C.double
	for i := range cpu {
		ccpu[i], cram[i] = C.double(cpu[i]), C.double(ram[i])
	}
	cpuText, ramText := h.summary()
	a, b, day := C.CString(cpuText), C.CString(ramText), C.CString(readoutDay(now))
	C.readout_board_post(&ccpu[0], &cram[0], C.int(readoutHistoryLen), a, b, day)
	C.free(unsafe.Pointer(a))
	C.free(unsafe.Pointer(b))
	C.free(unsafe.Pointer(day))
}

// panelCalendarPage fills 42 Monday-first cells for the month offset from
// today's (negative days belong to adjacent months) and its title. It
// returns today's cell, or -1.
//
//export panelCalendarPage
func panelCalendarPage(offset C.int, cells *C.int, title *C.char, size C.int) C.int {
	page := calendarPage(time.Now(), int(offset))
	out := unsafe.Slice(cells, 42)
	for i, d := range page.cells() {
		out[i] = C.int(d)
	}
	if size > 0 {
		dst := unsafe.Slice((*byte)(unsafe.Pointer(title)), int(size))
		n := copy(dst[:size-1], page.title)
		dst[n] = 0
	}
	return C.int(page.today)
}
