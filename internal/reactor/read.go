package reactor

import (
	"bufio"
	"bytes"
	"os"
	"path/filepath"
	"strconv"
	"strings"
)

// Counters are one leaf's cumulative CPU time and the memory it holds.
// RAM is anon + shmem: file cache is excluded because the kernel drops it
// under pressure and a frozen Node gives it back.
type Counters struct {
	UsageUsec uint64
	RAM       uint64
}

// Read reads cpu.stat and memory.stat of one leaf.
func Read(dir string) (Counters, error) {
	var c Counters
	cpu, err := os.ReadFile(filepath.Join(dir, "cpu.stat"))
	if err != nil {
		return c, err
	}
	mem, err := os.ReadFile(filepath.Join(dir, "memory.stat"))
	if err != nil {
		return c, err
	}
	c.UsageUsec = statField(cpu, "usage_usec")
	c.RAM = statField(mem, "anon") + statField(mem, "shmem")
	return c, nil
}

func statField(data []byte, key string) uint64 {
	s := bufio.NewScanner(bytes.NewReader(data))
	for s.Scan() {
		k, v, ok := strings.Cut(s.Text(), " ")
		if ok && k == key {
			n, _ := strconv.ParseUint(strings.TrimSpace(v), 10, 64)
			return n
		}
	}
	return 0
}

// NodeLeaves returns the Node leaves under root by Node name.
func NodeLeaves(root string) (map[string]string, error) {
	entries, err := os.ReadDir(root)
	if err != nil {
		return nil, err
	}
	out := make(map[string]string)
	for _, e := range entries {
		if name, ok := strings.CutPrefix(e.Name(), nodePrefix); ok && e.IsDir() && name != "" {
			out[name] = filepath.Join(root, e.Name())
		}
	}
	return out, nil
}
