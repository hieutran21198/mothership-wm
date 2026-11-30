package main

import "testing"

func TestCardMoveRowsMarkCurrentAndFullNodes(t *testing.T) {
	targets := []beamTarget{
		{label: "Default Node", description: "Inbox", windows: 2},
		{node: "Ops", label: "Ops", windows: 3},
		{node: "Research", label: "Research", windows: 8},
		{node: "Media", label: "Media"},
	}
	rows := cardMoveRows(targets, 1)
	want := []cardMoveRow{
		{node: "", label: "Default Node", status: "Inbox", enabled: true},
		{node: "Ops", label: "Ops", status: "Current"},
		{node: "Research", label: "Research", status: "Full · 8/8"},
		{node: "Media", label: "Media", enabled: true},
	}
	if len(rows) != len(want) {
		t.Fatalf("rows %+v", rows)
	}
	for i := range want {
		if rows[i] != want[i] {
			t.Fatalf("row %d = %+v, want %+v", i, rows[i], want[i])
		}
	}
}

func TestCardMoveRowsMarkCurrentBeforeFull(t *testing.T) {
	rows := cardMoveRows([]beamTarget{{node: "Ops", label: "Ops", windows: 8}}, 0)
	if len(rows) != 1 || rows[0].enabled || rows[0].status != "Current" {
		t.Fatalf("rows %+v", rows)
	}
	if rows := cardMoveRows(nil, -1); len(rows) != 0 {
		t.Fatalf("empty %+v", rows)
	}
}
