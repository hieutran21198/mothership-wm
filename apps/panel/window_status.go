package main

import (
	"strconv"
	"time"

	"mothership-wm/internal/domainipc"
	"mothership-wm/internal/reactor"
)

// Window status: what a window's frame points out
// (docs/software-knowledges/flows/show-window-status.md). A high scale uses
// the fleet mark's thresholds from reactor_readout.go; below them the scales
// are quiet, and a frame shows them only where it has room to spare.

// frameStatus is what one frame shows. Ticks are 0 to 10. A high scale takes
// room from the title.
type frameStatus struct {
	cpu, ram       int
	load           bool // both readings are known
	highCPU        bool
	highRAM        bool
	hotCPU, hotRAM bool
	captures       int    // captureMic and captureCam bits, shown as icons
	note           string // one line that needs the person
}

// statusSteps are the shares of the host, in percent, that light each tick.
// They are close together at the low end, where most apps are. The marks fall
// on ticks: high lights five, hot lights eight.
var statusSteps = [10]float64{1, 2, 5, 10, reactorMarkOn, 25, 35, reactorMarkHot, 70, 90}

// statusTicks returns the lit ticks for a share. A tick that is already shown
// stays until the share is a fifth below its step, so it does not flicker.
func statusTicks(shown int, percent float64) int {
	n := 0
	for n < len(statusSteps) {
		step := statusSteps[n]
		if n < shown {
			step *= .8
		}
		if percent < step {
			break
		}
		n++
	}
	return n
}

// quietLoad is one app's reading for the scales while its load is ordinary.
type quietLoad struct {
	at       time.Time
	used     uint64 // windowLoad.used at that time
	cpu, ram int
	known    bool
}

// windowLoad follows the host share of each process tree that owns a window.
type windowLoad struct {
	prev  map[int]uint64 // CPU ticks per process at the last read
	at    time.Time
	used  map[int]uint64 // accumulated CPU ticks per window PID
	marks reactorSampler
	heavy map[int]bool // window PIDs whose RAM scale is high
	quiet map[int]*quietLoad
}

const (
	windowRAMOff  = 14.             // percent; the RAM scale turns high at reactorMarkOn
	windowLoadGap = 5 * time.Second // between quiet readings
)

// due reports whether this tick needs a process read. No app can reach the
// CPU mark while the whole host is below it, so a quiet machine is read only
// for the quiet scales. A new app's first reading comes a second later.
func (l *windowLoad) due(now time.Time, hostCPU int) bool {
	if hostCPU >= int(reactorMarkOn) || l.busy() || now.Sub(l.at) >= windowLoadGap {
		return true
	}
	for _, q := range l.quiet {
		if !q.known {
			return true
		}
	}
	return false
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
	fresh := l.prev == nil || now.Sub(l.at) > 2*windowLoadGap
	ticks := make(map[int]uint64, len(procs))
	if l.used == nil {
		l.used, l.heavy, l.quiet = make(map[int]uint64), make(map[int]bool), make(map[int]*quietLoad)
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
		share := 0.
		if memTotal > 0 {
			share = float64(bytes) / float64(memTotal) * 100
		}
		q := l.quiet[pid]
		if q == nil {
			q = &quietLoad{at: now, used: l.used[pid]}
			l.quiet[pid] = q
		}
		if span := now.Sub(q.at); fresh {
			q.at, q.used = now, l.used[pid]
		} else if span >= windowLoadGap || (!q.known && span > 0) {
			cpu := float64(l.used[pid]-q.used) / (span.Seconds() * 100 * float64(max(1, ncpu))) * 100
			q.cpu, q.ram = statusTicks(q.cpu, cpu), statusTicks(q.ram, share)
			q.at, q.used, q.known = now, l.used[pid], true
		}
		s := frameStatus{load: q.known}
		if q.known {
			s.cpu, s.ram = q.cpu, q.ram
		}
		if r.mark.shown {
			s.cpu, s.highCPU, s.hotCPU = statusTicks(0, float64(r.mark.value)), true, r.mark.hot
		}
		l.heavy[pid] = share >= reactorMarkOn || (l.heavy[pid] && share >= windowRAMOff)
		if l.heavy[pid] {
			s.ram, s.highRAM, s.hotRAM = statusTicks(q.ram, share), true, share >= reactorMarkHot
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
	for pid := range l.quiet {
		if _, live := ram[pid]; !live {
			delete(l.quiet, pid)
		}
	}
	return out
}

// quietLoads keeps the last scales without their marks, so a return from Home
// neither flashes an old mark nor waits for the first reading.
func quietLoads(load map[int]frameStatus) map[int]frameStatus {
	out := make(map[int]frameStatus, len(load))
	for pid, s := range load {
		if s.load {
			out[pid] = frameStatus{cpu: s.cpu, ram: s.ram, load: true}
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
