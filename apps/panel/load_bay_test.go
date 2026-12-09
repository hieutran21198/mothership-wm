//go:build linux

package main

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"mothership-wm/internal/domainipc"
)

func TestParseProcStatKeepsCommandsWithSpacesAndParentheses(t *testing.T) {
	name, ppid, ticks, kernel, ok := parseProcStat("42 (Web (Content) x) S 7 42 42 0 -1 4194560 10 0 0 0 120 30 0 0 20 0 1 0")
	if !ok || name != "Web (Content) x" || ppid != 7 || ticks != 150 || kernel {
		t.Fatalf("got %q ppid %d ticks %d kernel %v ok %v", name, ppid, ticks, kernel, ok)
	}
	if _, _, _, kernel, _ := parseProcStat("3 (kworker/0:1) I 2 0 0 0 -1 69238880 0 0 0 0 5 9 0 0"); !kernel {
		t.Fatal("PF_KTHREAD must mark a kernel thread")
	}
}

func TestReadProcessesReadsStatAndResidentPages(t *testing.T) {
	root := t.TempDir()
	write := func(pid, stat, statm string) {
		dir := filepath.Join(root, pid)
		os.MkdirAll(dir, 0o755)
		os.WriteFile(filepath.Join(dir, "stat"), []byte(stat), 0o644)
		os.WriteFile(filepath.Join(dir, "statm"), []byte(statm), 0o644)
	}
	write("10", "10 (ghostty) S 1 10 10 0 -1 0 0 0 0 0 50 25 0 0", "900 300 20 1 0 100 0")
	os.MkdirAll(filepath.Join(root, "self"), 0o755)
	procs := readProcesses(root, 4096)
	if len(procs) != 1 || procs[0].pid != 10 || procs[0].ticks != 75 || procs[0].rss != 300*4096 {
		t.Fatalf("got %+v", procs)
	}
}

func sampleTree() ([]procStat, []domainipc.Window) {
	procs := []procStat{
		{pid: 1, ppid: 0, name: "systemd"},
		{pid: 2, ppid: 0, name: "kthreadd", kernel: true},
		{pid: 50, ppid: 1, name: "systemd"}, // user manager
		{pid: 60, ppid: 50, name: "pipewire"},
		{pid: 61, ppid: 60, name: "pipewire-helper"},
		{pid: 100, ppid: 50, name: "mothership-wm"},
		{pid: 110, ppid: 100, name: "mothership-panel"},
		{pid: 120, ppid: 110, name: "firefox"},
		{pid: 121, ppid: 120, name: "Web Content"},
		{pid: 130, ppid: 110, name: "ghostty"},
		{pid: 131, ppid: 130, name: "fish"},
		{pid: 132, ppid: 131, name: "cargo"},
		{pid: 140, ppid: 110, name: "nautilus"},
		{pid: 150, ppid: 110, name: "pactl"},
	}
	windows := []domainipc.Window{
		{ID: 1, PID: 120, Domain: "Research", Mapped: true, AppID: "firefox"},
		{ID: 2, PID: 130, Domain: "Dev", Mapped: true, AppID: "com.mitchellh.ghostty"},
		{ID: 3, PID: 140, Mapped: true, AppID: "org.gnome.Nautilus"},
		{ID: 4, PID: 999, Domain: "Ops", Mapped: false},
	}
	return procs, windows
}

func TestOwnersGroupUnderWindowsShellAndTopProcess(t *testing.T) {
	procs, windows := sampleTree()
	o := owners(procs, windows)
	check := func(pid int, name, node string, kind loadKind) {
		t.Helper()
		if got := o[pid]; got.name != name || got.node != node || got.kind != kind {
			t.Fatalf("pid %d: got %+v, want %s %s %c", pid, got, name, node, kind)
		}
	}
	check(121, "Firefox", "Research", loadApp)
	check(132, "Ghostty", "Dev", loadApp)
	check(140, "Nautilus", "Inbox", loadApp)
	check(150, "mothership-panel", "Shell", loadShell)
	check(100, "mothership-wm", "Shell", loadShell)
	check(61, "pipewire", "System", loadSystem)
	check(2, "kernel threads", "", loadSystem)
	if o[121].key != o[120].key || o[132].key != o[130].key {
		t.Fatal("a window's children must share its group")
	}
}

