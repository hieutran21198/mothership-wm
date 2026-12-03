//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "map_hud.h"
const char *panel_muster_open(const char *text);
void panel_muster_status(const char *node,const char *status,int amber);
void panel_muster_done(const char *summary);
int map_pointer_layout_query(unsigned serial);
void map_pointer_set_window_size(unsigned hi,unsigned lo,unsigned width,unsigned height);
*/
import "C"

import (
	"context"
	"errors"
	"fmt"
	"os"
	"slices"
	"strings"
	"sync"
	"time"
	"unicode"
	"unicode/utf8"
	"unsafe"

	"mothership-wm/internal/domainipc"
)

const musterRecordEvery = 10 * time.Second

// At most two Nodes launch at a time; each paces its own apps.
const musterParallel = 2

var musterState = struct {
	sync.Mutex
	path     string
	roll     musterRoll // the earlier fleet offered in this session
	offered  bool       // the first Home of the session has been handled
	answered bool       // mustered or switched Off: stop carrying the earlier roll
	running  bool
	last     musterRoll // the roll as last written
	modes    map[string]string
	short    map[string]string // Nodes that came back incomplete, until entered
	progress map[string]string // Node → tag label while mustering
	ghosts   bool              // the offer's ghost ships are on the map
	// One outstanding WM layout query.
	serial uint32
	rows   map[uint64]musterGeom
	reply  chan map[uint64]musterGeom
}{modes: map[string]string{}, short: map[string]string{}, progress: map[string]string{}}

// startMuster loads the earlier roll and records the fleet until the
// session ends, when it writes the roll one last time as ended normally.
// The returned function waits for that last write. ended is done only when
// the session ends, not when the Panel is replaced.
func startMuster(ctx, ended context.Context) func() {
	path := musterPath()
	if path == "" {
		configWarning("muster: no state directory")
		return func() {}
	}
	roll, _, err := readMuster(path)
	musterState.Lock()
	musterState.path = path
	musterState.roll, musterState.last = roll, roll
	musterState.Unlock()
	if err != nil {
		go func() {
			time.Sleep(3 * time.Second)
			onGTK(func() { systemNotice("Muster roll", err.Error()) })
		}()
	}
	musterObserve = musterSeen
	done := make(chan struct{})
	go func() {
		defer close(done)
		tick := time.NewTicker(musterRecordEvery)
		defer tick.Stop()
		for {
			select {
			case <-tick.C:
				musterRecord(false, false)
			case <-ctx.Done():
				musterRecord(true, ended.Err() != nil)
				return
			}
		}
	}()
	return func() {
		select {
		case <-done:
		case <-time.After(3 * time.Second):
		}
	}
}

func musterMode() int {
	return preferences.musterMode
}

// musterSeen runs under the controller lock for every rendered state.
func musterSeen(s domainipc.Snapshot) {
	sel := s.Selection
	acknowledged := sel.State == "acknowledged"
	musterState.Lock()
	if acknowledged && sel.Domain != "" && sel.Mode != "" {
		musterState.modes[sel.Domain] = sel.Mode
	}
	marks := false
	if acknowledged && sel.Domain != "" && musterState.short[sel.Domain] != "" {
		delete(musterState.short, sel.Domain)
		marks = true
	}
	first := acknowledged && sel.View == "home" && !musterState.offered
	if first {
		musterState.offered = true
		if musterState.roll.Session != "" && musterState.roll.Session == s.Session {
			// A replaced Panel: this session already has its fleet.
			musterState.answered = true
			first = false
		}
	}
	musterState.Unlock()
	if marks {
		onGTK(pushMusterMarks)
	}
	if first {
		go musterOffer(true)
	}
}

// musterNodes is the earlier roll limited to Nodes that still exist.
func musterNodes(s domainipc.Snapshot) musterRoll {
	musterState.Lock()
	roll := musterState.roll
	musterState.Unlock()
	roll.Nodes = slices.DeleteFunc(slices.Clone(roll.Nodes), func(n musterNode) bool {
		return !slices.Contains(s.Domains, n.Node)
	})
	return roll
}

// musterOffer shows the board (Ask) or musters at once (Always).
func musterOffer(login bool) bool {
	mode := musterMode()
	if login && mode == musterOff {
		return false
	}
	s := notificationSnapshot()
	roll := musterNodes(s)
	musterState.Lock()
	busy := musterState.running || (login && musterState.answered)
	musterState.Unlock()
	if len(roll.Nodes) == 0 || busy {
		return false
	}
	if login && mode == musterAlways {
		chosen := make([]string, len(roll.Nodes))
		for i, n := range roll.Nodes {
			chosen[i] = n.Node
		}
		go musterRun(chosen)
		return true
	}
	text := musterBoardText(roll, mode, time.Now())
	opened := make(chan bool, 1)
	onGTK(func() {
		c := C.CString(text)
		defer C.free(unsafe.Pointer(c))
		ok := C.panel_muster_open(c) == nil
		if ok {
			musterState.Lock()
			musterState.ghosts = true
			musterState.Unlock()
			pushMusterMarks()
		}
		opened <- ok
	})
	select {
	case ok := <-opened:
		return ok
	case <-time.After(2 * time.Second):
		return false
	}
}

