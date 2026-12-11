//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "native.h"
#include "map_hud.h"
int notice_connect_bus(const char *);
int map_pointer_mark_window_attention(uint64_t);
void notice_disconnect_bus(void);
*/
import "C"

import (
	"fmt"
	"slices"
	"time"
	"unsafe"

	"mothership-wm/internal/domainipc"
)

// Both launcher-owned notifications and the GTK log mutate this on the GTK thread.
var panelNotices notificationLog
var displayedBusNotice uint32
var previousNoticeCounts = map[string]int{}

func sourceLabel(s string) string {
	switch s {
	case noticeHome:
		return "Home"
	case noticeDefault:
		return "Default Node"
	case noticeVoid:
		return "From the Void"
	default:
		return s
	}
}

func cNoticeStrings(args []string, f func([]*C.char)) {
	ptr := make([]*C.char, len(args))
	for i, v := range args {
		ptr[i] = C.CString(v)
		defer C.free(unsafe.Pointer(ptr[i]))
	}
	f(ptr)
}

func mapNoticeSource(s string) bool {
	return s != noticeHome && s != noticeDefault && s != noticeVoid
}

func setSourceNoticeCount(source string, count int) {
	cNoticeStrings([]string{source}, func(v []*C.char) {
		C.notice_set_source_count(v[0], C.int(count))
		if mapNoticeSource(source) {
			C.map_hud_notice_count(v[0], C.uint(count))
		}
	})
}

func renderNotificationLog() {
	var order []string
	groups := make(map[string][]notification)
	for _, n := range panelNotices.entries {
		if _, seen := groups[n.Source]; !seen {
			order = append(order, n.Source)
		}
		groups[n.Source] = append(groups[n.Source], n)
	}
	counts := map[string]int{}
	total, pending := 0, 0
	visible := C.notice_log_visible() != 0
	if visible {
		C.notice_log_begin()
	}
	for _, source := range order {
		entries := groups[source]
		unread := 0
		for _, n := range entries {
			if n.approval.pending() {
				pending++
				if n.Read {
					total++
				}
			}
			if !n.Read {
				unread++
			}
		}
		total += unread
		counts[source] = unread
		if !visible {
			continue
		}
		label := sourceLabel(source)
		heading := label
		if source == noticeHome {
			heading = "Mothership"
		}
		cNoticeStrings([]string{source, label, heading}, func(s []*C.char) {
			C.notice_log_group(s[0], s[1], s[2], C.int(unread), C.gboolean(cBool(source != noticeVoid)))
		})
		for _, app := range groupNotificationApps(entries) {
			cNoticeStrings([]string{app.name}, func(s []*C.char) {
				C.notice_log_app(s[0])
			})
			for _, n := range app.entries {
				cNoticeStrings([]string{n.Title, n.Body, n.Received.Local().Format("02 Jan 15:04")}, func(s []*C.char) {
					C.notice_log_row(C.guint(n.id), s[0], s[1], s[2], cBool(!n.Read))
				})
			}
		}
	}
	if visible {
		C.notice_log_end()
	}
	C.notice_unread_count(C.int(total))
	C.notice_pending_approvals(C.int(pending))
	C.notice_refresh_toast_approval()
	for source, count := range counts {
		if count != previousNoticeCounts[source] {
			setSourceNoticeCount(source, count)
		}
	}
	for source := range previousNoticeCounts {
		if _, ok := counts[source]; !ok {
			setSourceNoticeCount(source, 0)
		}
	}
	previousNoticeCounts = counts
}

func notificationSnapshot() domainipc.Snapshot {
	if active == nil {
		return domainipc.Snapshot{}
	}
	active.mu.Lock()
	defer active.mu.Unlock()
	state := active.state
	state.Windows = append([]domainipc.Window(nil), state.Windows...)
	state.Agents = slices.Clone(state.Agents)
	state.Requests = slices.Clone(state.Requests)
	return state
}

func notificationSelectionSource(state domainipc.Snapshot) string {
	if state.Selection.State == "acknowledged" {
		if state.Selection.Domain != "" {
			return state.Selection.Domain
		}
		if state.Selection.View == "home_node" {
			return noticeDefault
		}
	}
	return noticeHome
}

func receiveNotification(n notification, state domainipc.Snapshot) {
	deliverNotification(n, state, false)
}