func TestUpdateSharesAreOfTheWholeHost(t *testing.T) {
	procs, windows := sampleTree()
	var b loadBay
	b.update(procs, windows, 1000)
	for _, r := range b.rows[loadApps] {
		if r.cpu != 0 {
			t.Fatalf("first sample has no delta: %+v", r)
		}
	}
	next := append([]procStat(nil), procs...)
	for i := range next {
		switch next[i].pid {
		case 121:
			next[i].ticks += 30
		case 132:
			next[i].ticks += 50
		}
		next[i].rss = 1 << 20
	}
	b.update(next, windows, 1200)
	got := map[string]loadRow{}
	for _, r := range b.rows[loadApps] {
		got[r.name] = r
	}
	if got["Firefox"].cpu != 15 || got["Ghostty"].cpu != 25 || got["Ghostty"].count != 3 || got["Ghostty"].ram != 3<<20 {
		t.Fatalf("got Firefox %+v Ghostty %+v", got["Firefox"], got["Ghostty"])
	}
	if b.processes != len(procs) || len(b.rows[loadProcesses]) != len(procs) {
		t.Fatalf("processes %d", b.processes)
	}
}

func rowsWith(values map[string]float64) []loadRow {
	var rows []loadRow
	for id, v := range values {
		rows = append(rows, loadRow{id: id, name: id, cpu: v})
	}
	return rows
}

func ids(rows []loadRow) string {
	var s []string
	for _, r := range rows {
		s = append(s, r.id)
	}
	return strings.Join(s, ",")
}

func TestRankStaysCalmUntilALeadHoldsTwoSamples(t *testing.T) {
	var b loadBay
	b.rows[loadApps] = rowsWith(map[string]float64{"a": 10, "b": 5, "c": 1})
	if got := ids(b.rank(true)); got != "a,b,c" {
		t.Fatalf("forced rank: %s", got)
	}
	// Noise: b edges past a by less than 10%.
	b.rows[loadApps] = rowsWith(map[string]float64{"a": 10, "b": 10.5, "c": 1})
	if got := ids(b.rank(false)); got != "a,b,c" {
		t.Fatalf("small lead must not swap: %s", got)
	}
	// A real lead: one sample waits, the second swaps.
	b.rows[loadApps] = rowsWith(map[string]float64{"a": 10, "b": 5, "c": 30})
	if got := ids(b.rank(false)); got != "a,b,c" {
		t.Fatalf("one sample must not swap: %s", got)
	}
	if got := ids(b.rank(false)); got != "c,a,b" {
		t.Fatalf("held lead must climb: %s", got)
	}
	// A lead that breaks resets the count.
	b.rows[loadApps] = rowsWith(map[string]float64{"a": 10, "b": 20, "c": 30})
	b.rank(false)
	b.rows[loadApps] = rowsWith(map[string]float64{"a": 10, "b": 9, "c": 30})
	b.rank(false)
	b.rows[loadApps] = rowsWith(map[string]float64{"a": 10, "b": 20, "c": 30})
	if got := ids(b.rank(false)); got != "c,a,b" {
		t.Fatalf("an interrupted lead must start again: %s", got)
	}
	// New rows join where the sort puts them; gone rows leave.
	b.rows[loadApps] = rowsWith(map[string]float64{"a": 10, "c": 30, "d": 15})
	if got := ids(b.rank(false)); got != "c,d,a" {
		t.Fatalf("new row placement: %s", got)
	}
}

func TestSetViewSortsByRAMAndResetsOrder(t *testing.T) {
	var b loadBay
	b.rows[loadApps] = []loadRow{{id: "a", name: "a", cpu: 9, ram: 1}, {id: "b", name: "b", cpu: 1, ram: 9}}
	b.rank(true)
	b.setView(loadApps, loadByRAM)
	if got := ids(b.rank(true)); got != "b,a" {
		t.Fatalf("RAM sort: %s", got)
	}
}

func TestLoadRowsTextAndHostTicks(t *testing.T) {
	text := loadRowsText([]loadRow{{id: "g:app:1", name: "Fire\tfox", sub: "×8", owner: "Research", node: "Research", kind: loadApp, cpu: 6.25, ram: 2048, count: 8}})
	if text != "g:app:1\tFire fox\t×8\tResearch\tResearch\ta\t6.25\t2048\t8\n" {
		t.Fatalf("got %q", text)
	}
	if got := hostCPUTicks("cpu  1 2 3 4 5 6 7 8 100 100\ncpu0 1 1 1 1\n"); got != 36 {
		t.Fatalf("host ticks %d", got)
	}
}