func musterBoardText(roll musterRoll, mode int, now time.Time) string {
	var b strings.Builder
	at := time.Unix(roll.RecordedAt, 0)
	day := at.Format("Mon 2 Jan")
	switch {
	case sameDay(at, now):
		day = "today"
	case sameDay(at, now.AddDate(0, 0, -1)):
		day = "yesterday"
	}
	ended := "session did not end normally"
	if roll.Clean {
		ended = "session ended normally"
	}
	fmt.Fprintf(&b, "Recorded %s %s · %s\t%d\n", at.Format("15:04"), day, ended, mode)
	for _, n := range roll.Nodes {
		chips := make([]string, 0, len(n.Apps))
		for _, a := range n.Apps {
			chips = append(chips, appChip(entryName(a.Entry)))
		}
		fmt.Fprintf(&b, "%s\t%s · %s\t%s\t%s\n", n.Node, stationName(n.Station), layoutName(n.Layout),
			strings.Join(chips, ","), appCount(len(n.Apps)))
	}
	return b.String()
}

func sameDay(a, b time.Time) bool {
	ay, am, ad := a.Date()
	by, bm, bd := b.Date()
	return ay == by && am == bm && ad == bd
}

func stationName(s string) string {
	if s == "" {
		return "BRIDGE"
	}
	return strings.ToUpper(s)
}

func layoutName(mode string) string {
	switch mode {
	case domainipc.FlowHorizontal:
		return "Flow ↔"
	case domainipc.FlowVertical:
		return "Flow ↕"
	case domainipc.Stage:
		return "Stage"
	case domainipc.Tiling:
		return "Tiling"
	case domainipc.Stack:
		return "Stack"
	case domainipc.Float:
		return "Float"
	}
	return "Flow"
}

// appChip is two letters of an app's name: "Ghostty" → "Gh".
func appChip(name string) string {
	var out []rune
	for _, r := range name {
		if unicode.IsLetter(r) || unicode.IsDigit(r) {
			out = append(out, r)
		}
		if len(out) == 2 {
			break
		}
	}
	if len(out) == 0 {
		return "?"
	}
	out[0] = unicode.ToUpper(out[0])
	if len(out) > 1 {
		out[1] = unicode.ToLower(out[1])
	}
	if !utf8.ValidString(string(out)) {
		return "?"
	}
	return string(out)
}

// pushMusterMarks sends the ghost ships and tag compartments. GTK thread.
func pushMusterMarks() {
	s := notificationSnapshot()
	musterState.Lock()
	var b strings.Builder
	seen := map[string]bool{}
	for node, label := range musterState.progress {
		// A Node stays a ghost until its first window joins.
		fmt.Fprintf(&b, "%s\t%d\t%s\t0\n", node, btoi(label == "Queued" || strings.HasPrefix(label, "0/")), label)
		seen[node] = true
	}
	for node, label := range musterState.short {
		if !seen[node] {
			fmt.Fprintf(&b, "%s\t0\t%s\t1\n", node, label)
			seen[node] = true
		}
	}
	if musterState.ghosts {
		live := map[string]bool{}
		for _, w := range s.Windows {
			if w.Mapped && w.Domain != "" {
				live[w.Domain] = true
			}
		}
		for _, n := range musterState.roll.Nodes {
			if !seen[n.Node] && !live[n.Node] && slices.Contains(s.Domains, n.Node) {
				fmt.Fprintf(&b, "%s\t1\t%s\t0\n", n.Node, appCount(len(n.Apps)))
			}
		}
	}
	musterState.Unlock()
	c := C.CString(b.String())
	C.map_hud_muster(c)
	C.free(unsafe.Pointer(c))
}

//export panelMusterReopen
func panelMusterReopen() C.int {
	musterState.Lock()
	ok := !musterState.running && !musterState.answered && len(musterState.roll.Nodes) > 0
	musterState.Unlock()
	if ok {
		go musterOffer(false)
	}
	return C.int(btoi(ok))
}

//export panelMusterLater
func panelMusterLater() {
	musterState.Lock()
	musterState.ghosts = false
	musterState.Unlock()
	pushMusterMarks()
}

