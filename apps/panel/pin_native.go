//go:build linux && cgo && panel

package main

/*
#include <stdint.h>
#include <stdlib.h>
void panel_home_notice(const char *);
*/
import "C"

import (
	"unsafe"

	"mothership-wm/internal/domainipc"
)

// pinNoticeSource resolves the source Node and app name from the live snapshot.
func pinNoticeSource(state domainipc.Snapshot, id uint64, appID string) (source, name string) {
	source = noticeHome
	for _, w := range state.Windows {
		if w.ID != id {
			continue
		}
		source = w.Domain
		if source == "" {
			source = noticeDefault
		}
		break
	}
	name = appID
	if entry := entryForAppID(appID); entry != "" {
		name = entryName(entry)
	}
	if name == "" {
		name = "App"
	}
	return source, name
}

// panelPinNotice logs one System notice in the window's Node when a window
// is pinned. It runs on the GTK thread.
//
//export panelPinNotice
func panelPinNotice(id C.uint64_t, title, app *C.char) {
	state := notificationSnapshot()
	source, name := pinNoticeSource(state, uint64(id), C.GoString(app))
	receiveNotification(notification{Source: source, App: "System", Title: "Window pinned",
		Body: pinNoticeBody(name, C.GoString(title))}, state)
}

// panelPinActivate connects to the pinned window's current Node and focuses it.
//
//export panelPinActivate
func panelPinActivate(id C.uint64_t) {
	active.mu.Lock()
	session := active.state.Session
	active.mu.Unlock()
	active.submitCommand(domainipc.FocusWindowMethod, domainipc.WindowRef{Session: session, WindowID: uint64(id)}, 0, func(err error) {
		if err = windowCommandError(err); err != nil {
			c := C.CString("Could not open the pinned window: " + err.Error())
			C.panel_home_notice(c)
			C.free(unsafe.Pointer(c))
		}
	})
}
