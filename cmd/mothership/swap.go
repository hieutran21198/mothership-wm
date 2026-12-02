package main

// Live Panel replacement. The launcher owns the swap; see
// docs/software-knowledges/flows/replace-panel-live.md.

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"net"
	"os"
	"os/exec"
	"os/signal"
	"path/filepath"
	"strconv"
	"strings"
	"syscall"
	"time"

	"mothership-wm/internal/domainipc"
	"mothership-wm/internal/wayland"
)

const (
	controlSocket             = "mothership-session.sock"
	controlVersion            = 1
	replaceOp                 = "replace-panel"
	panelBinary               = "mothership-command-center"
	candidateMarker           = ".mothership-candidate"
	absoluteCandidateRequired = "candidate path must be absolute"
	// replacementEnv tells a Panel started by a swap to skip the Home intro.
	replacementEnv = "MOTHERSHIP_PANEL_REPLACEMENT"
)

// panelGrace is the probation after a replacement Panel is ready. An exit
// during it rolls back; a later exit ends the session as before.
var panelGrace = 20 * time.Second

type swapRequest struct {
	Version   int    `json:"version"`
	Op        string `json:"op"`
	Contract  string `json:"contract"`
	Candidate string `json:"candidate"`
}

// swapReply.Result is compatible, replaced, rolled_back, panel_unavailable,
// busy, refused or stopped. Build is the build whose Panel runs afterwards.
type swapReply struct {
	Result string `json:"result"`
	Reason string `json:"reason,omitempty"`
	Build  string `json:"build,omitempty"`
}

type swapJob struct {
	candidate string
	reply     chan swapReply
}

// sessionContract hashes the Wayland protocols and the desktopd client
// contract compiled into this build. A candidate Panel must match the
// running WM and desktopd.
func sessionContract() string {
	h := sha256.New()
	for _, sources := range []fs.FS{wayland.Protocols, domainipc.ContractSources} {
		_ = fs.WalkDir(sources, ".", func(path string, d fs.DirEntry, err error) error {
			if err != nil || d.IsDir() {
				return err
			}
			data, err := fs.ReadFile(sources, path)
			if err != nil {
				return err
			}
			fmt.Fprintf(h, "%s %d\n", path, len(data))
			h.Write(data)
			return nil
		})
	}
	return hex.EncodeToString(h.Sum(nil))
}

// checkCandidate accepts a completed candidate with a Panel executable, as
// scripts/mothership-select does, and returns its resolved directory.
func checkCandidate(dir string) (string, error) {
	if dir == "" {
		return "", errors.New("specify CANDIDATE=/absolute/candidate")
	}
	abs, err := filepath.Abs(dir)
	if err == nil {
		abs, err = filepath.EvalSymlinks(abs)
	}
	if err != nil {
		return "", fmt.Errorf("candidate unavailable: %s", dir)
	}
	if info, err := os.Stat(filepath.Join(abs, candidateMarker)); err != nil || !info.Mode().IsRegular() {
		return "", fmt.Errorf("not a completed Mothership candidate: %s", abs)
	}
	if info, err := os.Stat(filepath.Join(abs, panelBinary)); err != nil || !info.Mode().IsRegular() || info.Mode().Perm()&0100 == 0 {
		return "", fmt.Errorf("candidate missing executable: %s", panelBinary)
	}
	return abs, nil
}

func isSocket(path string) bool {
	info, err := os.Lstat(path)
	return err == nil && info.Mode()&os.ModeSocket != 0
}

// findSession returns the control socket of the session to change: an
// explicit session directory, the session this terminal runs in, or the
// only swap-capable session under the host runtime directory.
func findSession(runtime, session string) (string, error) {
	if session != "" {
		path := session
		if info, err := os.Stat(session); err == nil && info.IsDir() {
			path = filepath.Join(session, controlSocket)
		}
		if !isSocket(path) {
			return "", fmt.Errorf("%s has no Panel replacement socket; start a new session from a current build", session)
		}
		return path, nil
	}
	if runtime == "" {
		return "", errors.New("XDG_RUNTIME_DIR is not set; pass SESSION=/session/runtime/dir")
	}
	if own := filepath.Join(runtime, controlSocket); isSocket(own) {
		return own, nil
	}
	matches, _ := filepath.Glob(filepath.Join(runtime, "mothership-*", controlSocket))
	var live []string
	for _, path := range matches {
		if isSocket(path) {
			live = append(live, path)
		}
	}
	switch len(live) {
	case 0:
		return "", errors.New("no running Mothership session supports Panel replacement; start a new session from a current build")
	case 1:
		return live[0], nil
	}
	for i := range live {
		live[i] = filepath.Dir(live[i])
	}
	return "", fmt.Errorf("more than one Mothership session; choose one with SESSION=:\n  %s", strings.Join(live, "\n  "))
}

