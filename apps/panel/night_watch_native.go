//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
void power_night_configure(int,int,int,int);
*/
import "C"

// pushNightWatch hands the saved Night watch to the C power module, which
// owns the schedule clock and the WM request. GTK thread only.
func pushNightWatch(cfg nightWatchConfig) {
	C.power_night_configure(C.int(cfg.Mode), C.int(cfg.Kelvin), C.int(cfg.Start), C.int(cfg.End))
}

// panelSaveNightWatch stores a choice from the Power board. It returns a
// malloc'd message the caller frees, or NULL.
//
//export panelSaveNightWatch
func panelSaveNightWatch(mode, kelvin C.int) *C.char {
	if err := preferences.saveNightWatch(preferencePaths.user, int(mode), int(kelvin)); err != nil {
		return C.CString("Could not save Night watch: " + err.Error())
	}
	return nil
}

// panelPowerNotice logs one Mothership · System notice from the power watch.
//
//export panelPowerNotice
func panelPowerNotice(title, body *C.char) {
	state := notificationSnapshot()
	receiveNotification(notification{Source: noticeHome, App: "System", Title: C.GoString(title),
		Body: C.GoString(body)}, state)
}
