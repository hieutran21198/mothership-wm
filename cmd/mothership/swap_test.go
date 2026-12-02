package main

import (
	"bufio"
	"bytes"
	"context"
	"errors"
	"fmt"
	"io"
	"net"
	"os"
	"os/exec"
	"os/signal"
	"path/filepath"
	"slices"
	"strconv"
	"strings"
	"sync"
	"syscall"
	"testing"
	"time"

	"mothership-wm/internal/domainipc"
)

// fakeWM reads Panel PIDs from the identity pipe, one per line, logs them
// and reports SHELL_READY for a live Panel whose build maps its surface.
func fakeWM() {
	if os.Getenv(screenshotPanelFD) != "3" {
		return
	}
	scan := bufio.NewScanner(os.NewFile(3, "panel-identity"))
	for scan.Scan() {
		pid, err := strconv.Atoi(scan.Text())
		if err != nil {
			continue
		}
		if log := os.Getenv("MOTHERSHIP_LAUNCH_TEST_LOG"); log != "" {
			if f, err := os.OpenFile(log, os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0600); err == nil {
				fmt.Fprintln(f, pid)
				f.Close()
			}
		}
		go func() {
			time.Sleep(30 * time.Millisecond)
			args, err := os.ReadFile(fmt.Sprintf("/proc/%d/cmdline", pid))
			if err != nil {
				return
			}
			argv0, _, _ := bytes.Cut(args, []byte{0})
			switch behaviour(filepath.Dir(string(argv0))) {
			case "ready", "app", "crash":
				fmt.Println("SHELL_READY")
			}
		}()
	}
}

func behaviour(dir string) string {
	data, _ := os.ReadFile(filepath.Join(dir, "behaviour"))
	return strings.TrimSpace(string(data))
}

func fakePanel(stop context.Context) {
	exe, _ := os.Executable()
	dir := filepath.Dir(os.Args[0])
	handoff := make(chan os.Signal, 1)
	switch behaviour(dir) {
	case "":
		os.Exit(23)
	case "exit":
		os.Exit(7)
	case "hang":
		signal.Ignore(syscall.SIGUSR1)
		<-stop.Done()
		os.Exit(0)
	case "crash":
		time.Sleep(150 * time.Millisecond)
		os.Exit(5)
	case "app":
		app := exec.Command(exe)
		app.Args[0] = "test-app"
		// Like a GLib-spawned app, it keeps the Panel's stdout open.
		app.Stdout = os.Stdout
		if err := app.Start(); err != nil {
			os.Exit(9)
		}
		_ = os.WriteFile(filepath.Join(dir, "app.pid"), []byte(strconv.Itoa(app.Process.Pid)), 0600)
		signal.Notify(handoff, syscall.SIGUSR1)
		select {
		case <-handoff:
		case <-stop.Done():
			_ = app.Process.Signal(syscall.SIGTERM)
			_ = app.Wait()
		}
		os.Exit(0)
	}
	signal.Notify(handoff, syscall.SIGUSR1)
	select {
	case <-handoff:
	case <-stop.Done():
	}
	os.Exit(0)
}

type syncBuffer struct {
	sync.Mutex
	bytes.Buffer
}

func (b *syncBuffer) Write(p []byte) (int, error) {
	b.Lock()
	defer b.Unlock()
	return b.Buffer.Write(p)
}

func (b *syncBuffer) String() string {
	b.Lock()
	defer b.Unlock()
	return b.Buffer.String()
}

func build(t *testing.T, root, name, does string) string {
	t.Helper()
	exe, err := os.Executable()
	if err != nil {
		t.Fatal(err)
	}
	dir := filepath.Join(root, name)
	if err := os.MkdirAll(dir, 0700); err != nil {
		t.Fatal(err)
	}
	for _, part := range []string{"mothership-desktopd", "mothership-wm", panelBinary} {
		if err := os.Symlink(exe, filepath.Join(dir, part)); err != nil {
			t.Fatal(err)
		}
	}
	setBehaviour(t, dir, does)
	if err := os.WriteFile(filepath.Join(dir, candidateMarker), nil, 0600); err != nil {
		t.Fatal(err)
	}
	return dir
}

func setBehaviour(t *testing.T, dir, does string) {
	t.Helper()
	if err := os.WriteFile(filepath.Join(dir, "behaviour"), []byte(does), 0600); err != nil {
		t.Fatal(err)
	}
}

func alive(pid int) bool {
	data, err := os.ReadFile(fmt.Sprintf("/proc/%d/stat", pid))
	if err != nil {
		return false
	}
	end := bytes.LastIndexByte(data, ')')
	return end > 0 && !bytes.HasPrefix(bytes.TrimSpace(data[end+1:]), []byte("Z"))
}