//export panelMusterMode
func panelMusterMode(mode C.int) {
	m := int(mode)
	go func() {
		if err := preferences.saveMusterMode(preferencePaths.user, m); err != nil {
			onGTK(func() { systemNotice("Muster roll", "Could not save the setting: "+err.Error()) })
			return
		}
		if m != musterOff {
			return
		}
		musterState.Lock()
		path := musterState.path
		musterState.last = musterRoll{}
		musterState.Unlock()
		if path != "" {
			if err := os.Remove(path); err != nil && !errors.Is(err, os.ErrNotExist) {
				onGTK(func() { systemNotice("Muster roll", "Could not delete the roll: "+err.Error()) })
			}
		}
	}()
}

//export panelMusterAnswer
func panelMusterAnswer(muster C.int, chosen *C.char) {
	if muster == 0 {
		panelMusterLater()
		return
	}
	var nodes []string
	for _, n := range strings.Split(C.GoString(chosen), "\n") {
		if n != "" {
			nodes = append(nodes, n)
		}
	}
	go musterRun(nodes)
}

// musterRun brings the chosen Nodes back, the shown one first.
func musterRun(chosen []string) {
	s := notificationSnapshot()
	roll := musterNodes(s)
	set := map[string]bool{}
	for _, n := range chosen {
		set[n] = true
	}
	nodes := musterOrder(roll, set)
	musterState.Lock()
	if musterState.running || len(nodes) == 0 {
		musterState.Unlock()
		return
	}
	musterState.running, musterState.answered, musterState.ghosts = true, true, false
	for _, n := range nodes {
		musterState.progress[n.Node] = "Queued"
	}
	musterState.Unlock()
	onGTK(pushMusterMarks)
	total, back := 0, 0
	var mu sync.Mutex
	var wg sync.WaitGroup
	slots := make(chan struct{}, musterParallel)
	for _, n := range nodes {
		total += len(n.Apps)
		wg.Add(1)
		go func(n musterNode) {
			defer wg.Done()
			slots <- struct{}{}
			defer func() { <-slots }()
			ok := musterNode1(n, s.Session)
			mu.Lock()
			back += ok
			mu.Unlock()
		}(n)
	}
	wg.Wait()
	musterState.Lock()
	musterState.running = false
	musterState.Unlock()
	summary := fmt.Sprintf("%d Node%s · %d of %d apps", len(nodes), map[bool]string{true: "s", false: ""}[len(nodes) != 1], back, total)
	onGTK(func() {
		pushMusterMarks()
		c := C.CString(summary)
		C.panel_muster_done(c)
		C.free(unsafe.Pointer(c))
	})
	// The Bridge returns to the Node it showed if the user is still on Home.
	if roll.Shown != "" && set[roll.Shown] {
		now := notificationSnapshot()
		if now.Selection.State == "acknowledged" && now.Selection.View == "home" && active != nil {
			active.submitCommand(domainipc.FocusMethod, domainipc.DomainBody{Domain: roll.Shown}, 0, nil)
		}
	}
}

func musterStatus(node, status, tag string, amber bool) {
	musterState.Lock()
	if tag == "" {
		delete(musterState.progress, node)
	} else {
		musterState.progress[node] = tag
	}
	if amber {
		musterState.short[node] = "!"
	}
	musterState.Unlock()
	onGTK(func() {
		c, st := C.CString(node), C.CString(status)
		C.panel_muster_status(c, st, C.int(btoi(amber)))
		C.free(unsafe.Pointer(c))
		C.free(unsafe.Pointer(st))
		pushMusterMarks()
	})
}

// musterNode1 musters one Node and returns how many of its apps are back.
func musterNode1(n musterNode, session string) int {
	if _, busy := loadoutRunning.LoadOrStore(n.Node, true); busy {
		musterStatus(n.Node, "Launching elsewhere", "", false)
		return 0
	}
	defer func() {
		loadoutRunning.Delete(n.Node)
		if active != nil {
			active.rerender()
		}
	}()
	if n.Layout != "" {
		// Best effort: a shown Node keeps the layout the user has now.
		if musterRequest(domainipc.NodeLayoutMethod, domainipc.LayoutBody{Domain: n.Node, Mode: n.Layout}) == nil {
			musterState.Lock()
			if musterState.modes[n.Node] == "" {
				musterState.modes[n.Node] = n.Layout
			}
			musterState.Unlock()
		}
	}
	open := func() []string {
		var out []string
		for _, m := range currentMembers(notificationSnapshot(), n.Node) {
			out = append(out, m.entry)
		}
		return out
	}
	plan := musterPlan(n, open())
	if len(plan) > 0 {
		musterStatus(n.Node, fmt.Sprintf("Launching 0/%d", len(plan)), fmt.Sprintf("0/%d", len(plan)), false)
	}
	failed := launchSequence(n.Node, session, plan, func(done int) {
		musterStatus(n.Node, fmt.Sprintf("Launching %d/%d", done, len(plan)), fmt.Sprintf("%d/%d", done, len(plan)), false)
	})
	// Late windows still join through their launch marker; give the last
	// one a moment before sizes are matched.
	time.Sleep(time.Second)
	members := currentMembers(notificationSnapshot(), n.Node)
	for id, a := range musterSizes(n, members) {
		hi, lo, w, h := C.uint(id>>32), C.uint(uint32(id)), C.uint(a.Width), C.uint(a.Height)
		onGTK(func() { C.map_pointer_set_window_size(hi, lo, w, h) })
	}
	missing := musterPlan(n, open())
	back := len(n.Apps) - len(missing)
	if len(missing) == 0 {
		musterStatus(n.Node, "Ready", "", false)
	} else {
		musterStatus(n.Node, fmt.Sprintf("%d of %d · %d missing", back, len(n.Apps), len(missing)), "", true)
	}
	if len(failed) > 0 {
		body := strings.Join(failed, "; ") + "."
		onGTK(func() {
			receiveNotification(notification{Source: n.Node, App: "System", Title: "Muster incomplete", Body: body},
				notificationSnapshot())
		})
	}
	return back
}