// replaceLimit bounds a whole swap including a rollback.
func replaceLimit() time.Duration {
	return 2*(stopTimeout+startTimeout) + panelGrace + 10*time.Second
}

func requestReplacement(ctx context.Context, socket, candidate string) (swapReply, error) {
	conn, err := domainipc.Dial(ctx, socket)
	if err != nil {
		return swapReply{}, fmt.Errorf("session control socket unavailable: %w", err)
	}
	defer conn.Close()
	if err := domainipc.WriteJSON(conn, swapRequest{Version: controlVersion, Op: replaceOp,
		Contract: sessionContract(), Candidate: candidate}); err != nil {
		return swapReply{}, fmt.Errorf("could not send the request: %w", err)
	}
	_ = conn.SetReadDeadline(time.Now().Add(replaceLimit()))
	packet, err := domainipc.Read(conn)
	if err != nil {
		return swapReply{}, fmt.Errorf("the session did not answer: %w", err)
	}
	return domainipc.Decode[swapReply]([]byte(packet))
}

// replacePanel checks compatibility or requests the replacement of the Panel.
func replacePanel(args []string, out io.Writer) error {
	if len(args) != 1 {
		return errors.New("usage: mothership replace-panel CANDIDATE_DIR | --check")
	}
	check := args[0] == "--check"
	var candidate string
	if !check {
		var err error
		candidate, err = checkCandidate(args[0])
		if err != nil {
			return err
		}
	}
	socket, err := findSession(os.Getenv("XDG_RUNTIME_DIR"), os.Getenv("MOTHERSHIP_SESSION"))
	if err != nil {
		return err
	}
	reply, err := requestReplacement(context.Background(), socket, candidate)
	if err != nil {
		return err
	}
	if check {
		return panelCheckOutcome(reply)
	}
	return swapOutcome(reply, out)
}

func panelCheckOutcome(reply swapReply) error {
	switch reply.Result {
	case "compatible":
		return nil
	case "refused":
		// Earlier launchers check the contract before rejecting the empty
		// candidate path. That refusal confirms that the contract matched.
		if reply.Reason == absoluteCandidateRequired {
			return nil
		}
		return swapOutcome(reply, io.Discard)
	default:
		return fmt.Errorf("could not check Panel compatibility: unexpected result %q", reply.Result)
	}
}

func swapOutcome(reply swapReply, out io.Writer) error {
	switch reply.Result {
	case "replaced":
		fmt.Fprintf(out, "Panel replaced: %s\n", reply.Build)
		return nil
	case "rolled_back":
		return fmt.Errorf("rolled_back: %s; running Panel: %s", reply.Reason, reply.Build)
	case "":
		return errors.New("the session sent no result")
	}
	if reply.Reason == "" {
		return errors.New(reply.Result)
	}
	return fmt.Errorf("%s: %s", reply.Result, reply.Reason)
}

// serveControl offers Panel replacement on a private socket in the
// session runtime directory. It carries no frames, input or WM state.
func (s *session) serveControl(path string) (func(), error) {
	listener, err := net.ListenUnix("unixpacket", &net.UnixAddr{Name: path, Net: "unixpacket"})
	if err != nil {
		return nil, err
	}
	if err := os.Chmod(path, 0600); err != nil {
		listener.Close()
		return nil, err
	}
	done := make(chan struct{})
	go func() {
		defer close(done)
		for {
			conn, err := listener.AcceptUnix()
			if err != nil {
				return
			}
			go s.answer(conn)
		}
	}()
	return func() {
		_ = listener.Close()
		<-done
	}, nil
}

func (s *session) answer(conn *net.UnixConn) {
	defer conn.Close()
	if !samePeer(conn) {
		return
	}
	_ = conn.SetReadDeadline(time.Now().Add(domainipc.Timeout))
	packet, err := domainipc.Read(conn)
	if err != nil {
		return
	}
	_ = domainipc.WriteJSON(conn, s.admit(packet))
}

func samePeer(conn *net.UnixConn) bool {
	raw, err := conn.SyscallConn()
	if err != nil {
		return false
	}
	var credentials *syscall.Ucred
	err = raw.Control(func(fd uintptr) {
		credentials, _ = syscall.GetsockoptUcred(int(fd), syscall.SOL_SOCKET, syscall.SO_PEERCRED)
	})
	return err == nil && credentials != nil && credentials.Uid == uint32(os.Geteuid())
}

