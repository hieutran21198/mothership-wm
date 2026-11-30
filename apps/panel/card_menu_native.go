//go:build linux && cgo && panel

package main

/*
#include <stdint.h>
#include <stdlib.h>
#include "card-menu.h"
int panel_default_node_enabled(void);
*/
import "C"

import "unsafe"

// panelCardMoveRows fills Move to Node… on the GTK thread from the current
// desktopd snapshot, with the same destinations as the tractor beam.
//
//export panelCardMoveRows
func panelCardMoveRows(id C.uint64_t) {
	targets, current := beamTargets(notificationSnapshot(), uint64(id), C.panel_default_node_enabled() != 0)
	for _, row := range cardMoveRows(targets, current) {
		node, label, status := C.CString(row.node), C.CString(row.label), C.CString(row.status)
		C.card_menu_add_destination(node, label, status, cBool(row.enabled))
		C.free(unsafe.Pointer(node))
		C.free(unsafe.Pointer(label))
		C.free(unsafe.Pointer(status))
	}
}
