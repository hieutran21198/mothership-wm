package main

import (
	"fmt"
	"math"
	"sort"
	"strings"
	"time"

	"mothership-wm/internal/reactor"
)

// Reactor readings for the Home fleet, Node Detail and the Node telemetry
// (docs/architecture/node-reactors.md#readings). The live share updates each
// second; the fleet mark is calmer: it unfolds after 10 s at or above 15% of
// the host, folds below 15% and changes at most every 5 s.
const (
	reactorMarkOn    = 15.
	reactorMarkHot   = 50.
	reactorSustain   = 10 // one-second samples at or above reactorMarkOn
	reactorMarkMean  = 5  // samples averaged for the shown value
	reactorMarkEvery = 5 * time.Second
	reactorGap       = 3 * time.Second // a longer pause restarts the history
)

type reactorMark struct {
	shown, hot, ram bool // ram: the value is the RAM share, else CPU
	value           int
}

type reactorReading struct {
	cpu      float64 // percent of host CPU over the last second; <0 unknown
	ram      uint64  // bytes held (anon + shmem)
	ramShare float64 // percent of host memory
	mark     reactorMark
}

type reactorTrack struct {
	usage      uint64
	at         time.Time
	shares     []float64 // max(CPU, RAM) share per sample, newest last
	cpus, rams []float64
	mark       reactorMark
	marked     time.Time
}

type reactorSampler struct{ tracks map[string]*reactorTrack }

func push(values []float64, v float64, limit int) []float64 {
	values = append(values, v)
	if len(values) > limit {
		values = values[len(values)-limit:]
	}
	return values
}

func mean(values []float64) float64 {
	sum := 0.
	for _, v := range values {
		sum += v
	}
	return sum / float64(len(values))
}

// update folds one read of a Node's leaf into its track. ncpu and memTotal
// (bytes) are the host's.
func (s *reactorSampler) update(node string, c reactor.Counters, now time.Time, ncpu int, memTotal uint64) reactorReading {
	if s.tracks == nil {
		s.tracks = make(map[string]*reactorTrack)
	}
	t := s.tracks[node]
	if t == nil {
		t = &reactorTrack{}
		s.tracks[node] = t
	}
	out := reactorReading{cpu: -1, ram: c.RAM}
	if memTotal > 0 {
		out.ramShare = math.Min(100, float64(c.RAM)/float64(memTotal)*100)
	}
	elapsed := now.Sub(t.at)
	if t.at.IsZero() || elapsed > reactorGap || elapsed <= 0 || c.UsageUsec < t.usage || ncpu <= 0 || memTotal == 0 {
		// A new leaf, a paused sampler or a recreated leaf: start again but
		// keep the mark until fresh samples decide it.
		t.shares, t.cpus, t.rams = nil, nil, nil
	} else {
		cpu := math.Min(100, float64(c.UsageUsec-t.usage)/(float64(elapsed.Microseconds())*float64(ncpu))*100)
		out.cpu = cpu
		t.shares = push(t.shares, math.Max(cpu, out.ramShare), reactorSustain)
		t.cpus = push(t.cpus, cpu, reactorMarkMean)
		t.rams = push(t.rams, out.ramShare, reactorMarkMean)
	}
	t.usage, t.at = c.UsageUsec, now
	if len(t.cpus) >= reactorMarkMean {
		cpu, ram := mean(t.cpus), mean(t.rams)
		v, isRAM := cpu, ram > cpu
		if isRAM {
			v = ram
		}
		shown := v >= reactorMarkOn
		if !t.mark.shown {
			shown = len(t.shares) == reactorSustain && minOf(t.shares) >= reactorMarkOn
		}
		want := reactorMark{}
		if shown {
			want = reactorMark{shown: true, hot: v >= reactorMarkHot, ram: isRAM, value: int(math.Round(v))}
		}
		if want != t.mark && now.Sub(t.marked) >= reactorMarkEvery {
			t.mark, t.marked = want, now
		}
	}
	out.mark = t.mark
	return out
}

func minOf(values []float64) float64 {
	m := math.Inf(1)
	for _, v := range values {
		m = math.Min(m, v)
	}
	return m
}

// prune forgets Nodes that were not read in this pass.
func (s *reactorSampler) prune(keep map[string]reactorReading) {
	for node := range s.tracks {
		if _, ok := keep[node]; !ok {
			delete(s.tracks, node)
		}
	}
}

// reactorRows is the readings for the C side, one Node per line:
// name, CPU percent (-1 unknown), RAM GiB, RAM percent of host, mark shown,
// hot, RAM kind, value.
func reactorRows(readings map[string]reactorReading) string {
	names := make([]string, 0, len(readings))
	for name := range readings {
		names = append(names, name)
	}
	sort.Strings(names)
	var b strings.Builder
	flag := func(v bool) int {
		if v {
			return 1
		}
		return 0
	}
	for _, name := range names {
		r := readings[name]
		fmt.Fprintf(&b, "%s\t%.1f\t%.2f\t%.1f\t%d\t%d\t%d\t%d\n", name, r.cpu, float64(r.ram)/(1<<30), r.ramShare,
			flag(r.mark.shown), flag(r.mark.hot), flag(r.mark.ram), r.mark.value)
	}
	return b.String()
}

// sampleReactors reads the Node leaves that a visible reading needs: every
// Node for the Home fleet, or only node for its telemetry. It returns nil
// when the session has no reactor root.
func (s *reactorSampler) sample(root string, fleet bool, node string, now time.Time, ncpu int, memTotal uint64) map[string]reactorReading {
	if root == "" {
		return nil
	}
	leaves, err := reactor.NodeLeaves(root)
	if err != nil {
		return nil
	}
	out := make(map[string]reactorReading)
	for name, dir := range leaves {
		if !fleet && name != node {
			continue
		}
		c, err := reactor.Read(dir)
		if err != nil {
			continue
		}
		out[name] = s.update(name, c, now, ncpu, memTotal)
	}
	s.prune(out)
	return out
}
