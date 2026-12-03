//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "transmit-picker.h"
void panel_transmit_open(unsigned serial, const char *rows);
void map_pointer_stop_transmit(unsigned session);
*/
import "C"

import (
	"context"
	"errors"
	"fmt"
	"net"
	"os"
	"path/filepath"
	"strconv"
	"sync"
	"syscall"
	"time"
	"unsafe"

	"mothership-wm/internal/domainipc"
	"mothership-wm/internal/transmit"
)

// The picker answers within a minute; the backend gives up a little later.
const transmitPickTimeout = 60 * time.Second

type transmitAnswer struct {
	index int
	hold  bool
}

var transmitState = struct {
	sync.Mutex
	ids      map[string]uint64 // foreign-toplevel identifier → Window ID
	serial   uint32
	pending  map[uint32]chan transmitAnswer
	holdNext bool
	holding  map[uint32]bool // live sessions that hold toasts
	held     int
	lastLine string // the last confirmed choice, offered once to a follow-up
	lastHold bool
	lastAt   time.Time
}{ids: map[string]uint64{}, pending: map[uint32]chan transmitAnswer{}, holding: map[uint32]bool{}}

//export panelTransmitWindow
func panelTransmitWindow(identifier *C.char, hi, lo C.uint) {
	transmitState.Lock()
	transmitState.ids[C.GoString(identifier)] = uint64(hi)<<32 | uint64(lo)
	transmitState.Unlock()
}

//export panelTransmitWindowGone
func panelTransmitWindowGone(hi, lo C.uint) {
	id := uint64(hi)<<32 | uint64(lo)
	transmitState.Lock()
	for k, v := range transmitState.ids {
		if v == id {
			delete(transmitState.ids, k)
		}
	}
	transmitState.Unlock()
}

// panelTransmitSession runs on the GTK thread for every session the WM
// reports. A session that starts after the picker asked to hold toasts
// holds them until it ends.
//
//export panelTransmitSession
func panelTransmitSession(session C.uint, hi, lo C.uint, connector *C.char, live C.int) {
	C.transmit_session_update(session, C.guint64(uint64(hi)<<32|uint64(lo)), connector, live)
	transmitState.Lock()
	id := uint32(session)
	if live != 0 {
		if transmitState.holdNext {
			transmitState.holding[id] = true
			transmitState.holdNext = false
		}
	} else {
		delete(transmitState.holding, id)
	}
	ended := len(transmitState.holding) == 0 && transmitState.held > 0
	held := transmitState.held
	if len(transmitState.holding) == 0 {
		transmitState.held = 0
	}
	transmitState.Unlock()
	if ended {
		systemNotice("Transmit ended", fmt.Sprintf("%d notification%s held while transmitting %s in the Notification Log.",
			held, plural(held), map[bool]string{true: "are", false: "is"}[held != 1]))
	}
}

func plural(n int) string {
	if n == 1 {
		return ""
	}
	return "s"
}

// transmitHolding reports whether a toast should stay in the log only, and
// counts it. GTK thread.
func transmitHolding() bool {
	transmitState.Lock()
	defer transmitState.Unlock()
	if len(transmitState.holding) == 0 {
		return false
	}
	transmitState.held++
	return true
}

//export panelTransmitAnswer
func panelTransmitAnswer(serial C.uint, index, hold C.int) {
	transmitState.Lock()
	reply := transmitState.pending[uint32(serial)]
	delete(transmitState.pending, uint32(serial))
	transmitState.Unlock()
	if reply != nil {
		reply <- transmitAnswer{index: int(index), hold: hold != 0}
	}
}

// panelTransmitStopAll ends every transmission from the Sound board.
//
//export panelTransmitStopAll
func panelTransmitStopAll() {
	C.map_pointer_stop_transmit(0)
}

func serveTransmit(ctx context.Context, runtime string, c *controller) (func(), error) {
	backend, err := strconv.Atoi(os.Getenv(transmit.BackendEnv))
	if err != nil || backend <= 0 {
		return nil, errors.New("no ScreenCast backend in this session")
	}
	address := &net.UnixAddr{Name: filepath.Join(runtime, transmit.Socket), Net: "unixpacket"}
	listener, err := net.ListenUnix(address.Net, address)
	if errors.Is(err, syscall.EADDRINUSE) && staleSocket(address.Name) {
		_ = os.Remove(address.Name)
		listener, err = net.ListenUnix(address.Net, address)
	}
	if err != nil {
		return nil, err
	}
	if err := os.Chmod(address.Name, 0600); err != nil {
		listener.Close()
		return nil, err
	}
	done := make(chan struct{})
	stop := context.AfterFunc(ctx, func() { _ = listener.Close() })
	go func() {
		defer close(done)
		for {
			conn, err := listener.AcceptUnix()
			if err != nil {
				return
			}
			go handleTransmit(ctx, conn, backend, c)
		}
	}()
	return func() {
		stop()
		_ = listener.Close()
		<-done
	}, nil
}

