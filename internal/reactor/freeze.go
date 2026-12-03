package reactor

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"time"
)

// FreezeTimeout is how long Freeze waits for the kernel to report a frozen
// leaf before it thaws it again.
const FreezeTimeout = 2 * time.Second

var errFreezeTimeout = errors.New("timed out waiting for the reactor")

// Freeze stops every process in dir and waits for cgroup.events to report
// frozen 1. On timeout it thaws dir again and returns an error.
func Freeze(dir string, timeout time.Duration) error {
	if err := write(filepath.Join(dir, "cgroup.freeze"), "1"); err != nil {
		return err
	}
	if err := waitFrozen(dir, true, timeout); err != nil {
		_ = write(filepath.Join(dir, "cgroup.freeze"), "0")
		return fmt.Errorf("freeze %s: %w", filepath.Base(dir), err)
	}
	return nil
}

// Thaw resumes dir and waits for frozen 0.
func Thaw(dir string, timeout time.Duration) error {
	if err := write(filepath.Join(dir, "cgroup.freeze"), "0"); err != nil {
		return err
	}
	if err := waitFrozen(dir, false, timeout); err != nil {
		return fmt.Errorf("thaw %s: %w", filepath.Base(dir), err)
	}
	return nil
}

// Frozen reports whether the kernel has frozen dir.
func Frozen(dir string) bool {
	v, known, _ := frozenState(dir)
	return known && v
}

// ThawAll clears the freeze request of every leaf under root without
// waiting. A crashed desktopd or a session teardown must not leave a
// process that only SIGKILL can stop.
func ThawAll(root string) error {
	if root == "" {
		return nil
	}
	entries, err := os.ReadDir(root)
	if err != nil {
		return err
	}
	var first error
	for _, e := range entries {
		path := filepath.Join(root, e.Name(), "cgroup.freeze")
		if !e.IsDir() {
			continue
		}
		if data, err := os.ReadFile(path); err != nil || strings.TrimSpace(string(data)) == "0" {
			continue
		}
		if err := write(path, "0"); err != nil && first == nil {
			first = err
		}
	}
	return first
}

// frozenState reads the frozen key; err is set when the leaf is gone.
func frozenState(dir string) (frozen, known bool, err error) {
	data, err := os.ReadFile(filepath.Join(dir, "cgroup.events"))
	if err != nil {
		return false, false, err
	}
	for _, line := range strings.Split(string(data), "\n") {
		if v, ok := strings.CutPrefix(line, "frozen "); ok {
			return strings.TrimSpace(v) == "1", true, nil
		}
	}
	return false, false, nil
}

func waitFrozen(dir string, want bool, timeout time.Duration) error {
	deadline := time.Now().Add(timeout)
	for {
		v, known, err := frozenState(dir)
		if err != nil {
			return err
		}
		if known && v == want {
			return nil
		}
		if time.Now().After(deadline) {
			return errFreezeTimeout
		}
		time.Sleep(5 * time.Millisecond)
	}
}
