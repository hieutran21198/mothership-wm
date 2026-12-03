package main

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"mothership-wm/internal/reactor"
)

// reactorFeed drives one Node at a constant CPU share of a 4-CPU, 16 GiB host.
type reactorFeed struct {
	s     reactorSampler
	now   time.Time
	usage uint64
}

func (f *reactorFeed) step(cpuPct float64, ram uint64) reactorReading {
	f.now = f.now.Add(time.Second)
	f.usage += uint64(cpuPct / 100 * 4 * 1e6)
	return f.s.update("Docs", reactor.Counters{UsageUsec: f.usage, RAM: ram}, f.now, 4, 16<<30)
}

func TestReactorMarkNeedsTenSustainedSeconds(t *testing.T) {
	f := &reactorFeed{now: time.Unix(1000, 0)}
	f.step(0, 0)
	for i := 1; i <= 9; i++ {
		if r := f.step(40, 0); r.mark.shown {
			t.Fatalf("mark shown after %d s", i)
		}
	}
	r := f.step(40, 0)
	if !r.mark.shown || r.mark.ram || r.mark.hot || r.mark.value != 40 {
		t.Fatalf("after 10 s: %+v", r.mark)
	}
	if r.cpu < 39.9 || r.cpu > 40.1 {
		t.Fatalf("cpu = %v", r.cpu)
	}
	// One quiet second restarts the 10 s window.
	g := &reactorFeed{now: time.Unix(1000, 0)}
	g.step(0, 0)
	for i := range 17 {
		load := 40.
		if i == 6 {
			load = 5
		}
		if r := g.step(load, 0); r.mark.shown != (i == 16) {
			t.Fatalf("second %d: shown %v", i, r.mark.shown)
		}
	}
}

func TestReactorMarkUpdatesAtMostEveryFiveSeconds(t *testing.T) {
	f := &reactorFeed{now: time.Unix(1000, 0)}
	f.step(0, 0)
	var r reactorReading
	for range 10 {
		r = f.step(40, 0)
	}
	shownAt := f.now
	// Load rises above 50%: the mark turns hot only 5 s after it last changed.
	var hotAt time.Time
	for range 10 {
		r = f.step(90, 0)
		if r.mark.hot && hotAt.IsZero() {
			hotAt = f.now
		}
	}
	if hotAt.IsZero() || hotAt.Sub(shownAt) < reactorMarkEvery {
		t.Fatalf("hot at %v, shown at %v", hotAt, shownAt)
	}
	// Below 15% it folds away, again no sooner than 5 s after the last change.
	last := hotAt
	for range 12 {
		prev := r.mark
		r = f.step(1, 0)
		if r.mark != prev {
			if f.now.Sub(last) < reactorMarkEvery {
				t.Fatalf("mark changed %v after the last change", f.now.Sub(last))
			}
			last = f.now
		}
	}
	if r.mark.shown {
		t.Fatalf("mark still shown at 1%%: %+v", r.mark)
	}
}

func TestReactorMarkShowsTheHigherShare(t *testing.T) {
	f := &reactorFeed{now: time.Unix(1000, 0)}
	f.step(0, 0)
	var r reactorReading
	for range 10 {
		r = f.step(2, 5<<30) // 31% of 16 GiB
	}
	if !r.mark.shown || !r.mark.ram || r.mark.value != 31 {
		t.Fatalf("mark %+v", r.mark)
	}
}

func TestReactorPauseRestartsHistory(t *testing.T) {
	f := &reactorFeed{now: time.Unix(1000, 0)}
	f.step(0, 0)
	for range 10 {
		f.step(40, 0)
	}
	f.now = f.now.Add(time.Minute) // the fleet was hidden
	r := f.step(0, 0)
	if r.cpu != -1 || !r.mark.shown {
		t.Fatalf("after a pause: cpu %v mark %+v (the mark waits for fresh samples)", r.cpu, r.mark)
	}
}

func TestSampleReadsVisibleLeaves(t *testing.T) {
	root := t.TempDir()
	for _, leaf := range []string{"node-Docs", "node-Ops", "inbox", "shell"} {
		dir := filepath.Join(root, leaf)
		if err := os.Mkdir(dir, 0o755); err != nil {
			t.Fatal(err)
		}
		_ = os.WriteFile(filepath.Join(dir, "cpu.stat"), []byte("usage_usec 1000\nuser_usec 600\n"), 0o644)
		_ = os.WriteFile(filepath.Join(dir, "memory.stat"), []byte("anon 1048576\nfile 999999999\nshmem 1048576\n"), 0o644)
	}
	var s reactorSampler
	now := time.Unix(1000, 0)
	all := s.sample(root, true, "", now, 4, 16<<30)
	if len(all) != 2 || all["Docs"].ram != 2<<20 || all["Docs"].cpu != -1 {
		t.Fatalf("fleet readings %+v", all)
	}
	one := s.sample(root, false, "Ops", now.Add(time.Second), 4, 16<<30)
	if len(one) != 1 || one["Ops"].cpu != 0 {
		t.Fatalf("node readings %+v", one)
	}
	if _, kept := s.tracks["Docs"]; kept {
		t.Fatal("unread Node track kept")
	}
	if s.sample("", true, "", now, 4, 16<<30) != nil {
		t.Fatal("no root must give no readings")
	}
	rows := reactorRows(one)
	if !strings.HasPrefix(rows, "Ops\t0.0\t0.00\t0.0\t0\t0\t0\t0\n") {
		t.Fatalf("rows %q", rows)
	}
}
