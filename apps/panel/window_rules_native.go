//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
void window_rules_clear(void);
void window_rules_add(const char *app,int condition,const char *text);
void window_rules_loaded(void);
*/
import "C"

import (
	"unsafe"
)

// pushWindowRules hands the saved table to the C module, which sends it to
// the WM now and after each reconnect. GTK thread only.
func pushWindowRules(rules []windowRule) {
	C.window_rules_clear()
	for _, r := range rules {
		app, text := C.CString(r.App), C.CString(r.Text)
		C.window_rules_add(app, C.int(r.Cond), text)
		C.free(unsafe.Pointer(app))
		C.free(unsafe.Pointer(text))
	}
	C.window_rules_loaded()
}

// panelSaveWindowRules writes the draft from the Window Rules board. It
// returns a malloc'd message the caller frees, or NULL after the write.
//
//export panelSaveWindowRules
func panelSaveWindowRules(count C.int, apps **C.char, conditions *C.int, texts **C.char) *C.char {
	n := int(count)
	if n < 0 || n > maxWindowRules {
		return C.CString("Could not save Window Rules: too many rules.")
	}
	rules := make([]windowRule, n)
	if n > 0 {
		a := unsafe.Slice(apps, n)
		c := unsafe.Slice(conditions, n)
		t := unsafe.Slice(texts, n)
		for i := range rules {
			rules[i] = windowRule{App: C.GoString(a[i]), Cond: int(c[i]), Text: C.GoString(t[i])}
		}
	}
	if err := preferences.saveWindowRules(preferencePaths.user, rules); err != nil {
		if err == errWindowRuleFields {
			return C.CString(err.Error())
		}
		return C.CString("Could not save Window Rules: " + err.Error())
	}
	pushWindowRules(preferences.windowRules)
	return nil
}
