package reactor

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func leaf(t *testing.T, root, name, freeze, frozen string) string {
	t.Helper()
	dir := filepath.Join(root, name)
	if err := os.MkdirAll(dir, 0o755); err != nil {
		t.Fatal(err)
	}
	_ = os.WriteFile(filepath.Join(dir, "cgroup.freeze"), []byte(freeze+"\n"), 0o644)
	_ = os.WriteFile(filepath.Join(dir, "cgroup.events"), []byte("populated 1\nfrozen "+frozen+"\n"), 0o644)
	return dir
}

func read(t *testing.T, path string) string {
	t.Helper()
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	return strings.TrimSpace(string(data))
}

func TestFreezeWaitsForTheKernel(t *testing.T) {
	root := t.TempDir()
	dir := leaf(t, root, "node-Docs", "0", "0")
	go func() {
		time.Sleep(20 * time.Millisecond)
		_ = os.WriteFile(filepath.Join(dir, "cgroup.events"), []byte("populated 1\nfrozen 1\n"), 0o644)
	}()
	if err := Freeze(dir, time.Second); err != nil {
		t.Fatal(err)
	}
	if read(t, filepath.Join(dir, "cgroup.freeze")) != "1" || !Frozen(dir) {
		t.Fatal("not frozen")
	}
}

func TestFreezeTimeoutThawsAgain(t *testing.T) {
	dir := leaf(t, t.TempDir(), "node-Docs", "0", "0")
	if err := Freeze(dir, 30*time.Millisecond); err == nil {
		t.Fatal("a leaf that never froze must fail")
	}
	if read(t, filepath.Join(dir, "cgroup.freeze")) != "0" {
		t.Fatal("timed-out freeze left the request set")
	}
}

func TestThawAllClearsEveryRequest(t *testing.T) {
	root := t.TempDir()
	a := leaf(t, root, "node-A", "1", "1")
	b := leaf(t, root, "node-B", "0", "0")
	_ = os.WriteFile(filepath.Join(root, "cgroup.procs"), nil, 0o644)
	if err := ThawAll(root); err != nil {
		t.Fatal(err)
	}
	if read(t, filepath.Join(a, "cgroup.freeze")) != "0" || read(t, filepath.Join(b, "cgroup.freeze")) != "0" {
		t.Fatal("freeze request kept")
	}
	if ThawAll("") != nil {
		t.Fatal("no root is not an error")
	}
}
