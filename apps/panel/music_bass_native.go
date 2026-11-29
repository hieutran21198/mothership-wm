//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "map_hud.h"
*/
import "C"

import (
	"bufio"
	"context"
	"encoding/binary"
	"io"
	"math"
	"os/exec"
	"strconv"
	"unsafe"
)

type bassCapture struct {
	index  uint32
	cancel context.CancelFunc
}

// bassRuns is owned by the runComms goroutine.
var bassRuns = map[string]*bassCapture{}

// syncBass keeps one monitor capture per Node in want (Node → sink input)
// and stops the rest. nil stops every capture.
func syncBass(ctx context.Context, want map[string]uint32) {
	for name, run := range bassRuns {
		if index, ok := want[name]; !ok || index != run.index {
			run.cancel()
			delete(bassRuns, name)
		}
	}
	for name, index := range want {
		if _, ok := bassRuns[name]; ok {
			continue
		}
		capture, cancel := context.WithCancel(ctx)
		bassRuns[name] = &bassCapture{index: index, cancel: cancel}
		go runBass(capture, name, index)
	}
}

// runBass monitors one sink input at 8 kHz mono and posts a frame per hop.
// Without parec or the stream, the zone keeps its procedural beat.
func runBass(ctx context.Context, name string, index uint32) {
	analyzer := newBassAnalyzer()
	readAudioMonitor(ctx, index, bassHop, func(hop []float32) {
		postBass(name, analyzer.frame(hop))
	})
}

func readAudioMonitor(ctx context.Context, index uint32, size int, samples func([]float32)) {
	cmd := exec.CommandContext(ctx, "parec", "--monitor-stream="+strconv.FormatUint(uint64(index), 10),
		"--raw", "--format=float32le", "--rate="+strconv.Itoa(bassRate), "--channels=1", "--latency-msec=20")
	out, err := cmd.StdoutPipe()
	if err != nil || cmd.Start() != nil {
		return
	}
	defer func() { _ = cmd.Wait() }()
	read := bufio.NewReaderSize(out, size*4*4)
	raw := make([]byte, size*4)
	hop := make([]float32, size)
	for {
		if _, err := io.ReadFull(read, raw); err != nil {
			return
		}
		for i := range hop {
			hop[i] = math.Float32frombits(binary.LittleEndian.Uint32(raw[i*4:]))
		}
		samples(hop)
	}
}

func postBass(name string, f bassFrame) {
	onGTK(func() {
		var bands [bassBands]C.double
		for i, v := range f.Bands {
			bands[i] = C.double(v)
		}
		c := C.CString(name)
		C.map_hud_music_levels(c, C.double(f.Sub), C.double(f.Kick), &bands[0])
		C.free(unsafe.Pointer(c))
	})
}
