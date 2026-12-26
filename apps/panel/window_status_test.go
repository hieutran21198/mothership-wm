package main

import (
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
		if got := read(i); got[100].cpu != 0 {
			t.Fatalf("second %d: CPU marked before the load lasted ten samples: %+v", i, got[100])
		}
		build += 164
		quiet++
	}
	got := read(10)
	if got[100] != (frameStatus{cpu: 5}) {
		t.Fatalf("busy app = %+v, want five CPU ticks", got[100])
	}
	if got[200] != (frameStatus{ram: 6, hotRAM: true}) {
		t.Fatalf("large app = %+v, want six hot RAM ticks", got[200])
	}
	if !l.due(start.Add(11*time.Second), 0) {
		t.Fatal("a shown mark must keep sampling")
	}
	for i := 11; i <= 20; i++ {
		got = read(i)
	}
	if got[100].cpu != 0 {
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
	if got[100].cpu != 5 || !got[100].hotCPU {
		t.Fatalf("build of short processes = %+v, want five hot ticks", got[100])
	}
}

func TestWindowLoadReadsRarelyWhenQuiet(t *testing.T) {
	now := time.Unix(1000, 0)
	l := windowLoad{at: now}
	if l.due(now.Add(time.Second), 4) || !l.due(now.Add(time.Second), 15) || !l.due(now.Add(windowLoadGap), 0) {
		t.Fatal("a quiet host is read every five seconds, a busy one each second")
	}
}

func TestStatusTicks(t *testing.T) {
	for percent, want := range map[int]int{0: 1, 15: 2, 41: 5, 50: 5, 51: 6, 100: 10, 140: 10} {
		if got := statusTicks(percent); got != want {
			t.Errorf("statusTicks(%d) = %d, want %d", percent, got, want)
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
