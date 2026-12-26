//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
void home_dock_status_post(const char *);
void systems_board_capture(const char *);
*/
import "C"

import (
	"bufio"
	"context"
	"encoding/json"
	"os"
	"os/exec"
	"slices"
	"time"
	"unsafe"
)

// privacyMic asks for a microphone sample; the Systems `pactl subscribe`
// sends it on source-output, source and server events.
var privacyMic = make(chan struct{}, 1)

func privacyMicChanged() {
	select {
	case privacyMic <- struct{}{}:
	default:
	}
}

type cameraReport struct {
	caps    []capture
	failure string
}

// ownCapture reports whether a stream belongs to the Panel or one of its
// helpers (the parec monitor readers), which never light the lamp.
func ownCapture(pid int) bool {
	self := os.Getpid()
	return pid == self || (pid > 0 && procAudioParent(pid) == self)
}

// runPrivacy keeps the privacy lamp current from event-driven watches only:
// microphone streams through pactl, camera links through pw-dump --monitor.
func runPrivacy(ctx context.Context) {
	cameras := make(chan cameraReport, 1)
	go superviseCameras(ctx, cameras)
	privacyMicChanged()
	var tracker captureTracker
	var mic []capture
	var camera cameraReport
	lastPost, lastLine := "", ""
	for {
		select {
		case <-ctx.Done():
			return
		case <-privacyMic:
			// Coalesce a burst of stream events into one sample.
			select {
			case <-time.After(120 * time.Millisecond):
			case <-ctx.Done():
				return
			}
			select {
			case <-privacyMic:
			default:
			}
			mic = sampleMicCaptures(ctx)
		case camera = <-cameras:
		}
		all := append(slices.Clone(mic), camera.caps...)
		windowStatusCaptures(all)
		groups, started := tracker.groups(all, time.Now())
		post := statusPost(groups, started)
		line := systemsCaptureLine(groups, camera.failure)
		if post == lastPost && line == lastLine {
			continue
		}
		lastPost, lastLine = post, line
		onGTK(func() {
			p, l := C.CString(post), C.CString(line)
			C.home_dock_status_post(p)
			C.systems_board_capture(l)
			C.free(unsafe.Pointer(p))
			C.free(unsafe.Pointer(l))
		})
	}
}

// sampleMicCaptures lists live microphone streams. Without pactl or a
// server it reports none; the Sound module already names that problem.
func sampleMicCaptures(ctx context.Context) []capture {
	run, cancel := context.WithTimeout(ctx, 2500*time.Millisecond)
	defer cancel()
	outputs, err := exec.CommandContext(run, "pactl", "--format=json", "list", "source-outputs").Output()
	if err != nil {
		return nil
	}
	sources, err := exec.CommandContext(run, "pactl", "--format=json", "list", "sources").Output()
	if err != nil {
		return nil
	}
	caps, err := micCaptures(outputs, sources, ownCapture)
	if err != nil {
		return nil
	}
	return caps
}

// superviseCameras restarts the camera watch with back-off, like the
// Systems sound watch. While it cannot run, no camera counts and Systems
// names the reason.
func superviseCameras(ctx context.Context, report chan cameraReport) {
	send := func(r cameraReport) {
		select {
		case <-report:
		default:
		}
		select {
		case report <- r:
		case <-ctx.Done():
		}
	}
	wait := time.Second
	for ctx.Err() == nil {
		started := time.Now()
		if _, err := exec.LookPath("pw-dump"); err != nil {
			send(cameraReport{failure: "pw-dump not found"})
		} else {
			failure := watchCameras(ctx, send)
			send(cameraReport{failure: failure})
		}
		if time.Since(started) > time.Minute {
			wait = time.Second
		}
		select {
		case <-ctx.Done():
			return
		case <-time.After(wait):
		}
		wait = min(wait*2, time.Minute)
	}
}

// watchCameras follows `pw-dump --monitor` and reports the camera captures
// whenever a node, link or client batch changes them.
func watchCameras(ctx context.Context, send func(cameraReport)) string {
	cmd := exec.CommandContext(ctx, "pw-dump", "--monitor", "--no-colors")
	out, err := cmd.StdoutPipe()
	if err != nil {
		return err.Error()
	}
	if err := cmd.Start(); err != nil {
		return err.Error()
	}
	defer func() { _ = cmd.Wait() }()
	decode := json.NewDecoder(bufio.NewReaderSize(out, 64<<10))
	graph := pwGraph{}
	var last []capture
	first := true
	for {
		var batch []pwObject
		if err := decode.Decode(&batch); err != nil {
			_ = cmd.Process.Kill()
			if ctx.Err() != nil {
				return ""
			}
			return "pw-dump stopped"
		}
		if !graph.apply(batch) && !first {
			continue
		}
		caps := graph.cameraCaptures(ownCapture)
		if first || !slices.Equal(caps, last) {
			first = false
			last = caps
			send(cameraReport{caps: caps})
		}
	}
}