// deliverNotification logs one notice. everywhere lets a notice addressed
// to the human, such as an agent's request, show its toast in any view
// unless toasts are off or the current Node runs silent.
func deliverNotification(n notification, state domainipc.Snapshot, everywhere bool) {
	n.App = noticeText(n.App, 96)
	n.Title = noticeText(n.Title, 200)
	n.Body = noticeText(n.Body, 640)
	if n.App == "" {
		n.App = "App"
	}
	if n.Title == "" {
		n.Title = "Notification"
	}
	if n.Received.IsZero() {
		n.Received = time.Now()
	}
	panelNotices.prepend(n)
	n = panelNotices.entries[0]
	renderNotificationLog()
	if mapNoticeSource(n.Source) {
		cNoticeStrings([]string{n.Source}, func(s []*C.char) { C.map_hud_notice_received(s[0]) })
	}
	// Silent running keeps every entry and Map pulse but holds the toast.
	// Transmit holds toasts the same way while the user asked it to.
	if !silent.hold() && (showToast(preferences.toastMode, n.Source, notificationSelectionSource(state)) ||
		everywhere && preferences.toastMode != toastOff) && !transmitHolding() {
		displayedBusNotice = n.BusID
		cNoticeStrings([]string{n.Source, sourceLabel(n.Source), n.App, n.Received.Local().Format("15:04"), n.Title, n.Body}, func(s []*C.char) {
			C.notice_show(C.guint(n.id), s[0], s[1], s[2], s[3], s[4], s[5])
		})
	}
}

func openNotificationEntry(id uint32) {
	if n, ok := panelNotices.entry(id); ok {
		cNoticeStrings([]string{n.Source, sourceLabel(n.Source)}, func(s []*C.char) {
			C.panel_open_notice_entry(s[0], s[1], C.guint(id))
		})
	}
}

//export panelActivateNotification
func panelActivateNotification(id C.guint) {
	n, ok := panelNotices.entry(uint32(id))
	if !ok {
		return
	}
	if active == nil || n.window.WindowID == 0 {
		openNotificationEntry(n.id)
		return
	}
	C.panel_prepare_notice_focus()
	focusPanelWindow(n.window, func(err error) {
		if err != nil {
			onGTK(func() { openNotificationEntry(n.id) })
		}
	})
}

//export panelRefreshNotificationLog
func panelRefreshNotificationLog() { renderNotificationLog() }

//export panelMarkNotificationsRead
func panelMarkNotificationsRead(source *C.char) {
	markNotificationsRead(C.GoString(source))

}

func markNotificationsRead(source string) {
	panelNotices.markRead(source)
	renderNotificationLog()
}

//export panelClearNotificationLog
func panelClearNotificationLog(source *C.char) C.int {
	return cBool(clearNotifications(C.GoString(source)) == nil)
}

func clearNotifications(source string) error {
	if err := panelNotices.clear(source); err != nil {
		return fmt.Errorf("Could not clear notifications. History was kept: %w", err)
	}
	renderNotificationLog()
	return nil
}

//export panelMarkNotificationRead
func panelMarkNotificationRead(id C.guint) {
	if panelNotices.markEntryRead(uint32(id)) {
		renderNotificationLog()
	}
}

//export panelDeleteNotification
func panelDeleteNotification(id C.guint) C.int {
	if err := panelNotices.deleteEntry(uint32(id)); err != nil {
		return 0
	}
	renderNotificationLog()
	return 1
}

//export panelShellNotification
func panelShellNotification(title *C.char) {
	receiveNotification(notification{Source: noticeHome, App: "System", Title: C.GoString(title)}, notificationSnapshot())
}

// panelHomeNotice logs one Mothership · System notice from a machine-wide
// watch such as power or Bluetooth.
//
//export panelHomeNotice
func panelHomeNotice(title, body *C.char) {
	receiveNotification(notification{Source: noticeHome, App: "System", Title: C.GoString(title),
		Body: C.GoString(body)}, notificationSnapshot())
}

//export panelAppNotification
func panelAppNotification(id C.uint, pid C.int, name, title, body *C.char) {
	s := notificationSnapshot()
	source, window := notificationOrigin(s, int(pid))
	receiveNotification(notification{BusID: uint32(id), Source: source, App: C.GoString(name),
		Title: C.GoString(title), Body: C.GoString(body), window: window}, s)
	if target := noticeAttentionWindow(source, window); target != 0 {
		C.map_pointer_mark_window_attention(C.uint64_t(target))
	}
}

//export panelAppNotificationEnded
func panelAppNotificationEnded(id C.uint) {
	if displayedBusNotice == uint32(id) {
		displayedBusNotice = 0
		C.notice_toast_close()
	}
}

func closeNotificationBus() { C.notice_disconnect_bus() }

func registerNotificationBus(address string) error {
	c := C.CString(address)
	defer C.free(unsafe.Pointer(c))
	if C.notice_connect_bus(c) == 0 {
		return fmt.Errorf("could not register private notification service")
	}
	return nil
}

// systemNotice logs one System notification for the current view.
func systemNotice(title, body string) {
	state := notificationSnapshot()
	receiveNotification(notification{Source: notificationSelectionSource(state), App: "System",
		Title: title, Body: body}, state)
}

//export panelNodeNotFound
func panelNodeNotFound(slot C.uint) {
	state := notificationSnapshot()
	receiveNotification(notification{Source: notificationSelectionSource(state), App: "System",
		Title: "Node not found", Body: fmt.Sprintf("No Node is assigned to Win+%d.", uint(slot))}, state)
}
