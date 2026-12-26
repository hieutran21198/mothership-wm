package main

import (
	"maps"
	"testing"
	"time"

	"mothership-wm/internal/domainipc"
)

func TestWindowLoadMarksOnlySustainedLoad(t *testing.T) {
	windows := []domainipc.Window{{ID: 7, PID: 100, Mapped: true, AppID: "com.mitchellh.ghostty"}, {ID: 8, PID: 200, Mapped: true}}
	const total = 100 << 20
	start := time.Unix(1000, 0)
	var l windowLoad
	build, quiet := uint64(0), uint64(0)
	read := func(second int) map[int]frameStatus {
		return l.update([]procStat{
			{pid: 100, ppid: 1, name: "ghostty", ticks: 5, anon: 2 << 20},
			{pid: 101, ppid: 100, name: "cc", ticks: build, anon: 3 << 20},
			{pid: 200, ppid: 1, name: "notes", ticks: quiet, anon: 60 << 20},
		}, windows, start.Add(time.Duration(second)*time.Second), 4, total)
	}
	// 164 of 400 ticks per second is 41% of four cores.
	for i := 0; i <= 9; i++ {
		if got := read(i); got[100].highCPU {
			t.Fatalf("second %d: CPU marked before the load lasted ten samples: %+v", i, got[100])
		}
		build += 164
		quiet++
	}
	got := read(10)
	if got[100] != (frameStatus{cpu: 7, ram: 3, load: true, highCPU: true}) {
		t.Fatalf("busy app = %+v, want seven CPU ticks", got[100])
	}
	if got[200] != (frameStatus{ram: 8, load: true, highRAM: true, hotRAM: true}) {
		t.Fatalf("large app = %+v, want eight hot RAM ticks", got[200])
	}
	if !l.due(start.Add(11*time.Second), 0) {
		t.Fatal("a shown mark must keep sampling")
	}
	for i := 11; i <= 20; i++ {
		got = read(i)
	}
	if got[100] != (frameStatus{ram: 3, load: true}) {
		t.Fatalf("idle app still marked: %+v", got[100])
	}
}

func TestWindowLoadCountsShortLivedChildren(t *testing.T) {
	windows := []domainipc.Window{{ID: 7, PID: 100, Mapped: true}}
	var l windowLoad
	var got map[int]frameStatus
	for i := 0; i <= 10; i++ {
		// Every second a new compiler that used half of four cores.
		got = l.update([]procStat{{pid: 100, ppid: 1, name: "ghostty"}, {pid: 300 + i, ppid: 100, name: "cc1", ticks: 200}},
			windows, time.Unix(int64(i), 0), 4, 1<<30)
	}
	if got[100].cpu != 8 || !got[100].hotCPU {
		t.Fatalf("build of short processes = %+v, want eight hot ticks", got[100])
	}
}

func TestWindowLoadReadsRarelyWhenQuiet(t *testing.T) {
	now := time.Unix(1000, 0)
	l := windowLoad{at: now}
	if l.due(now.Add(time.Second), 4) || !l.due(now.Add(time.Second), 15) || !l.due(now.Add(windowLoadGap), 0) {
		t.Fatal("a quiet host is read every five seconds, a busy one each second")
	}
}

// On a quiet host the scales still follow each app, one reading every 5 s.
func TestWindowLoadQuietScales(t *testing.T) {
	windows := []domainipc.Window{{ID: 7, PID: 100, Mapped: true}}
	start := time.Unix(1000, 0)
	var l windowLoad
	read := func(second int, ticks uint64) frameStatus {
		return l.update([]procStat{{pid: 100, ppid: 1, name: "editor", ticks: ticks, anon: 4 << 20}},
			windows, start.Add(time.Duration(second)*time.Second), 4, 100<<20)[100]
	}
	if got := read(0, 900); got.load {
		t.Fatalf("CPU known from one read: %+v", got)
	}
	if !l.due(start.Add(time.Second), 0) {
		t.Fatal("a new app waits a second for its first reading, not five")
	}
	if got := read(1, 900); got != (frameStatus{ram: 2, load: true}) {
		t.Fatalf("idle app = %+v, want no CPU tick and two RAM ticks", got)
	}
	// 240 of 2000 ticks in five seconds is 12%, below the mark.
	got := read(6, 1140)
	if got != (frameStatus{cpu: 4, ram: 2, load: true}) {
		t.Fatalf("light load = %+v, want four quiet CPU ticks", got)
	}
	got.highCPU, got.hotRAM = true, true
	if back := quietLoads(map[int]frameStatus{100: got, 200: {highRAM: true, ram: 3}}); len(back) != 1 ||
		back[100] != (frameStatus{cpu: 4, ram: 2, load: true}) {
		t.Fatalf("after Home = %+v, want the quiet scales alone", back)
	}
	l.update(nil, windows, start.Add(7*time.Second), 4, 100<<20)
	if len(l.quiet) != 0 {
		t.Fatal("an app that left keeps its reading")
	}
}

