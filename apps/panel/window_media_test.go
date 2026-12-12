package main

import (
	"testing"

	"mothership-wm/internal/domainipc"
)

func TestMediaWindowPrefersRecentFocus(t *testing.T) {
	windows := []domainipc.Window{
		{ID: 7, PID: 40, Mapped: true},
		{ID: 3, PID: 40, Mapped: true},
		{ID: 9, PID: 41, Mapped: true},
		{ID: 5, PID: 40, Mapped: false},
	}
	parent := func(pid int) int {
		if pid == 400 {
			return 40
		}
		return 1
	}
	var order mediaFocusOrder
	if got := mediaWindow(windows, order.at, 40, parent); got != 3 {
		t.Fatalf("never focused: got %d, want lowest ID 3", got)
	}
	order.focus(7)
	if got := mediaWindow(windows, order.at, 40, parent); got != 7 {
		t.Fatalf("focused 7: got %d", got)
	}
	order.focus(9)
	order.focus(3)
	if got := mediaWindow(windows, order.at, 400, parent); got != 3 {
		t.Fatalf("child process uses its window-owning ancestor: got %d", got)
	}
	if got := mediaWindow(windows, order.at, 41, parent); got != 9 {
		t.Fatalf("other process: got %d", got)
	}
	if got := mediaWindow(windows, order.at, 77, parent); got != 0 {
		t.Fatalf("no window: got %d", got)
	}
}

func TestMediaFocusOrderPrunes(t *testing.T) {
	var order mediaFocusOrder
	for id := uint64(1); id <= 100; id++ {
		order.focus(id)
	}
	order.prune([]domainipc.Window{{ID: 100}})
	if len(order.at) != 1 || order.at[100] == 0 {
		t.Fatalf("kept %v", order.at)
	}
}

func TestWindowVolumeStepUsesFivePercentGrid(t *testing.T) {
	yes := true
	stream := func(owner int, percent string, mute bool) nodeAudioStream {
		return nodeAudioStream{stream: audioStream{Mute: mute, VolumeWritable: &yes,
			Volume: map[string]struct {
				ValuePercent string `json:"value_percent"`
			}{"front-left": {ValuePercent: percent}}}, owner: owner}
	}
	cases := []struct {
		streams       []nodeAudioStream
		steps, want   int
		muted, wantOK bool
	}{
		{[]nodeAudioStream{stream(7, "62%", false)}, 1, 65, false, true},
		{[]nodeAudioStream{stream(7, "62%", false)}, -1, 60, false, true},
		{[]nodeAudioStream{stream(7, "60%", false), stream(7, "40%", false)}, 2, 70, false, true},
		{[]nodeAudioStream{stream(7, "98%", true)}, 3, 100, true, true},
		{[]nodeAudioStream{stream(7, "3%", false)}, -2, 0, false, true},
		{[]nodeAudioStream{stream(8, "50%", false)}, 1, 0, false, false},
	}
	for i, c := range cases {
		got, muted, ok := windowVolumeStep(c.streams, 7, c.steps)
		if ok != c.wantOK || (ok && (got != c.want || muted != c.muted)) {
			t.Errorf("case %d: got %d muted=%v ok=%v, want %d muted=%v ok=%v", i, got, muted, ok, c.want, c.muted, c.wantOK)
		}
	}
}
