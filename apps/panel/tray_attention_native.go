//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "map_hud.h"
*/
import "C"

import (
	"slices"
	"sync/atomic"
	"unsafe"
)

// GTK thread only: the tray's attention processes and the last Node set sent.
var (
	trayAttentionPIDs []int
	nodeAttentionSent []string
)

// nodeAttentionLive is set while membership changes can alter the set.
var nodeAttentionLive atomic.Bool

//export panelTrayAttention
func panelTrayAttention(pids *C.int, count C.int) {
	trayAttentionPIDs = trayAttentionPIDs[:0]
	if pids != nil && count > 0 {
		for _, pid := range unsafe.Slice(pids, int(count)) {
			trayAttentionPIDs = append(trayAttentionPIDs, int(pid))
		}
	}
	syncNodeAttention()
}

// nodeAttentionMembership recomputes the set on the GTK thread after a
// window, Node or WM change while a tray item or an agent needs attention.
func nodeAttentionMembership() {
	onGTK(syncWindowStatus)
	if nodeAttentionLive.Load() {
		onGTK(syncNodeAttention)
	}
}

func syncNodeAttention() {
	var names []string
	if len(trayAttentionPIDs) > 0 && active != nil {
		if s := audioSelection(active); s.WMReady {
			names = trayAttentionNodes(trayAttentionPIDs, s.Windows, procAudioParent)
		}
	}
	// A Node where an agent waits for the human needs attention the same way.
	waiting := agentAttentionNodes(agentSnapshot(active))
	waiting = append(waiting, coordinatorAttentionNodes()...)
	for _, name := range waiting {
		if !slices.Contains(names, name) {
			names = append(names, name)
		}
	}
	slices.Sort(names)
	nodeAttentionLive.Store(len(trayAttentionPIDs) > 0 || len(waiting) > 0)
	if slices.Equal(names, nodeAttentionSent) {
		return
	}
	nodeAttentionSent = names
	if len(names) == 0 {
		C.map_hud_node_attention(nil)
		return
	}
	list := make([]*C.char, len(names)+1)
	for i, name := range names {
		list[i] = C.CString(name)
		defer C.free(unsafe.Pointer(list[i]))
	}
	C.map_hud_node_attention(&list[0])
}
