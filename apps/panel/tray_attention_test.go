package main

import (
	"reflect"
	"testing"

	"mothership-wm/internal/domainipc"
)

func TestTrayAttentionMarksOnlySingleNodeOwners(t *testing.T) {
	windows := []domainipc.Window{
		{PID: 10, Domain: "Dev", Mapped: true},
		{PID: 11, Domain: "Dev", Mapped: true},
		{PID: 11, Domain: "Review", Mapped: true},
		{PID: 12, Mapped: true},                 // Default Node
		{PID: 14, Domain: "Ops", Mapped: false}, // not live
		{PID: 15, Domain: "Mail", Mapped: true},
		{PID: 16, Domain: "Chat", Mapped: true},
	}
	parent := func(pid int) int { return map[int]int{99: 10, 98: 99, 97: 11, 96: 15}[pid] }
	pids := []int{
		98, // tray helper whose grandparent owns a Dev window
		97, // child of a process shared by Dev and Review
		11, // shared
		12, // Default Node
		13, // no window and no known ancestor
		14, // only an unmapped window
		15, // Mail window owner
		96, // also Mail; reported once
		0,  // unidentified
	}
	got := trayAttentionNodes(pids, windows, parent)
	if want := []string{"Dev", "Mail"}; !reflect.DeepEqual(got, want) {
		t.Fatalf("attention Nodes = %v, want %v", got, want)
	}
}

func TestTrayAttentionFollowsMembership(t *testing.T) {
	none := func(int) int { return 0 }
	if got := trayAttentionNodes(nil, []domainipc.Window{{PID: 10, Domain: "Dev", Mapped: true}}, none); got != nil {
		t.Fatalf("no attention items marked %v", got)
	}
	windows := []domainipc.Window{{PID: 10, Domain: "Dev", Mapped: true}}
	if got := trayAttentionNodes([]int{10}, windows, none); !reflect.DeepEqual(got, []string{"Dev"}) {
		t.Fatalf("before move: %v", got)
	}
	windows[0].Domain = "Review"
	if got := trayAttentionNodes([]int{10}, windows, none); !reflect.DeepEqual(got, []string{"Review"}) {
		t.Fatalf("after move: %v", got)
	}
	windows[0].Domain = ""
	if got := trayAttentionNodes([]int{10}, windows, none); got != nil {
		t.Fatalf("after return to Inbox: %v", got)
	}
}
