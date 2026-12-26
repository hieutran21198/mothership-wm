//go:build linux

package main

import (
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"strings"

	"mothership-wm/internal/domainipc"
)

// The Load bay lists what uses the machine now
// (docs/software-knowledges/flows/watch-machine-load.md). Process data is
// read from /proc only while the bay is open, on the existing 1 s tick.

type loadKind byte

const (
	loadApp    loadKind = 'a' // a process tree under a mapped window
	loadShell  loadKind = 's' // Mothership's own processes
	loadSystem loadKind = 'y' // everything else
)

type loadMode int

const (
	loadApps loadMode = iota
	loadProcesses
)

type loadSort int

const (
	loadByCPU loadSort = iota
	loadByRAM
)

// procStat is one /proc/<pid> read: CPU ticks so far, resident bytes and the
// part of them no other process can share.
type procStat struct {
	pid, ppid int
	name      string
	ticks     uint64
	rss, anon uint64
	kernel    bool
}

type loadRow struct {
	id, name, sub, owner, node string
	kind                       loadKind
	cpu                        float64 // percent of the whole host since the last sample
	ram                        uint64  // resident bytes
	count                      int
	pids                       []int
}

// parseProcStat reads the fields after the parenthesised command, which may
// itself contain spaces or parentheses.
func parseProcStat(data string) (name string, ppid int, ticks uint64, kernel bool, ok bool) {
	open, end := strings.IndexByte(data, '('), strings.LastIndexByte(data, ')')
	if open < 0 || end <= open {
		return "", 0, 0, false, false
	}
	name = data[open+1 : end]
	f := strings.Fields(data[end+1:])
	// state ppid pgrp session tty tpgid flags minflt cminflt majflt cmajflt utime stime
	if len(f) < 13 {
		return "", 0, 0, false, false
	}
	ppid, _ = strconv.Atoi(f[1])
	utime, _ := strconv.ParseUint(f[11], 10, 64)
	stime, _ := strconv.ParseUint(f[12], 10, 64)
	flags, _ := strconv.ParseUint(f[6], 10, 64)
	const pfKthread = 0x00200000
	return name, ppid, utime + stime, flags&pfKthread != 0, true
}

func readProcesses(root string, page uint64) []procStat {
	entries, err := os.ReadDir(root)
	if err != nil {
		return nil
	}
	out := make([]procStat, 0, len(entries))
	for _, e := range entries {
		pid, err := strconv.Atoi(e.Name())
		if err != nil || pid <= 0 {
			continue
		}
		dir := filepath.Join(root, e.Name())
		data, err := os.ReadFile(filepath.Join(dir, "stat"))
		if err != nil || len(data) > 4096 {
			continue // exited, or not ours to read
		}
		name, ppid, ticks, kernel, ok := parseProcStat(string(data))
		if !ok {
			continue
		}
		p := procStat{pid: pid, ppid: ppid, name: name, ticks: ticks, kernel: kernel}
		if statm, err := os.ReadFile(filepath.Join(dir, "statm")); err == nil {
			if f := strings.Fields(string(statm)); len(f) > 1 {
				pages, _ := strconv.ParseUint(f[1], 10, 64)
				p.rss = pages * page
				if len(f) > 2 {
					shared, _ := strconv.ParseUint(f[2], 10, 64)
					p.anon = (pages - min(pages, shared)) * page
				}
			}
		}
		out = append(out, p)
	}
	return out
}

// shellProcess names Mothership's own executables.
func shellProcess(name string) bool {
	return strings.HasPrefix(name, "mothership") || name == "desktopd"
}

// appName turns an app ID into a short label: com.mitchellh.ghostty → Ghostty.
func appName(appID, fallback string) string {
	name := appID
	if i := strings.LastIndexByte(name, '.'); i >= 0 && i < len(name)-1 {
		name = name[i+1:]
	}
	if name == "" {
		name = fallback
	}
	if name == "" {
		return "Window"
	}
	return strings.ToUpper(name[:1]) + name[1:]
}

type loadOwner struct {
	key, name, node string
	kind            loadKind
}