// admit validates one request and hands an accepted swap to the monitor.
// A refused request changes nothing.
func (s *session) admit(packet string) swapReply {
	request, err := domainipc.Decode[swapRequest]([]byte(packet))
	if err != nil || request.Version != controlVersion || request.Op != replaceOp {
		return swapReply{Result: "refused", Reason: "unsupported request; use the candidate's own mothership client"}
	}
	if request.Contract != s.contract {
		return swapReply{Result: "refused", Reason: "the candidate's Wayland or desktopd contract differs from the running session; start a new session"}
	}
	if request.Candidate == "" {
		return swapReply{Result: "compatible"}
	}
	if !filepath.IsAbs(request.Candidate) {
		return swapReply{Result: "refused", Reason: absoluteCandidateRequired}
	}
	candidate, err := checkCandidate(request.Candidate)
	if err != nil {
		return swapReply{Result: "refused", Reason: err.Error()}
	}
	if !s.swapping.CompareAndSwap(false, true) {
		return swapReply{Result: "busy", Reason: "another Panel replacement is in progress"}
	}
	job := swapJob{candidate: candidate, reply: make(chan swapReply, 1)}
	select {
	case s.jobs <- job:
		return <-job.reply
	case <-s.quit:
	case <-s.ctx.Done():
	}
	s.swapping.Store(false)
	return swapReply{Result: "stopped", Reason: "the session is stopping"}
}

// replace swaps the Panel. It runs on the monitor goroutine and reports
// whether the session must end.
func (s *session) replace(candidate string) (swapReply, bool, error) {
	stopped := swapReply{Result: "stopped", Reason: "the session stopped during the swap"}
	previous := s.panelBuild
	if s.panel != nil {
		if end, err := s.release(s.panel); end {
			return stopped, true, err
		}
	}
	reason, end, err := s.tryPanel(candidate, panelGrace)
	if end {
		return stopped, true, err
	}
	if reason == "" {
		fmt.Fprintf(s.out, "MOTHERSHIP_PANEL_BUILD=%s\n", candidate)
		return swapReply{Result: "replaced", Build: candidate}, false, nil
	}
	fmt.Fprintf(s.err, "mothership: candidate Panel %s: %s\n", candidate, reason)
	if s.panel != nil {
		if end, err := s.release(s.panel); end {
			return stopped, true, err
		}
	}
	if previous != "" {
		again, end, err := s.tryPanel(previous, 0)
		if end {
			return stopped, true, err
		}
		if again == "" {
			fmt.Fprintf(s.out, "MOTHERSHIP_PANEL_BUILD=%s\n", previous)
			return swapReply{Result: "rolled_back", Reason: reason, Build: previous}, false, nil
		}
		reason += "; previous Panel " + again
		if s.panel != nil {
			if end, err := s.release(s.panel); end {
				return stopped, true, err
			}
		}
	}
	// Keep the WM, desktopd and apps; another swap can bring a Panel back.
	s.panel, s.panelBuild = nil, ""
	fmt.Fprintf(s.err, "mothership: panel_unavailable: %s\n", reason)
	return swapReply{Result: "panel_unavailable", Reason: reason}, false, nil
}

// tryPanel starts a Panel from build, authenticates it with the WM and
// waits for readiness and the grace period. It returns "" on success or
// the failure reason.
func (s *session) tryPanel(build string, grace time.Duration) (string, bool, error) {
	env := append(append([]string(nil), s.env...), replacementEnv+"=1")
	c, err := s.startPanel(build, env)
	if err != nil {
		fmt.Fprintln(s.err, "mothership:", err)
		return "not_started", false, nil
	}
	if _, err := fmt.Fprintln(s.tellWM, c.process.Pid); err != nil {
		fmt.Fprintln(s.err, "mothership: Panel identity:", err)
		return "identity", false, nil
	}
	var exit notice
	exited := func(n notice) bool {
		if n.exit && n.from == c {
			exit = n
			return true
		}
		return false
	}
	timedOut, end, err := s.watch(startTimeout, func(n notice) bool {
		return exited(n) || n.part == "WM" && n.line == "SHELL_READY"
	})
	switch {
	case end:
		return "", true, err
	case timedOut:
		return "not_ready", false, nil
	case exit.exit:
		return exitReason(exit.err), false, nil
	}
	if grace > 0 {
		timedOut, end, err = s.watch(grace, exited)
		if end {
			return "", true, err
		}
		if !timedOut {
			return exitReason(exit.err), false, nil
		}
	}
	return "", false, nil
}

