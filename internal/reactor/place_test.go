package reactor

import (
	"os"
	"path/filepath"
	"reflect"
	"sort"
	"strings"
	"syscall"
	"testing"
)

func TestTargetsFollowEveryWindow(t *testing.T) {
	got := Targets([]Window{
		{PID: 10, Node: "Docs"}, {PID: 10, Node: "Docs"},
		{PID: 20, Node: "Docs"}, {PID: 20, Node: "Ops"},
		{PID: 30}, {PID: 0, Node: "Docs"}, {PID: 1, Node: "Docs"},
	})
	want := map[int]string{10: "node-Docs", 20: Shared, 30: Inbox}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("Targets = %v, want %v", got, want)
	}
}

// fakeTree is a cgroup root with leaves and a process tree.
type fakeTree struct {
	leaves  map[string][]int
	parents map[int]int
	gone    map[int]bool
	moves   []string
}

func (f *fakeTree) ops() ops {
	return ops{
		procs: func(dir string) ([]int, error) { return f.leaves[filepath.Base(dir)], nil },
		move: func(pid int, dir string) error {
			if f.gone[pid] {
				return syscall.ESRCH
			}
			to := filepath.Base(dir)
			for leaf, pids := range f.leaves {
				for i, p := range pids {
					if p == pid {
						f.leaves[leaf] = append(pids[:i:i], pids[i+1:]...)
					}
				}
			}
			f.leaves[to] = append(f.leaves[to], pid)
			f.moves = append(f.moves, filepath.Base(dir))
			return nil
		},
		parent: func(pid int) int { return f.parents[pid] },
		leaves: func(string) ([]string, error) {
			var out []string
			for leaf := range f.leaves {
				out = append(out, leaf)
			}
			sort.Strings(out)
			return out, nil
		},
		mkdir: func(dir string) error {
			if _, ok := f.leaves[filepath.Base(dir)]; !ok {
				f.leaves[filepath.Base(dir)] = nil
			}
			return nil
		},
		rmdir: func(dir string) error {
			if len(f.leaves[filepath.Base(dir)]) != 0 {
				return syscall.EBUSY
			}
			delete(f.leaves, filepath.Base(dir))
			return nil
		},
	}
}

func (f *fakeTree) leafOf(pid int) string {
	for leaf, pids := range f.leaves {
		for _, p := range pids {
			if p == pid {
				return leaf
			}
		}
	}
	return ""
}

func TestReconcileMovesProcessTrees(t *testing.T) {
	// 100 launcher (shell) → 101 Ghostty (window in Docs) → 102 shell → 103 build
	//                      → 104 GUI app started from that shell (window in Ops)
	// 200 Brave with windows in Docs and Ops; 300 shell helper with a window.
	f := &fakeTree{
		leaves:  map[string][]int{Shell: {100, 300}, Inbox: {101, 102, 103, 104, 200}, Shared: nil},
		parents: map[int]int{101: 100, 102: 101, 103: 102, 104: 102, 200: 100, 300: 100, 100: 1},
	}
	windows := []Window{{PID: 101, Node: "Docs"}, {PID: 104, Node: "Ops"},
		{PID: 200, Node: "Docs"}, {PID: 200, Node: "Ops"}, {PID: 300, Node: "Docs"}}
	if err := f.ops().reconcile("/r", []string{"Docs", "Ops"}, windows); err != nil {
		t.Fatal(err)
	}
	for pid, want := range map[int]string{101: "node-Docs", 102: "node-Docs", 103: "node-Docs",
		104: "node-Ops", 200: Shared, 100: Shell, 300: Shell} {
		if got := f.leafOf(pid); got != want {
			t.Errorf("pid %d in %q, want %q", pid, got, want)
		}
	}
	// Tractor-beam Ghostty to Ops: its whole tree follows, the GUI app stays.
	f.moves = nil
	windows[0].Node = "Ops"
	if err := f.ops().reconcile("/r", []string{"Docs", "Ops"}, windows); err != nil {
		t.Fatal(err)
	}
	for _, pid := range []int{101, 102, 103, 104} {
		if got := f.leafOf(pid); got != "node-Ops" {
			t.Errorf("after beam pid %d in %q", pid, got)
		}
	}
	if len(f.moves) != 3 {
		t.Errorf("moves = %v, want exactly the three Ghostty processes", f.moves)
	}
	// The same input again changes nothing.
	f.moves = nil
	if err := f.ops().reconcile("/r", []string{"Docs", "Ops"}, windows); err != nil || len(f.moves) != 0 {
		t.Fatalf("second pass moved %v (err %v)", f.moves, err)
	}
}

func TestReconcileRemovesDeletedNodes(t *testing.T) {
	f := &fakeTree{
		leaves:  map[string][]int{Shell: {100}, Inbox: nil, Shared: nil, "node-Old": {101, 102}},
		parents: map[int]int{101: 100, 102: 101},
		gone:    map[int]bool{},
	}
	// The Node was deleted and its window returned to Inbox; 102 has no window.
	if err := f.ops().reconcile("/r", nil, []Window{{PID: 101}}); err != nil {
		t.Fatal(err)
	}
	if _, ok := f.leaves["node-Old"]; ok {
		t.Fatalf("stale leaf kept: %v", f.leaves)
	}
	if f.leafOf(101) != Inbox || f.leafOf(102) != Inbox {
		t.Fatalf("processes not returned to inbox: %v", f.leaves)
	}
}

func TestReconcileIgnoresExitedProcesses(t *testing.T) {
	f := &fakeTree{
		leaves:  map[string][]int{Shell: nil, Inbox: {101}, Shared: nil},
		parents: map[int]int{101: 1},
		gone:    map[int]bool{101: true},
	}
	if err := f.ops().reconcile("/r", []string{"Docs"}, []Window{{PID: 101, Node: "Docs"}}); err != nil {
		t.Fatalf("an exited process is not an error: %v", err)
	}
}

func TestOfReadsUnifiedHierarchy(t *testing.T) {
	dir := t.TempDir()
	oldProc, oldFS := procFS, cgroupFS
	procFS, cgroupFS = dir, "/sys/fs/cgroup"
	t.Cleanup(func() { procFS, cgroupFS = oldProc, oldFS })
	if err := os.MkdirAll(filepath.Join(dir, "42"), 0o755); err != nil {
		t.Fatal(err)
	}
	data := "1:name=systemd:/x\n0::/user.slice/app.slice/s.scope/node-Docs\n"
	if err := os.WriteFile(filepath.Join(dir, "42", "cgroup"), []byte(data), 0o644); err != nil {
		t.Fatal(err)
	}
	got, err := Of(42)
	if err != nil || !strings.HasSuffix(got, "/s.scope/node-Docs") || !strings.HasPrefix(got, "/sys/fs/cgroup/") {
		t.Fatalf("Of = %q, %v", got, err)
	}
}