// owners groups every process: under the nearest ancestor that owns a mapped
// window, else under a Mothership process, else under its top process below
// the service manager.
func owners(procs []procStat, windows []domainipc.Window) map[int]loadOwner {
	byPID := make(map[int]procStat, len(procs))
	for _, p := range procs {
		byPID[p.pid] = p
	}
	type windowOwner struct{ node, appID string }
	win := make(map[int]windowOwner)
	for _, w := range windows {
		if !w.Mapped || w.PID <= 0 {
			continue
		}
		node := w.Domain
		if node == "" {
			node = "Inbox"
		}
		if _, seen := win[w.PID]; !seen {
			win[w.PID] = windowOwner{node, w.AppID}
		}
	}
	out := make(map[int]loadOwner, len(procs))
	for _, p := range procs {
		if p.kernel {
			out[p.pid] = loadOwner{key: "kernel", name: "kernel threads", kind: loadSystem}
			continue
		}
		var owner loadOwner
		top := p
		for cur, depth := p, 0; depth < 64; depth++ {
			if w, ok := win[cur.pid]; ok {
				owner = loadOwner{key: "app:" + strconv.Itoa(cur.pid), name: appName(w.appID, cur.name), node: w.node, kind: loadApp}
				break
			}
			if shellProcess(cur.name) {
				owner = loadOwner{key: "shell:" + strconv.Itoa(cur.pid), name: cur.name, node: "Shell", kind: loadShell}
				break
			}
			parent, ok := byPID[cur.ppid]
			if !ok || cur.ppid <= 1 || parent.name == "systemd" {
				break
			}
			top, cur = parent, parent
		}
		if owner.key == "" {
			owner = loadOwner{key: "sys:" + strconv.Itoa(top.pid), name: top.name, node: "System", kind: loadSystem}
		}
		out[p.pid] = owner
	}
	return out
}

// loadBay keeps the previous sample for CPU deltas and the shown order.
type loadBay struct {
	prevTicks map[int]uint64
	prevHost  uint64
	mode      loadMode
	sort      loadSort
	order     [2][]string
	pending   map[string]int
	rows      [2][]loadRow // latest sample per mode, unordered
	apps      int
	processes int
}

// update turns one /proc read into rows. hostTicks is the sum of all CPU
// time counters in /proc/stat, so shares add up to the host readout.
func (b *loadBay) update(procs []procStat, windows []domainipc.Window, hostTicks uint64) {
	dHost := hostTicks - b.prevHost
	fresh := b.prevTicks == nil || hostTicks <= b.prevHost
	ticks := make(map[int]uint64, len(procs))
	share := func(p procStat) float64 {
		old, ok := b.prevTicks[p.pid]
		if fresh || !ok || p.ticks < old || dHost == 0 {
			return 0
		}
		return 100 * float64(p.ticks-old) / float64(dHost)
	}
	own := owners(procs, windows)
	groups := make(map[string]*loadRow)
	var keys []string
	processes := make([]loadRow, 0, len(procs))
	for _, p := range procs {
		ticks[p.pid] = p.ticks
		o := own[p.pid]
		cpu := share(p)
		owner := o.name
		if o.kind == loadShell {
			owner = "Shell"
		} else if o.kind == loadSystem {
			owner = "System"
		}
		processes = append(processes, loadRow{id: "p:" + strconv.Itoa(p.pid), name: p.name, sub: strconv.Itoa(p.pid),
			owner: owner, node: o.node, kind: o.kind, cpu: cpu, ram: p.rss, count: 1, pids: []int{p.pid}})
		g := groups[o.key]
		if g == nil {
			g = &loadRow{id: "g:" + o.key, name: o.name, owner: o.node, node: o.node, kind: o.kind}
			groups[o.key] = g
			keys = append(keys, o.key)
		}
		g.cpu += cpu
		g.ram += p.rss
		g.count++
		g.pids = append(g.pids, p.pid)
	}
	apps := make([]loadRow, 0, len(keys))
	for _, k := range keys {
		g := groups[k]
		if g.count > 1 {
			g.sub = fmt.Sprintf("×%d", g.count)
		}
		apps = append(apps, *g)
	}
	b.prevTicks, b.prevHost = ticks, hostTicks
	b.rows = [2][]loadRow{apps, processes}
	b.apps, b.processes = len(apps), len(processes)
}

