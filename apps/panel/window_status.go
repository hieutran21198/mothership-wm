package main

import (
	"math"
	"strconv"
	"time"

	"mothership-wm/internal/domainipc"
	"mothership-wm/internal/reactor"
)

// Window status: what a window's frame points out, and only while it matters
// (docs/software-knowledges/flows/show-window-status.md). The load scales use
// the fleet mark's thresholds from reactor_readout.go.

// frameStatus is what one frame shows. Ticks are 0 to 10; 0 hides a scale.
type frameStatus struct {
	cpu, ram       int
	hotCPU, hotRAM bool
	captures       int    // captureMic and captureCam bits, shown as icons
	note           string // one line that needs the person
}

func statusTicks(percent int) int {
	return max(1, min(10, (percent+9)/10))
}

// windowLoad follows the host share of each process tree that owns a window.
type windowLoad struct {
	prev  map[int]uint64 // CPU ticks per process at the last read
	at    time.Time
	used  map[int]uint64 // accumulated CPU ticks per window PID
	marks reactorSampler
	heavy map[int]bool // window PIDs whose RAM scale is shown
}

const (
	windowRAMOff  = 14.             // percent; the RAM scale appears at reactorMarkOn
	windowLoadGap = 5 * time.Second // between reads while the machine is quiet
)

// due reports whether this tick needs a process read. No app can reach the
// CPU mark while the whole host is below it, so a quiet machine is read only
// for the slow memory figure.
func (l *windowLoad) due(now time.Time, hostCPU int) bool {
	return hostCPU >= int(reactorMarkOn) || l.busy() || now.Sub(l.at) >= windowLoadGap
}

func (l *windowLoad) busy() bool {
	for _, t := range l.marks.tracks {
		if t.mark.shown {
			return true
		}
	}
	return false
}

// update folds one /proc read into the marks and returns them by window PID.
// memTotal is the host's RAM in bytes; ticks are USER_HZ, 100 per second.
func (l *windowLoad) update(procs []procStat, windows []domainipc.Window, now time.Time, ncpu int, memTotal uint64) map[int]frameStatus {
	fresh := l.prev == nil || now.Sub(l.at) > reactorGap
	ticks := make(map[int]uint64, len(procs))
	if l.used == nil {
		l.used, l.heavy = make(map[int]uint64), make(map[int]bool)
	}
	ram := make(map[int]uint64)
	own := owners(procs, windows)
	for _, p := range procs {
		ticks[p.pid] = p.ticks
		o := own[p.pid]
		if o.kind != loadApp {
			continue
		}
		pid, _ := strconv.Atoi(o.key[len("app:"):])
		ram[pid] += p.anon
		// A process that was not there last time spent all its ticks since.
		if old := l.prev[p.pid]; !fresh && p.ticks > old {
			l.used[pid] += p.ticks - old
		}
	}
	l.prev, l.at = ticks, now
	out := make(map[int]frameStatus)
	keep := make(map[string]reactorReading, len(ram))
	for pid, bytes := range ram {
		key := strconv.Itoa(pid)
		r := l.marks.update(key, reactor.Counters{UsageUsec: l.used[pid] * 10000}, now, ncpu, memTotal)
		keep[key] = r
		var s frameStatus
		if r.mark.shown {
			s.cpu, s.hotCPU = statusTicks(r.mark.value), r.mark.hot
		}
		share := 0.
		if memTotal > 0 {
			share = float64(bytes) / float64(memTotal) * 100
		}
		l.heavy[pid] = share >= reactorMarkOn || (l.heavy[pid] && share >= windowRAMOff)
		if l.heavy[pid] {
			s.ram, s.hotRAM = statusTicks(int(math.Round(share))), share >= reactorMarkHot
		}
		if s != (frameStatus{}) {
			out[pid] = s
		}
	}
	l.marks.prune(keep)
	for pid := range l.used {
		if _, live := ram[pid]; !live {
			delete(l.used, pid)
			delete(l.heavy, pid)
		}
	}
	return out
}

// captureOwners finds the window process behind each capture stream.
func captureOwners(caps []capture, windows []domainipc.Window, parent func(int) int) map[int]int {
	owned := make(map[int]bool)
	for _, w := range windows {
		if w.Mapped && w.PID > 1 {
			owned[w.PID] = true
		}
	}
	kinds := make(map[int]int)
	for _, c := range caps {
		for pid, n := c.PID, 0; pid > 1 && n < 16; n++ {
			if owned[pid] {
				kinds[pid] |= c.Kind
				break
			}
			next := parent(pid)
			if next == pid {
				break
			}
			pid = next
		}
	}
	return kinds
}

// windowStatuses joins the sources for every mapped window. Load and capture
// belong to an app's process, so all of its windows show them; an agent waits
// in one window.
func windowStatuses(s domainipc.Snapshot, load map[int]frameStatus, captures map[int]int) map[uint64]frameStatus {
	waiting := make(map[uint64]string)
	for _, a := range s.Agents {
		if a.WindowID != 0 && (a.State == domainipc.AgentWaitingInput || a.State == domainipc.AgentWaitingApproval) {
			waiting[a.WindowID] = oneLine(a.Name) + " needs you"
		}
	}
	out := make(map[uint64]frameStatus)
	for _, w := range s.Windows {
		if !w.Mapped || w.ID == 0 {
			continue
		}
		var status frameStatus
		if w.PID > 0 {
			status = load[w.PID]
			status.captures = captures[w.PID]
		}
		status.note = waiting[w.ID]
		if status != (frameStatus{}) {
			out[w.ID] = status
		}
	}
	return out
}
