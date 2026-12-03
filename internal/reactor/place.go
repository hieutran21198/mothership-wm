package reactor

import (
	"errors"
	"os"
	"path/filepath"
	"strings"
	"syscall"
)

// Window is one live window's owning process and Node; an empty Node means
// Home or Inbox.
type Window struct {
	PID  int
	Node string
}

// Targets applies the placement rule: a process belongs to a Node only while
// every window it owns belongs to that Node. A process with windows in two
// places goes to shared/ and counts for no Node.
func Targets(windows []Window) map[int]string {
	places := make(map[int]string)
	for _, w := range windows {
		if w.PID <= 1 {
			continue
		}
		leaf := Inbox
		if w.Node != "" {
			leaf = NodeLeaf(w.Node)
		}
		if prev, ok := places[w.PID]; ok && prev != leaf {
			leaf = Shared
		}
		places[w.PID] = leaf
	}
	return places
}

// ops is the cgroup and process access Reconcile needs; tests replace it.
type ops struct {
	procs  func(dir string) ([]int, error)
	move   func(pid int, dir string) error
	parent func(pid int) int
	leaves func(root string) ([]string, error)
	mkdir  func(dir string) error
	rmdir  func(dir string) error
}

var system = ops{procs: Procs, move: Move, parent: parentOf, leaves: subdirs,
	mkdir: func(dir string) error {
		if err := os.Mkdir(dir, 0o755); err != nil && !errors.Is(err, os.ErrExist) {
			return err
		}
		return nil
	},
	rmdir: os.Remove}

func subdirs(root string) ([]string, error) {
	entries, err := os.ReadDir(root)
	if err != nil {
		return nil, err
	}
	var out []string
	for _, e := range entries {
		if e.IsDir() {
			out = append(out, e.Name())
		}
	}
	return out, nil
}

// Reconcile creates a leaf for each named Node, moves processes that are
// already in a movable leaf (inbox/, shared/ or a Node) to the leaf of their
// nearest window-owning ancestor, and removes leaves of Nodes that no longer
// exist. It never moves a process out of shell/ or from outside root. It is
// level-triggered: calling it again with the same input changes nothing.
func Reconcile(root string, nodes []string, windows []Window) error {
	return system.reconcile(root, nodes, windows)
}

func (o ops) reconcile(root string, nodes []string, windows []Window) error {
	var first error
	keep := func(err error) {
		if err != nil && first == nil && !errors.Is(err, syscall.ESRCH) {
			first = err
		}
	}
	want := map[string]bool{Inbox: true, Shared: true}
	for _, n := range nodes {
		want[NodeLeaf(n)] = true
	}
	for leaf := range want {
		keep(o.mkdir(filepath.Join(root, leaf)))
	}
	targets := Targets(windows)
	for pid, leaf := range targets {
		if !want[leaf] {
			targets[pid] = Inbox // a Node not in the catalog yet
		}
	}
	existing, err := o.leaves(root)
	if err != nil {
		return err
	}
	where := make(map[int]string)
	for _, leaf := range existing {
		if leaf != Inbox && leaf != Shared && !strings.HasPrefix(leaf, nodePrefix) {
			continue
		}
		pids, err := o.procs(filepath.Join(root, leaf))
		keep(err)
		for _, pid := range pids {
			where[pid] = leaf
		}
	}
	for pid, leaf := range where {
		target := o.owner(pid, targets, where)
		if target == "" && !want[leaf] {
			target = Inbox // its Node is gone
		}
		if target == "" || target == leaf {
			continue
		}
		if err := o.move(pid, filepath.Join(root, target)); err != nil {
			keep(err)
			continue
		}
		where[pid] = target
	}
	for _, leaf := range existing {
		if strings.HasPrefix(leaf, nodePrefix) && !want[leaf] {
			keep(o.rmdir(filepath.Join(root, leaf)))
		}
	}
	return first
}

// owner walks up from pid while the ancestors are in movable leaves and
// returns the leaf of the first window-owning process it meets.
func (o ops) owner(pid int, targets map[int]string, where map[int]string) string {
	for q, steps := pid, 0; q > 1 && steps < 64; q, steps = o.parent(q), steps+1 {
		if t, ok := targets[q]; ok {
			return t
		}
		if _, movable := where[q]; !movable {
			return ""
		}
	}
	return ""
}
