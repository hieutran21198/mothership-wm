package unixapi

import (
	"errors"
	"fmt"
	"net"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"testing"
	"time"

	"mothership-wm/internal/domainipc"
	"mothership-wm/internal/reactor"
)

// wmLog answers every WM command and records it with the reactor calls, in order.
type wmLog struct {
	mu    sync.Mutex
	lines []string
}

func (l *wmLog) add(s string) {
	l.mu.Lock()
	l.lines = append(l.lines, s)
	l.mu.Unlock()
}

func (l *wmLog) take() []string {
	l.mu.Lock()
	defer l.mu.Unlock()
	out := l.lines
	l.lines = nil
	return out
}

func autoApply(t *testing.T, wm *net.UnixConn, log *wmLog) {
	_ = wm.SetReadDeadline(time.Time{})
	go func() {
		for {
			p, err := domainipc.Read(wm)
			if err != nil {
				return
			}
			f := strings.Fields(p)
			// Drop the serial so the test can compare commands.
			log.add(strings.Join(append([]string{f[0]}, f[2:]...), " "))
			if domainipc.Write(wm, "applied "+f[1]) != nil {
				return
			}
		}
	}()
}

func cryoServer(t *testing.T) (testServer, *net.UnixConn, *wmLog, string) {
	root := t.TempDir()
	for _, leaf := range []string{"node-Dev", "node-Ops"} {
		if err := os.Mkdir(filepath.Join(root, leaf), 0o755); err != nil {
			t.Fatal(err)
		}
	}
	t.Setenv(reactor.RootEnv, root)
	log := &wmLog{}
	saved := cryo()
	t.Cleanup(func() { setCryo(func(h *cryoHooks) { *h = saved }) })
	setCryo(func(h *cryoHooks) {
		h.freeze = func(dir string, _ time.Duration) error { log.add("freeze " + filepath.Base(dir)); return nil }
		h.thaw = func(dir string, _ time.Duration) error { log.add("thaw " + filepath.Base(dir)); return nil }
		h.thawAll = func(string) error { log.add("thaw-all"); return nil }
		h.cgroup = func(pid int) (string, error) {
			if pid == 200 {
				return root + "/shared", nil
			}
			return root + "/node-Dev", nil
		}
	})
	s := newTestServer(t)
	wm := s.register()
	send(t, wm, "ready_cryo")
	autoApply(t, wm, log)
	s.ok("create", `{"domain":"Dev"}`)
	s.ok("create", `{"domain":"Ops"}`)
	s.window(wm, 7, 100, "Dev")
	s.window(wm, 8, 200, "Ops")
	s.window(wm, 9, 300, "Ops")
	s.ok("unassign", fmt.Sprintf(`{"window_id":9,"session":%q}`, sessionID))
	s.ok("home", `{}`)
	log.take()
	return s, wm, log, root
}

func setCryo(change func(*cryoHooks)) {
	cryoMu.Lock()
	change(&cryoImpl)
	cryoMu.Unlock()
}

func cryoOf(s testServer, name string) int64 {
	for _, p := range s.snapshot().NodeProfiles {
		if p.Domain == name {
			return p.Cryo
		}
	}
	return -1
}

func TestCryosleepHoldsThenFreezesAndEntryThawsFirst(t *testing.T) {
	s, _, log, _ := cryoServer(t)
	s.ok(domainipc.NodeSleepMethod, `{"domain":"Dev"}`)
	if got := strings.Join(log.take(), "|"); got != "cryo hold 7|freeze node-Dev" {
		t.Fatalf("sleep sequence %q", got)
	}
	if cryoOf(s, "Dev") <= 0 {
		t.Fatal("snapshot does not report Cryosleep")
	}
	// Membership is fixed while asleep.
	s.refused("assign", fmt.Sprintf(`{"domain":"Dev","window_id":9,"session":%q}`, sessionID), "rejected")
	s.refused("unassign", fmt.Sprintf(`{"window_id":7,"session":%q}`, sessionID), "rejected")
	s.refused(domainipc.NodeSleepMethod, `{"domain":"Dev"}`, "rejected")

	s.ok("focus", `{"domain":"Dev"}`)
	got := log.take()
	if len(got) != 3 || got[0] != "thaw node-Dev" || got[1] != "cryo release 7" || !strings.HasPrefix(got[2], "node ") {
		t.Fatalf("entry sequence %q", got)
	}
	if cryoOf(s, "Dev") != 0 {
		t.Fatal("Node still asleep after entry")
	}
	// The shown Node cannot sleep.
	s.refused(domainipc.NodeSleepMethod, `{"domain":"Dev"}`, "rejected")
}

func TestCryosleepRefusesSharedApps(t *testing.T) {
	s, _, log, _ := cryoServer(t)
	f := s.refused(domainipc.NodeSleepMethod, `{"domain":"Ops"}`, "rejected")
	if !strings.Contains(f.Message, "shares its app") {
		t.Fatalf("reason %q", f.Message)
	}
	if got := log.take(); len(got) != 0 {
		t.Fatalf("refusal reached the WM or reactor: %q", got)
	}
}

func TestCryosleepFailureReleasesTheHold(t *testing.T) {
	s, _, log, _ := cryoServer(t)
	setCryo(func(h *cryoHooks) { h.freeze = func(string, time.Duration) error { return errors.New("timed out") } })
	s.refused(domainipc.NodeSleepMethod, `{"domain":"Dev"}`, "rejected")
	if got := strings.Join(log.take(), "|"); got != "cryo hold 7|cryo release 7" {
		t.Fatalf("failure sequence %q", got)
	}
	if cryoOf(s, "Dev") != 0 {
		t.Fatal("failed freeze left Cryosleep set")
	}
}

func TestWakeAndDeleteWhileAsleep(t *testing.T) {
	s, _, log, _ := cryoServer(t)
	s.ok(domainipc.NodeSleepMethod, `{"domain":"Dev"}`)
	log.take()
	s.ok(domainipc.NodeWakeMethod, `{"domain":"Dev"}`)
	if got := strings.Join(log.take(), "|"); got != "thaw node-Dev|cryo release 7" {
		t.Fatalf("wake sequence %q", got)
	}
	s.ok(domainipc.NodeWakeMethod, `{"domain":"Dev"}`) // awake: nothing to do
	s.ok(domainipc.NodeSleepMethod, `{"domain":"Dev"}`)
	log.take()
	s.ok("delete", `{"domain":"Dev","force":true}`)
	if got := log.take(); len(got) < 2 || got[0] != "thaw node-Dev" || got[1] != "cryo release 7" {
		t.Fatalf("delete sequence %q", got)
	}
}

func TestWMDisconnectThawsEverything(t *testing.T) {
	s, wm, log, _ := cryoServer(t)
	s.ok(domainipc.NodeSleepMethod, `{"domain":"Dev"}`)
	log.take()
	wm.Close()
	deadline := time.Now().Add(domainipc.Timeout)
	for cryoOf(s, "Dev") != 0 {
		if time.Now().After(deadline) {
			t.Fatal("Cryosleep outlived the WM session")
		}
		time.Sleep(5 * time.Millisecond)
	}
	if got := log.take(); len(got) == 0 || got[0] != "thaw-all" {
		t.Fatalf("disconnect sequence %q", got)
	}
}