func TestSwapKeepsAppsAndRollsBack(t *testing.T) {
	defer func(start, stop, grace time.Duration) {
		startTimeout, stopTimeout, panelGrace = start, stop, grace
	}(startTimeout, stopTimeout, panelGrace)
	startTimeout, stopTimeout, panelGrace = 600*time.Millisecond, 300*time.Millisecond, 400*time.Millisecond

	host, root := t.TempDir(), t.TempDir()
	if err := os.Chmod(host, 0700); err != nil {
		t.Fatal(err)
	}
	parent, err := net.ListenUnix("unix", &net.UnixAddr{Name: filepath.Join(host, "host-display"), Net: "unix"})
	if err != nil {
		t.Fatal(err)
	}
	defer parent.Close()
	running := build(t, root, "running", "app")
	good := build(t, root, "good", "ready")
	exits := build(t, root, "exits", "exit")
	hangs := build(t, root, "hangs", "hang")
	crashes := build(t, root, "crashes", "crash")
	log := filepath.Join(root, "identity.log")

	t.Setenv("MOTHERSHIP_LAUNCH_TEST_CHILD", "")
	env := []string{"XDG_RUNTIME_DIR=" + host, "WAYLAND_DISPLAY=host-display",
		"MOTHERSHIP_LAUNCH_TEST_CHILD=1", "MOTHERSHIP_LAUNCH_TEST_LOG=" + log}
	ctx, cancel := context.WithTimeout(context.Background(), 30*time.Second)
	defer cancel()
	var out syncBuffer
	result := make(chan error, 1)
	go func() { result <- run(ctx, running, env, &out, io.Discard) }()
	for i := 0; !strings.Contains(out.String(), "ready in Home"); i++ {
		if i > 300 {
			t.Fatalf("session not ready: %q", out.String())
		}
		time.Sleep(10 * time.Millisecond)
	}
	socket, err := findSession(host, "")
	if err != nil {
		t.Fatal(err)
	}
	if info, err := os.Stat(socket); err != nil || info.Mode().Perm() != 0600 {
		t.Fatalf("control socket must be private: %v", err)
	}
	t.Setenv("MOTHERSHIP_SESSION", socket)
	if err := replacePanel([]string{"--check"}, io.Discard); err != nil {
		t.Fatalf("matching Panel preflight: %v", err)
	}
	data, err := os.ReadFile(filepath.Join(running, "app.pid"))
	if err != nil {
		t.Fatal(err)
	}
	app, _ := strconv.Atoi(string(data))

	swap := func(candidate string) swapReply {
		t.Helper()
		reply, err := requestReplacement(context.Background(), socket, candidate)
		if err != nil {
			t.Fatal(err)
		}
		return reply
	}
	if r := swap(good); r.Result != "replaced" || r.Build != good {
		t.Fatalf("swap: %+v", r)
	}
	if !alive(app) {
		t.Fatal("an app launched by the replaced Panel stopped")
	}
	if r := swap(exits); r.Result != "rolled_back" || r.Reason != "exited 7" || r.Build != good {
		t.Fatalf("exit at start: %+v", r)
	}
	if r := swap(crashes); r.Result != "rolled_back" || r.Reason != "exited 5" || r.Build != good {
		t.Fatalf("crash in grace: %+v", r)
	}

	hung := make(chan swapReply, 1)
	go func() {
		reply, _ := requestReplacement(context.Background(), socket, hangs)
		hung <- reply
	}()
	time.Sleep(100 * time.Millisecond)
	if r := swap(good); r.Result != "busy" {
		t.Fatalf("second request during a swap: %+v", r)
	}
	if r := <-hung; r.Result != "rolled_back" || r.Reason != "not_ready" || r.Build != good {
		t.Fatalf("never ready: %+v", r)
	}

	conn, err := domainipc.Dial(context.Background(), socket)
	if err != nil {
		t.Fatal(err)
	}
	_ = domainipc.WriteJSON(conn, swapRequest{Version: controlVersion, Op: replaceOp, Contract: "other", Candidate: good})
	packet, err := domainipc.Read(conn)
	conn.Close()
	if r, err := domainipc.Decode[swapReply]([]byte(packet)); err != nil || r.Result != "refused" {
		t.Fatalf("contract mismatch: %+v, %v", r, err)
	}

	// Both Panels fail: the session stays and accepts another swap.
	setBehaviour(t, good, "exit")
	if r := swap(exits); r.Result != "panel_unavailable" || !strings.Contains(r.Reason, "previous Panel exited 7") {
		t.Fatalf("both fail: %+v", r)
	}
	setBehaviour(t, good, "ready")
	if r := swap(good); r.Result != "replaced" {
		t.Fatalf("swap without a Panel: %+v", r)
	}

	pids, _ := os.ReadFile(log)
	// running, good, exits, good, crashes, good, hangs, good, exits, good(fails), good
	if n := len(strings.Fields(string(pids))); n != 11 {
		t.Fatalf("WM received %d Panel PIDs, want 11: %q", n, pids)
	}
	if got := strings.Count(out.String(), "MOTHERSHIP_PANEL_BUILD="+good); got != 5 {
		t.Fatalf("build lines: %q", out.String())
	}

	cancel()
	if err := <-result; err != nil {
		t.Fatal(err)
	}
	if alive(app) {
		t.Fatal("adopted app outlived the session")
	}
	if paths, _ := filepath.Glob(filepath.Join(host, "mothership-*")); len(paths) != 0 {
		t.Fatalf("session leaked %v", paths)
	}
}

