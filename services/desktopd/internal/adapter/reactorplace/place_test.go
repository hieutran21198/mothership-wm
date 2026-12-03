package reactorplace

import (
	"context"
	"os"
	"path/filepath"
	"sync"
	"testing"
	"time"

	"mothership-wm/services/desktopd/internal/app"
)

type source struct {
	mu      sync.Mutex
	snap    app.Snapshot
	updates chan app.Update
}

func (s *source) Subscribe() (app.Snapshot, <-chan app.Update, func(), error) {
	return s.Snapshot(), s.updates, func() {}, nil
}
func (s *source) Snapshot() app.Snapshot { s.mu.Lock(); defer s.mu.Unlock(); return s.snap }

func TestNodeChangesReachTheReactorTree(t *testing.T) {
	root := t.TempDir()
	for _, leaf := range []string{"shell", "inbox", "shared", "node-Old"} {
		if err := os.Mkdir(filepath.Join(root, leaf), 0o755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(filepath.Join(root, leaf, "cgroup.procs"), nil, 0o644); err != nil {
			t.Fatal(err)
		}
	}
	src := &source{snap: app.Snapshot{Domains: []string{"Old"}}, updates: make(chan app.Update, 4)}
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	// A plain directory has no cgroup.procs for new leaves; errors are reported, not fatal.
	go Run(ctx, root, src, func(error) {})

	waitFor := func(what string, ok func() bool) {
		t.Helper()
		for deadline := time.Now().Add(2 * time.Second); time.Now().Before(deadline); time.Sleep(10 * time.Millisecond) {
			if ok() {
				return
			}
		}
		t.Fatalf("timed out waiting for %s", what)
	}
	exists := func(leaf string) bool { _, err := os.Stat(filepath.Join(root, leaf)); return err == nil }
	waitFor("Old leaf kept at start", func() bool { return exists("node-Old") })

	// A rename arrives as a catalog change: the new leaf appears, the old goes.
	src.mu.Lock()
	src.snap = app.Snapshot{Domains: []string{"Docs"}}
	src.mu.Unlock()
	os.Remove(filepath.Join(root, "node-Old", "cgroup.procs")) // an empty cgroup directory
	src.updates <- app.Update{Kind: app.AgentUpdated}          // ignored
	src.updates <- app.Update{Kind: app.DomainRenamed, Domain: "Old"}
	waitFor("Docs leaf", func() bool { return exists("node-Docs") })
	waitFor("Old leaf removed", func() bool { return !exists("node-Old") })
}