// musterRequest sends one desktopd request outside the controller's
// single pending command, so it never blocks the user's own actions.
func musterRequest(method string, body any) error {
	if active == nil {
		return errors.New("desktopd is unavailable")
	}
	_, reply, done, err := connection(active.ctx, active.path, method, 1, body)
	done()
	if err != nil {
		return err
	}
	if reply.Error != nil {
		return errors.New(reply.Error.Message)
	}
	return nil
}

// musterQueryLayout asks the WM for each window's order and Flow size.
func musterQueryLayout() map[uint64]musterGeom {
	ch := make(chan map[uint64]musterGeom, 1)
	musterState.Lock()
	musterState.serial++
	serial := musterState.serial
	musterState.rows = map[uint64]musterGeom{}
	musterState.reply = ch
	musterState.Unlock()
	sent := make(chan bool, 1)
	onGTK(func() { sent <- C.map_pointer_layout_query(C.uint(serial)) != 0 })
	select {
	case ok := <-sent:
		if !ok {
			return nil
		}
	case <-time.After(2 * time.Second):
		return nil
	}
	select {
	case rows := <-ch:
		return rows
	case <-time.After(2 * time.Second):
		return nil
	}
}

//export panelMusterLayoutRow
func panelMusterLayoutRow(serial, hi, lo, order, width, height C.uint) {
	musterState.Lock()
	defer musterState.Unlock()
	if uint32(serial) != musterState.serial || musterState.rows == nil {
		return
	}
	id := uint64(hi)<<32 | uint64(lo)
	musterState.rows[id] = musterGeom{order: uint32(order), width: int(width), height: int(height)}
}

//export panelMusterLayoutEnd
func panelMusterLayoutEnd(serial C.uint) {
	musterState.Lock()
	defer musterState.Unlock()
	if uint32(serial) != musterState.serial || musterState.reply == nil {
		return
	}
	musterState.reply <- musterState.rows
	musterState.reply, musterState.rows = nil, nil
}

// musterRecord writes the fleet when it changed. The final record at the
// end of the session reuses the last roll and marks it as ended normally.
func musterRecord(final, clean bool) {
	if musterMode() == musterOff {
		return
	}
	musterState.Lock()
	path, last, prev, answered := musterState.path, musterState.last, musterState.roll, musterState.answered
	modes := make(map[string]string, len(musterState.modes))
	for k, v := range musterState.modes {
		modes[k] = v
	}
	musterState.Unlock()
	if path == "" {
		return
	}
	roll := last
	if !final {
		s := notificationSnapshot()
		if !s.WMReady || s.Session == "" {
			return
		}
		geom := musterQueryLayout()
		roll = buildMuster(s, func(w domainipc.Window) string {
			if e := launched.lookup(s.Session, w.ID); e != "" {
				return e
			}
			if w.AppID != "" {
				return entryForAppID(w.AppID)
			}
			return ""
		}, geom, modes, time.Now().Unix())
		if !answered {
			live := map[string]bool{}
			for _, w := range s.Windows {
				if w.Mapped && w.Domain != "" {
					live[w.Domain] = true
				}
			}
			roll = carryMuster(roll, prev, live, func(n string) bool { return slices.Contains(s.Domains, n) })
		}
	}
	if roll.Version == 0 {
		return
	}
	same := sameMuster(roll, last)
	if same {
		roll.RecordedAt = last.RecordedAt
	}
	if final {
		roll.Clean = clean
	} else if same && roll.Session == last.Session {
		return
	}
	if err := writeMuster(path, roll); err != nil {
		configWarning("muster roll: %v", err)
		return
	}
	musterState.Lock()
	musterState.last = roll
	musterState.Unlock()
}