func TestStatusTicks(t *testing.T) {
	for _, c := range []struct {
		shown   int
		percent float64
		want    int
	}{{0, 0, 0}, {0, .9, 0}, {0, 1, 1}, {0, 7.6, 3}, {0, 15, 5}, {0, 49, 7}, {0, 50, 8}, {0, 100, 10}, {0, 140, 10},
		{1, .8, 1}, {1, .7, 0}, {3, 4.2, 3}, {3, 3.9, 2}, {10, 0, 0}} {
		if got := statusTicks(c.shown, c.percent); got != c.want {
			t.Errorf("statusTicks(%d, %v) = %d, want %d", c.shown, c.percent, got, c.want)
		}
	}
}

func TestWindowStatusesPlaceNotes(t *testing.T) {
	s := domainipc.Snapshot{
		Windows: []domainipc.Window{
			{ID: 1, PID: 100, Mapped: true}, {ID: 2, PID: 100, Mapped: true},
			{ID: 3, PID: 200, Mapped: true}, {ID: 4, PID: 300}, {ID: 5, Mapped: true},
		},
		Agents: []domainipc.Agent{
			{Name: "Claude", WindowID: 2, State: domainipc.AgentWaitingApproval},
			{Name: "Codex", WindowID: 3, State: domainipc.AgentWorking},
			{Name: "Outside", State: domainipc.AgentWaitingInput},
		},
	}
	parent := func(pid int) int { return map[int]int{150: 140, 140: 100, 400: 1}[pid] }
	captures := captureOwners([]capture{{App: "Browser", Kind: captureMic, PID: 150}, {App: "Browser", Kind: captureCam, PID: 100},
		{App: "Other", Kind: captureMic, PID: 400}, {App: "Unknown", Kind: captureMic}}, s.Windows, parent)
	got := windowStatuses(s, map[int]frameStatus{100: {cpu: 3}}, captures)
	want := map[uint64]frameStatus{
		1: {cpu: 3, captures: captureMic | captureCam},
		2: {cpu: 3, captures: captureMic | captureCam, note: "Claude needs you"},
	}
	if len(got) != len(want) {
		t.Fatalf("statuses = %+v, want %+v", got, want)
	}
	for id, status := range want {
		if got[id] != status {
			t.Errorf("window %d = %+v, want %+v", id, got[id], status)
		}
	}
}

// A frame that shows windows of several processes also has their total.
func TestWindowLoadTotals(t *testing.T) {
	windows := []domainipc.Window{{ID: 1, PID: 100, Mapped: true}, {ID: 2, PID: 200, Mapped: true},
		{ID: 3, PID: 100, Mapped: true}, {ID: 4, PID: 300, Mapped: true}, {ID: 5, PID: 300, Mapped: true}}
	const total = 100 << 20
	l := windowLoad{units: map[uint64]uint64{1: 1, 2: 1, 3: 1, 4: 4, 5: 4}}
	a, b, second := uint64(0), uint64(0), 0
	read := func(ta, tb uint64) map[int]frameStatus {
		a, b = a+ta, b+tb
		out := l.update([]procStat{{pid: 100, ppid: 1, ticks: a, anon: 8 << 20}, {pid: 200, ppid: 1, ticks: b, anon: 8 << 20},
			{pid: 300, ppid: 1, ticks: 1, anon: 1 << 20}}, windows, time.Unix(1000+int64(second), 0), 4, total)
		second++
		return out
	}
	read(0, 0)
	if _, known := l.totals[1]; known {
		t.Fatal("a total without a reading must not be reported")
	}
	if one, known := l.totals[4]; !known || one != (frameStatus{}) {
		t.Fatalf("windows of one process = %+v, want an empty total", one)
	}
	// Two windows at 9% of four cores each: neither is high, their sum is. The
	// process with two windows counts once.
	for i := 0; i < 12; i++ {
		own := read(36, 36)
		if own[100].highCPU || own[200].highCPU {
			t.Fatalf("second %d: own load marked: %+v", i, own)
		}
	}
	got := l.totals[1]
	if got != (frameStatus{cpu: 5, ram: 5, load: true, highCPU: true, highRAM: true}) {
		t.Fatalf("total = %+v, want five high ticks each", got)
	}
	// A window leaves: the new total is known at once and has no old mark.
	windows = append(windows, domainipc.Window{ID: 6, PID: 300, Mapped: true})
	l.units = map[uint64]uint64{2: 2, 6: 2}
	read(0, 0)
	if got := l.totals[2]; !got.load || got.highCPU || got.highRAM || got.ram != 3 {
		t.Fatalf("changed frame = %+v, want a quiet total", got)
	}
	if len(l.totals) != 1 || len(l.quiet) != 4 {
		t.Fatalf("old totals kept: %+v, %d readings", l.totals, len(l.quiet))
	}
}

func TestWindowTotalsHoldUntilMeasured(t *testing.T) {
	windows := []domainipc.Window{{ID: 1, Mapped: true}, {ID: 2, Mapped: true}, {ID: 3, Mapped: true}, {ID: 4}}
	units := map[uint64]uint64{1: 1, 2: 2}
	sent := map[uint64]frameStatus{2: {cpu: 4, load: true}, 3: {cpu: 9, load: true}}
	got := windowTotals(windows, units, map[uint64]frameStatus{1: {cpu: 2, load: true}}, sent)
	want := map[uint64]frameStatus{1: {cpu: 2, load: true}, 2: {cpu: 4, load: true}, 3: {}}
	if !maps.Equal(got, want) {
		t.Fatalf("totals = %+v, want %+v", got, want)
	}
}