func TestCommittedPanelExitEndsSession(t *testing.T) {
	defer func(grace time.Duration) { panelGrace = grace }(panelGrace)
	panelGrace = 100 * time.Millisecond
	host, root := t.TempDir(), t.TempDir()
	if err := os.Chmod(host, 0700); err != nil {
		t.Fatal(err)
	}
	parent, err := net.ListenUnix("unix", &net.UnixAddr{Name: filepath.Join(host, "host-display"), Net: "unix"})
	if err != nil {
		t.Fatal(err)
	}
	defer parent.Close()
	running := build(t, root, "running", "ready")
	next := build(t, root, "later", "ready")
	t.Setenv("MOTHERSHIP_LAUNCH_TEST_CHILD", "")
	env := []string{"XDG_RUNTIME_DIR=" + host, "WAYLAND_DISPLAY=host-display", "MOTHERSHIP_LAUNCH_TEST_CHILD=1"}
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()
	var out syncBuffer
	result := make(chan error, 1)
	go func() { result <- run(ctx, running, env, &out, io.Discard) }()
	for i := 0; !strings.Contains(out.String(), "ready in Home"); i++ {
		if i > 300 {
			t.Fatalf("session not ready: %q", out.String())
		}
		time.Sleep(10 * time.Millisecond)
	}
	socket, err := findSession(host, "")
	if err != nil {
		t.Fatal(err)
	}
	if r, err := requestReplacement(context.Background(), socket, next); err != nil || r.Result != "replaced" {
		t.Fatalf("swap: %+v, %v", r, err)
	}
	var panel int
	entries, _ := os.ReadDir("/proc")
	for _, e := range entries {
		pid, err := strconv.Atoi(e.Name())
		if err != nil {
			continue
		}
		args, _ := os.ReadFile(fmt.Sprintf("/proc/%d/cmdline", pid))
		argv0, _, _ := bytes.Cut(args, []byte{0})
		if strings.HasSuffix(string(argv0), "/later/"+panelBinary) {
			panel = pid
		}
	}
	if panel == 0 {
		t.Fatal("replacement Panel not found")
	}
	_ = syscall.Kill(panel, syscall.SIGKILL)
	select {
	case err := <-result:
		if err == nil || !strings.Contains(err.Error(), "Shell exited while running") {
			t.Fatalf("committed Panel exit: %v", err)
		}
	case <-time.After(5 * time.Second):
		t.Fatal("session did not end after the committed Panel exited")
	}
}

func TestAdoptedReadsOnlyPanelGroupChildren(t *testing.T) {
	proc := t.TempDir()
	stat := map[string]string{
		"10": "10 (mothership-com) S 1 10 10", // the Panel itself
		"11": "11 (ghostty) S 1 10 10",        // adopted app
		"12": "12 (brave (x) y) Z 1 10 10",    // adopted zombie
		"13": "13 (dbus-daemon) S 1 1 1",      // launcher's own child
		"14": "14 (sh) S 7 10 10",             // still the app's child
		"15": "15 (later) S 1 20 20",          // a later Panel group
		"x":  "not a pid",
	}
	for pid, line := range stat {
		if err := os.MkdirAll(filepath.Join(proc, pid), 0700); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(filepath.Join(proc, pid, "stat"), []byte(line), 0600); err != nil {
			t.Fatal(err)
		}
	}
	live, zombies := adopted(proc, 1, map[int]bool{10: true, 20: true})
	slices.Sort(live)
	if !slices.Equal(live, []int{11, 15}) || !slices.Equal(zombies, []int{12}) {
		t.Fatalf("live %v zombies %v", live, zombies)
	}
}