// release sends the handoff stop: the Panel gives up its surfaces and
// names and exits without stopping the apps it launched.
func (s *session) release(c *child) (bool, error) {
	select {
	case <-c.done:
		return false, nil
	default:
	}
	_ = c.process.Signal(syscall.SIGUSR1)
	timedOut, end, err := s.watch(stopTimeout, func(n notice) bool { return n.exit && n.from == c })
	if end {
		return true, err
	}
	if timedOut {
		fmt.Fprintln(s.err, "mothership: the replaced Panel did not stop in time; killed it")
		_ = c.process.Kill()
		<-c.done
	}
	return false, nil
}

// watch handles notices until until returns true or limit passes. WM and
// desktopd notices end the session as in monitor.
func (s *session) watch(limit time.Duration, until func(notice) bool) (timedOut, end bool, err error) {
	timer := time.NewTimer(limit)
	defer timer.Stop()
	for {
		select {
		case <-s.ctx.Done():
			return false, true, nil
		case <-timer.C:
			return true, false, nil
		case n := <-s.notices:
			if end, err := sessionNotice(n); end {
				return false, true, err
			}
			if until(n) {
				return false, false, nil
			}
		}
	}
}

func exitReason(err error) string {
	var exit *exec.ExitError
	if errors.As(err, &exit) {
		if status, ok := exit.Sys().(syscall.WaitStatus); ok && status.Signaled() {
			return "signal " + status.Signal().String()
		}
		return "exited " + strconv.Itoa(exit.ExitCode())
	}
	if err != nil {
		return "exited: " + err.Error()
	}
	return "exited 0"
}

func becomeSubreaper() error {
	const prSetChildSubreaper = 36
	if _, _, errno := syscall.RawSyscall(syscall.SYS_PRCTL, prSetChildSubreaper, 1, 0); errno != 0 {
		return errno
	}
	return nil
}

// adopted lists the launcher's children in a Panel process group that the
// launcher did not start: apps a Panel launched, after that Panel exits.
// The launcher never waits for other children, so exec.Cmd keeps its own.
func adopted(proc string, self int, groups map[int]bool) (live, zombies []int) {
	entries, err := os.ReadDir(proc)
	if err != nil {
		return nil, nil
	}
	for _, entry := range entries {
		pid, err := strconv.Atoi(entry.Name())
		if err != nil || groups[pid] {
			continue
		}
		data, err := os.ReadFile(filepath.Join(proc, entry.Name(), "stat"))
		if err != nil {
			continue
		}
		// pid (comm) state ppid pgrp ...; comm may contain spaces.
		end := strings.LastIndexByte(string(data), ')')
		if end < 0 {
			continue
		}
		fields := strings.Fields(string(data[end+1:]))
		if len(fields) < 3 {
			continue
		}
		ppid, err1 := strconv.Atoi(fields[1])
		pgrp, err2 := strconv.Atoi(fields[2])
		if err1 != nil || err2 != nil || ppid != self || !groups[pgrp] {
			continue
		}
		if fields[0] == "Z" {
			zombies = append(zombies, pid)
		} else {
			live = append(live, pid)
		}
	}
	return live, zombies
}

func (s *session) adoptedNow() (live, zombies []int) {
	s.groups.Lock()
	groups := make(map[int]bool, len(s.panelPGIDs))
	for pgid := range s.panelPGIDs {
		groups[pgid] = true
	}
	s.groups.Unlock()
	return adopted("/proc", os.Getpid(), groups)
}

func (s *session) reap() []int {
	live, zombies := s.adoptedNow()
	for _, pid := range zombies {
		var status syscall.WaitStatus
		_, _ = syscall.Wait4(pid, &status, syscall.WNOHANG, nil)
	}
	return live
}

func (s *session) reapAdopted() {
	exits := make(chan os.Signal, 1)
	signal.Notify(exits, syscall.SIGCHLD)
	defer signal.Stop(exits)
	for {
		select {
		case <-exits:
			s.reap()
		case <-s.quit:
			return
		}
	}
}

// stopAdopted stops the apps the launcher adopted from Panels, after the
// current Panel and before the WM, as the Panel did for its own apps.
func (s *session) stopAdopted() {
	live := s.reap()
	if len(live) == 0 {
		return
	}
	for _, pid := range live {
		_ = syscall.Kill(pid, syscall.SIGTERM)
	}
	deadline := time.Now().Add(stopTimeout)
	for len(live) > 0 && time.Now().Before(deadline) {
		time.Sleep(20 * time.Millisecond)
		live = s.reap()
	}
	for _, pid := range live {
		_ = syscall.Kill(pid, syscall.SIGKILL)
	}
	for i := 0; len(live) > 0 && i < 50; i++ {
		time.Sleep(20 * time.Millisecond)
		live = s.reap()
	}
}