func (b *loadBay) value(r loadRow) float64 {
	if b.sort == loadByRAM {
		return float64(r.ram)
	}
	return r.cpu
}

// rank orders the current mode's rows. A forced rank sorts outright. Otherwise
// it stays calm: a row passes the one above only after leading it by more
// than 10% for two samples in a row; rows that are new join at their place.
func (b *loadBay) rank(force bool) []loadRow {
	rows := b.rows[b.mode]
	by := make(map[string]loadRow, len(rows))
	for _, r := range rows {
		by[r.id] = r
	}
	desired := make([]string, 0, len(rows))
	for _, r := range rows {
		desired = append(desired, r.id)
	}
	sort.SliceStable(desired, func(i, j int) bool {
		a, c := by[desired[i]], by[desired[j]]
		if va, vc := b.value(a), b.value(c); va != vc {
			return va > vc
		}
		return a.name < c.name
	})
	var order []string
	if !force && len(b.order[b.mode]) > 0 {
		for _, id := range b.order[b.mode] {
			if _, ok := by[id]; ok {
				order = append(order, id)
			}
		}
		// New rows enter where the full sort would put them.
		known := make(map[string]bool, len(order))
		for _, id := range order {
			known[id] = true
		}
		for i, id := range desired {
			if known[id] {
				continue
			}
			at := min(i, len(order))
			order = append(order[:at], append([]string{id}, order[at:]...)...)
		}
		if b.pending == nil {
			b.pending = make(map[string]int)
		}
		leads := make(map[string]bool)
		for i := 1; i < len(order); i++ {
			up, down := b.value(by[order[i-1]]), b.value(by[order[i]])
			if down > up*1.1 && down-up > b.margin() {
				leads[order[i]] = true
			}
		}
		for id := range b.pending {
			if !leads[id] {
				delete(b.pending, id)
			}
		}
		for id := range leads {
			b.pending[id]++
		}
		// Bubble the rows that held their lead; each pass moves one place.
		for pass := 0; pass < len(order); pass++ {
			moved := false
			for i := 1; i < len(order); i++ {
				id := order[i]
				if b.pending[id] >= 2 && b.value(by[id]) > b.value(by[order[i-1]])*1.1 {
					order[i-1], order[i] = order[i], order[i-1]
					moved = true
				}
			}
			if !moved {
				break
			}
		}
	} else {
		order = desired
		b.pending = nil
	}
	b.order[b.mode] = order
	out := make([]loadRow, len(order))
	for i, id := range order {
		out[i] = by[id]
	}
	return out
}

// margin ignores differences too small to read: 0.05 points or 1 MiB.
func (b *loadBay) margin() float64 {
	if b.sort == loadByRAM {
		return 1 << 20
	}
	return .05
}

func (b *loadBay) setView(mode loadMode, by loadSort) {
	if mode != b.mode {
		b.order[mode] = nil
	}
	b.mode, b.sort = mode, by
	b.pending = nil
}

// loadRowsText encodes rows for C, one per line:
// id \t name \t sub \t owner \t node \t kind \t cpu \t ram bytes \t count
func loadRowsText(rows []loadRow) string {
	var sb strings.Builder
	clean := func(s string) string { return strings.NewReplacer("\t", " ", "\n", " ").Replace(s) }
	for _, r := range rows {
		fmt.Fprintf(&sb, "%s\t%s\t%s\t%s\t%s\t%c\t%.2f\t%d\t%d\n", clean(r.id), clean(r.name), clean(r.sub),
			clean(r.owner), clean(r.node), r.kind, r.cpu, r.ram, r.count)
	}
	return sb.String()
}

// hostCPUTicks sums the aggregate cpu line of /proc/stat.
func hostCPUTicks(stat string) uint64 {
	for _, line := range strings.Split(stat, "\n") {
		f := strings.Fields(line)
		if len(f) < 2 || f[0] != "cpu" {
			continue
		}
		var total uint64
		// user nice system idle iowait irq softirq steal; guest time is
		// already counted in user.
		for _, v := range f[1:min(len(f), 9)] {
			n, _ := strconv.ParseUint(v, 10, 64)
			total += n
		}
		return total
	}
	return 0
}