func TestFindSessionNeedsOneSwapCapableSession(t *testing.T) {
	runtime := t.TempDir()
	if _, err := findSession(runtime, ""); err == nil || !strings.Contains(err.Error(), "start a new session") {
		t.Fatalf("no session: %v", err)
	}
	listen := func(dir string) string {
		if err := os.MkdirAll(dir, 0700); err != nil {
			t.Fatal(err)
		}
		path := filepath.Join(dir, controlSocket)
		l, err := net.ListenUnix("unixpacket", &net.UnixAddr{Name: path, Net: "unixpacket"})
		if err != nil {
			t.Fatal(err)
		}
		t.Cleanup(func() { l.Close() })
		return path
	}
	// A session from an older launcher has no control socket.
	if err := os.Mkdir(filepath.Join(runtime, "mothership-old"), 0700); err != nil {
		t.Fatal(err)
	}
	one := listen(filepath.Join(runtime, "mothership-a"))
	if got, err := findSession(runtime, ""); err != nil || got != one {
		t.Fatalf("one session: %q, %v", got, err)
	}
	two := listen(filepath.Join(runtime, "mothership-b"))
	if _, err := findSession(runtime, ""); err == nil || !strings.Contains(err.Error(), filepath.Dir(two)) {
		t.Fatalf("two sessions must be listed and refused: %v", err)
	}
	if got, err := findSession(runtime, filepath.Dir(two)); err != nil || got != two {
		t.Fatalf("explicit session: %q, %v", got, err)
	}
	if _, err := findSession(runtime, filepath.Join(runtime, "mothership-old")); err == nil {
		t.Fatal("a session without replacement must be refused")
	}
	// Inside a session, XDG_RUNTIME_DIR is the session runtime directory.
	if got, err := findSession(filepath.Dir(one), ""); err != nil || got != one {
		t.Fatalf("own session: %q, %v", got, err)
	}
}

func TestCheckCandidateRefusesIncompleteBuilds(t *testing.T) {
	dir := t.TempDir()
	if _, err := checkCandidate(dir); err == nil || !strings.Contains(err.Error(), "not a completed") {
		t.Fatalf("missing marker: %v", err)
	}
	if err := os.WriteFile(filepath.Join(dir, candidateMarker), nil, 0600); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(dir, panelBinary), nil, 0600); err != nil {
		t.Fatal(err)
	}
	if _, err := checkCandidate(dir); err == nil || !strings.Contains(err.Error(), "missing executable") {
		t.Fatalf("non-executable Panel: %v", err)
	}
	if err := os.Chmod(filepath.Join(dir, panelBinary), 0700); err != nil {
		t.Fatal(err)
	}
	if got, err := checkCandidate(dir); err != nil || got != dir {
		t.Fatalf("complete candidate: %q, %v", got, err)
	}
}

func TestSwapOutcomeAndReasons(t *testing.T) {
	var out bytes.Buffer
	if err := swapOutcome(swapReply{Result: "replaced", Build: "/c"}, &out); err != nil || out.String() != "Panel replaced: /c\n" {
		t.Fatalf("replaced: %v %q", err, out.String())
	}
	err := swapOutcome(swapReply{Result: "rolled_back", Reason: "not_ready", Build: "/p"}, &out)
	if err == nil || err.Error() != "rolled_back: not_ready; running Panel: /p" {
		t.Fatalf("rolled back: %v", err)
	}
	if err := swapOutcome(swapReply{Result: "busy", Reason: "x"}, &out); err == nil || err.Error() != "busy: x" {
		t.Fatalf("busy: %v", err)
	}
	if got := exitReason(nil); got != "exited 0" {
		t.Fatal(got)
	}
	cmd := exec.Command("/bin/sh", "-c", "kill -9 $$")
	if err := cmd.Run(); exitReason(err) != "signal killed" {
		t.Fatalf("signal: %q", exitReason(err))
	}
	if exitReason(errors.New("x")) != "exited: x" {
		t.Fatal("plain error")
	}
}

func TestPanelCheckAcceptsEarlierLauncherResponse(t *testing.T) {
	legacy := swapReply{Result: "refused", Reason: "candidate path must be absolute"}
	if err := panelCheckOutcome(legacy); err != nil {
		t.Fatalf("matching legacy launcher response: %v", err)
	}
	mismatch := swapReply{Result: "refused", Reason: "the candidate's Wayland or desktopd contract differs from the running session; start a new session"}
	if err := panelCheckOutcome(mismatch); err == nil || !strings.Contains(err.Error(), "contract differs") {
		t.Fatalf("incompatible launcher response: %v", err)
	}
}