// descendsFrom reports whether pid is the backend or one of its children
// within a few generations (the chooser runs through /bin/sh -c).
func descendsFrom(pid, backend int) bool {
	for i := 0; i < 4 && pid > 1; i++ {
		if pid == backend {
			return true
		}
		pid = procAudioParent(pid)
	}
	return false
}

func handleTransmit(ctx context.Context, conn *net.UnixConn, backend int, c *controller) {
	defer conn.Close()
	stop := context.AfterFunc(ctx, func() { _ = conn.Close() })
	defer stop()
	_ = conn.SetReadDeadline(time.Now().Add(domainipc.Timeout))
	packet, err := domainipc.Read(conn)
	if err != nil {
		return
	}
	peer, err := conn.SyscallConn()
	if err != nil {
		return
	}
	var cred *syscall.Ucred
	if peer.Control(func(fd uintptr) { cred, _ = syscall.GetsockoptUcred(int(fd), syscall.SOL_SOCKET, syscall.SO_PEERCRED) }) != nil ||
		cred == nil || cred.Uid != uint32(os.Geteuid()) || !descendsFrom(int(cred.Pid), backend) {
		_ = transmit.Answer(conn, "", errors.New("only the session's ScreenCast backend can ask to transmit"))
		return
	}
	sources, err := transmit.Request(packet)
	if err != nil || len(sources) == 0 {
		_ = transmit.Answer(conn, "", errors.New("nothing to transmit"))
		return
	}
	if line, hold, ok := transmitRepeat(sources, time.Now()); ok {
		transmitState.Lock()
		transmitState.holdNext = hold
		transmitState.Unlock()
		_ = transmit.Answer(conn, line, nil)
		return
	}
	var windows []domainipc.Window
	if _, reply, closeConn, err := connection(c.ctx, c.path, domainipc.SnapshotMethod, 1, domainipc.Empty{}); err == nil {
		closeConn()
		if snapshot, err := domainipc.Decode[domainipc.Snapshot](reply.Body); err == nil {
			windows = snapshot.Windows
		}
	}
	transmitState.Lock()
	ids := make(map[string]uint64, len(transmitState.ids))
	for k, v := range transmitState.ids {
		ids[k] = v
	}
	transmitState.serial++
	serial := transmitState.serial
	answer := make(chan transmitAnswer, 1)
	transmitState.pending[serial] = answer
	transmitState.Unlock()
	rows := transmitRows(sources, ids, windows)
	wire := transmitWire(rows)
	onGTK(func() {
		text := C.CString(wire)
		defer C.free(unsafe.Pointer(text))
		C.panel_transmit_open(C.uint(serial), text)
	})
	timer := time.NewTimer(transmitPickTimeout)
	defer timer.Stop()
	choice := ""
	select {
	case a := <-answer:
		if a.index >= 0 && a.index < len(rows) {
			choice = rows[a.index].Line
			transmitState.Lock()
			transmitState.holdNext = a.hold
			transmitState.lastLine, transmitState.lastHold, transmitState.lastAt = choice, a.hold, time.Now()
			transmitState.Unlock()
		}
	case <-timer.C:
		onGTK(func() { C.transmit_picker_cancel(C.uint(serial)) })
	case <-ctx.Done():
	}
	transmitState.Lock()
	delete(transmitState.pending, serial)
	transmitState.Unlock()
	_ = transmit.Answer(conn, choice, nil)
}

// transmitRepeat answers a follow-up request with the choice just confirmed
// when that source is still offered, and forgets it either way.
func transmitRepeat(sources []transmit.Source, now time.Time) (string, bool, bool) {
	transmitState.Lock()
	defer transmitState.Unlock()
	line, hold, at := transmitState.lastLine, transmitState.lastHold, transmitState.lastAt
	transmitState.lastLine = ""
	if !repeatOffered(line, at, sources, now) {
		return "", false, false
	}
	return line, hold, true
}
