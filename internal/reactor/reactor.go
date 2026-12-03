// Package reactor keeps a Mothership session's processes in cgroup v2
// leaves under one delegated root: shell/ for the session parts, inbox/ for
// Home and Inbox apps, shared/ for processes with windows in several Nodes,
// and node-<Name>/ for each named Node. It is accounting and suspension,
// not isolation. See docs/architecture/node-reactors.md.
package reactor

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"syscall"
)

const (
	// RootEnv names the reactor root for the session parts. Apps never
	// receive it.
	RootEnv    = "MOTHERSHIP_REACTOR_ROOT"
	Shell      = "shell"
	Inbox      = "inbox"
	Shared     = "shared"
	nodePrefix = "node-"
)

// Controllers are enabled for the leaves when the delegation allows them.
var Controllers = []string{"cpu", "memory", "pids"}

var (
	cgroupFS = "/sys/fs/cgroup"
	procFS   = "/proc"
)

var ErrNotDelegated = errors.New("cgroup is not delegated to this user")

// NodeLeaf is the leaf name of a named Node. Node names are already
// restricted to ASCII letters, digits, underscores and hyphens.
func NodeLeaf(name string) string { return nodePrefix + name }

// Of returns the cgroup v2 directory of pid; 0 means the caller.
func Of(pid int) (string, error) {
	p := "self"
	if pid != 0 {
		p = strconv.Itoa(pid)
	}
	data, err := os.ReadFile(filepath.Join(procFS, p, "cgroup"))
	if err != nil {
		return "", err
	}
	for _, line := range strings.Split(string(data), "\n") {
		if rest, ok := strings.CutPrefix(line, "0::"); ok {
			return filepath.Join(cgroupFS, rest), nil
		}
	}
	return "", errors.New("no cgroup v2 membership")
}

// Prepare makes the caller's own delegated cgroup a reactor root. It moves
// every process there into shell/, creates inbox/ and shared/ and enables
// the controllers it can. Children started afterwards inherit shell/.
func Prepare() (root string, enabled []string, err error) {
	root, err = Of(0)
	if err != nil {
		return "", nil, err
	}
	st, err := os.Stat(root)
	if err != nil {
		return "", nil, err
	}
	if sys, ok := st.Sys().(*syscall.Stat_t); !ok || int(sys.Uid) != os.Geteuid() {
		return "", nil, ErrNotDelegated
	}
	for _, leaf := range []string{Shell, Inbox, Shared} {
		if err := os.Mkdir(filepath.Join(root, leaf), 0o755); err != nil && !errors.Is(err, os.ErrExist) {
			return "", nil, err
		}
	}
	for range 5 {
		pids, err := Procs(root)
		if err != nil {
			return "", nil, err
		}
		if len(pids) == 0 {
			break
		}
		for _, pid := range pids {
			if err := Move(pid, filepath.Join(root, Shell)); err != nil && !errors.Is(err, syscall.ESRCH) {
				return "", nil, fmt.Errorf("move %d to shell: %w", pid, err)
			}
		}
	}
	if pids, _ := Procs(root); len(pids) != 0 {
		return "", nil, fmt.Errorf("processes remain in %s", root)
	}
	for _, c := range Controllers {
		if write(filepath.Join(root, "cgroup.subtree_control"), "+"+c) == nil {
			enabled = append(enabled, c)
		}
	}
	return root, enabled, nil
}

// Procs lists the processes directly in one cgroup.
func Procs(dir string) ([]int, error) {
	data, err := os.ReadFile(filepath.Join(dir, "cgroup.procs"))
	if err != nil {
		return nil, err
	}
	var out []int
	for _, f := range strings.Fields(string(data)) {
		if pid, err := strconv.Atoi(f); err == nil {
			out = append(out, pid)
		}
	}
	return out, nil
}

// Move places one process, with all its threads, in dir.
func Move(pid int, dir string) error {
	return write(filepath.Join(dir, "cgroup.procs"), strconv.Itoa(pid))
}

func write(path, value string) error {
	f, err := os.OpenFile(path, os.O_WRONLY, 0)
	if err != nil {
		return err
	}
	_, err = f.WriteString(value)
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	return err
}

func parentOf(pid int) int {
	data, err := os.ReadFile(filepath.Join(procFS, strconv.Itoa(pid), "stat"))
	if err != nil {
		return 0
	}
	i := strings.LastIndexByte(string(data), ')')
	if i < 0 {
		return 0
	}
	f := strings.Fields(string(data[i+1:]))
	if len(f) < 2 {
		return 0
	}
	ppid, _ := strconv.Atoi(f[1])
	return ppid
}

// LaunchDir is the leaf a new app for node starts in: the Node's leaf when
// it exists, otherwise inbox/. It is empty when the session has no reactor.
func LaunchDir(node string) string {
	root := os.Getenv(RootEnv)
	if root == "" {
		return ""
	}
	if node != "" {
		dir := filepath.Join(root, NodeLeaf(node))
		// A sleeping Node's leaf would freeze the new app before it maps.
		if st, err := os.Stat(dir); err == nil && st.IsDir() && !Frozen(dir) {
			return dir
		}
	}
	return filepath.Join(root, Inbox)
}
