// Command mothership supervises the shell, window manager and desktopd
// in a nested instance or a login session that already owns its seat.
package main

import (
	"bufio"
	"context"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"os/signal"
	"path/filepath"
	"slices"
	"strings"
	"sync"
	"sync/atomic"
	"syscall"
	"time"

	"mothership-wm/internal/appbus"
	"mothership-wm/internal/domainipc"
	"mothership-wm/internal/reactor"
	"mothership-wm/internal/transmit"
)

const screenshotPanelFD = "MOTHERSHIP_SCREENSHOT_PANEL_FD"

// Variables so launcher tests can shorten them.
var (
	startTimeout = 10 * time.Second
	stopTimeout  = 3 * time.Second
)

type notice struct {
	part string
	line string
	exit bool
	err  error
	from *child
}

type child struct {
	process *os.Process
	done    chan struct{}
}

type session struct {
	ctx      context.Context
	bin      string
	env      []string
	notices  chan notice
	children []*child
	err      io.Writer
	out      io.Writer

	// The Panel is supervised apart from the WM and desktopd so it can be
	// replaced. panel is nil while no Panel is available after a failed swap.
	panel      *child
	panelBuild string
	socket     string
	tellWM     *os.File
	contract   string
	jobs       chan swapJob
	quit       chan struct{}
	swapping   atomic.Bool
	groups     sync.Mutex
	panelPGIDs map[int]bool
}

func main() {
	if len(os.Args) >= 2 && os.Args[1] == "replace-panel" {
		if err := replacePanel(os.Args[2:], os.Stdout); err != nil {
			fmt.Fprintln(os.Stderr, "mothership:", err)
			os.Exit(1)
		}
		return
	}
	if len(os.Args) >= 2 && os.Args[1] == "transmit-pick" {
		os.Exit(transmitPick(os.Args[2:], os.Stdin, os.Stdout, os.Stderr))
	}
	if len(os.Args) >= 2 && (os.Args[1] == "mcp" || os.Args[1] == "agent") {
		os.Exit(agentCommand(os.Args[1:], os.Stdin, os.Stdout, os.Stderr))
	}
	native := len(os.Args) == 2 && os.Args[1] == "--native"
	if len(os.Args) != 1 && !native {
		fmt.Fprintln(os.Stderr, "usage: mothership [--native] | replace-panel (CANDIDATE_DIR | --check) | mcp | agent COMMAND")
		os.Exit(2)
	}
	if leaveReactorScope() {
		prepareReactor(os.Stderr)
	} else {
		enterReactorScope(os.Stderr)
	}
	binary, err := os.Executable()
	if err == nil {
		ctx, cancel := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
		err = runMode(ctx, filepath.Dir(binary), os.Environ(), os.Stdout, os.Stderr, native)
		cancel()
	}
	if err != nil {
		fmt.Fprintln(os.Stderr, "mothership:", err)
		os.Exit(1)
	}
}

func run(ctx context.Context, bin string, original []string, out, stderr io.Writer) error {
	return runMode(ctx, bin, original, out, stderr, false)
}

func runMode(ctx context.Context, bin string, original []string, out, stderr io.Writer, native bool) error {
	initial := make(map[string]string)
	for _, entry := range original {
		k, v, found := strings.Cut(entry, "=")
		if found {
			initial[k] = v
		}
	}
	runtime := initial["XDG_RUNTIME_DIR"]
	if _, err := domainipc.Path(runtime); err != nil {
		return fmt.Errorf("parent Wayland: %w", err)
	}
	if native && initial["MOTHERSHIP_NATIVE_TEST_HEADLESS"] != "1" &&
		(initial["WAYLAND_DISPLAY"] != "" || initial["WAYLAND_SOCKET"] != "" || initial["DISPLAY"] != "") {
		return errors.New("native mode must start from a local login or TTY, not an existing graphical terminal")
	}
	var parent string
	if !native {
		var err error
		parent, err = parentPath(runtime, initial["WAYLAND_DISPLAY"])
		if err != nil {
			return err
		}
	}
	owned, err := os.MkdirTemp(runtime, "mothership-")
	if err != nil {
		return fmt.Errorf("session runtime: %w", err)
	}
	defer os.RemoveAll(owned)

	env := make([]string, 0, len(original)+2)
	for _, entry := range original {
		k, _, _ := strings.Cut(entry, "=")
		switch k {
		case "XDG_RUNTIME_DIR", "WAYLAND_DISPLAY", "WAYLAND_SOCKET", "DISPLAY", "MOTHERSHIP_NATIVE_SESSION",
			screenshotPanelFD, replacementEnv, appbus.AddressEnv,
			domainipc.CoordinatorPreviewEnv, domainipc.CoordinatorProvidersEnv:
			continue
		}
		env = append(env, entry)
	}
	env = append(env, "XDG_RUNTIME_DIR="+owned)
	chatEnv, releaseChat, err := prepareHomeChat(bin, initial)
	if err != nil {
		fmt.Fprintln(stderr, "mothership: Home Chat:", err)
	} else {
		if releaseChat != nil {
			defer releaseChat()
		}
		env = append(env, chatEnv...)
	}
	if native {
		env = append(env, "MOTHERSHIP_NATIVE_SESSION=1")
		if initial["PIPEWIRE_RUNTIME_DIR"] == "" {
			env = append(env, "PIPEWIRE_RUNTIME_DIR="+runtime)
		}
		if initial["PULSE_SERVER"] == "" && initial["PULSE_RUNTIME_PATH"] == "" {
			env = append(env, "PULSE_RUNTIME_PATH="+filepath.Join(runtime, "pulse"))
		}
	} else {
		env = append(env, "WAYLAND_DISPLAY="+parent)
	}
	userBus := appbus.UserBusAddress(runtime, initial)
	var keyringReady bool
	address, stopBus, err := appbus.Start(ctx, owned, initial)
	if err != nil {
		fmt.Fprintln(stderr, "mothership:", err)
	} else {
		defer stopBus()
		env = append(env, appbus.AddressEnv+"="+address)
		relay := filepath.Join(bin, appbus.SecretServiceBinary)
		if fileExists(relay) {
			stopSecrets, err := appbus.StartSecretService(ctx, relay, address, userBus, stderr)
			if err != nil {
				fmt.Fprintln(stderr, "mothership: desktop keyring unavailable:", err)
			} else {
				keyringReady = true
				defer stopSecrets()
			}
		}
	}
	s := &session{ctx: ctx, bin: bin, env: env, notices: make(chan notice, 32), err: stderr, out: out,
		contract: sessionContract(), jobs: make(chan swapJob), quit: make(chan struct{}), panelPGIDs: make(map[int]bool)}
	// Apps a replaced Panel launched become children of the launcher, so
	// they keep running and still stop with the session.
	adopt := becomeSubreaper() == nil
	if adopt {
		go s.reapAdopted()
	}
	defer close(s.quit)
	defer s.stop()

	if _, err := s.start("desktopd", filepath.Join(bin, "mothership-desktopd"), s.env, nil, "serve"); err != nil {
		return err
	}
	if _, err := s.wait("desktopd", "DESKTOPD_READY"); err != nil {
		return startupError(ctx, err)
	}
	args := []string{"--desktopd", "--parent", parent}
	if native {
		args = []string{"--desktopd", "--native"}
	}
	// The WM matches this PID with the Panel's Wayland connection before
	// privileged Panel requests. It stays open for a replacement Panel.
	panelIdentity, tellWM, err := os.Pipe()
	if err != nil {
		return fmt.Errorf("screenshot Panel identity: %w", err)
	}
	defer tellWM.Close()
	s.tellWM = tellWM
	_, err = s.start("WM", filepath.Join(bin, "mothership-wm"), s.env, panelIdentity, args...)
	panelIdentity.Close()
	if err != nil {
		return startupError(ctx, err)
	}
	line, err := s.wait("WM", "WAYLAND_DISPLAY=")
	if err != nil {
		return startupError(ctx, err)
	}
	socket := strings.TrimPrefix(line, "WAYLAND_DISPLAY=")
	if filepath.Base(socket) != socket || !strings.HasPrefix(socket, "wayland-") {
		return errors.New("WM startup: invalid child socket")
	}
	if address != "" {
		if native && keyringReady && initial["MOTHERSHIP_NATIVE_TEST_HEADLESS"] != "1" {
			restore, err := appbus.NativePromptEnvironment(runtime, filepath.Join(owned, socket), userBus)
			if err != nil {
				fmt.Fprintln(stderr, "mothership: desktop keyring prompt display:", err)
			} else {
				defer restore()
			}
		}
		// Transmit: the ScreenCast backend asks the Panel's picker through
		// this command; the WM offers capture globals to that backend only.
		chooser := appbus.ShellQuote(filepath.Join(bin, "mothership")) + " transmit-pick " +
			appbus.ShellQuote(filepath.Join(owned, transmit.Socket))
		announce := func(pid int) error {
			_, err := fmt.Fprintf(tellWM, "c%d\n", pid)
			return err
		}
		// A build carries its ScreenCast backend when the login environment lacks one.
		if initial[appbus.XDPWEnv] == "" {
			if bundled := filepath.Join(bin, "xdg-desktop-portal-wlr"); fileExists(bundled) {
				initial[appbus.XDPWEnv] = bundled
			}
		}
		stopPortal, castPID, err := appbus.StartPortals(ctx, owned, filepath.Join(owned, socket), address, initial, chooser, announce, stderr)
		if err != nil {
			fmt.Fprintln(stderr, "mothership: GTK portal:", err)
		} else {
			defer stopPortal()
		}
		if castPID > 0 {
			s.env = append(s.env, fmt.Sprintf("%s=%d", transmit.BackendEnv, castPID))
		} else {
			// Withdraw an announcement whose backend did not come up.
			_, _ = fmt.Fprintln(tellWM, "c0")
		}
	}
	if appbus.FcitxRequested(initial) {
		if stopFcitx, err := s.startFcitx(owned, filepath.Join(owned, socket), address, initial, !native); err != nil {
			fmt.Fprintln(stderr, "mothership: Fcitx 5 unavailable; typing continues without it:", err)
		} else {
			defer stopFcitx()
		}
	}

	s.socket = socket
	panel, err := s.startPanel(bin, s.env)
	if err != nil {
		return startupError(ctx, err)
	}
	if _, err := fmt.Fprintln(tellWM, panel.process.Pid); err != nil {
		return startupError(ctx, fmt.Errorf("screenshot Panel identity: %w", err))
	}
	if _, err := s.wait("Shell", "SHELL_READY"); err != nil {
		return startupError(ctx, err)
	}
	// Only a launcher that can adopt the Panel's apps offers replacement.
	if adopt {
		stopControl, err := s.serveControl(filepath.Join(owned, controlSocket))
		if err != nil {
			fmt.Fprintln(stderr, "mothership: Panel replacement unavailable:", err)
		} else {
			defer stopControl()
		}
	}
	fmt.Fprintln(out, "Mothership Shell ready in Home")
	fmt.Fprintf(out, "MOTHERSHIP_BUILD=%s\n", bin)
	fmt.Fprintf(out, "MOTHERSHIP_WAYLAND=%s\n", filepath.Join(owned, socket))
	return s.monitor()
}

// startFcitx runs the session's Fcitx 5 and names it to the WM, which then
// offers it the input-method and virtual-keyboard globals. An exit before
// the session ends is reported and withdraws that authorization.
func (s *session) startFcitx(runtime, display, address string, env map[string]string, nested bool) (func(), error) {
	pid, stop, done, err := appbus.StartFcitx(runtime, display, address, env, nested, s.err)
	if err != nil {
		return nil, err
	}
	if _, err := fmt.Fprintf(s.tellWM, "i%d\n", pid); err != nil {
		stop()
		return nil, fmt.Errorf("WM authorization: %w", err)
	}
	var stopping atomic.Bool
	go func() {
		err := <-done
		if stopping.Load() {
			return
		}
		_, _ = fmt.Fprintln(s.tellWM, "i0")
		if err == nil {
			err = errors.New("exited")
		}
		fmt.Fprintln(s.err, "mothership: Fcitx 5 stopped; typing continues without it:", err)
	}()
	return func() { stopping.Store(true); stop() }, nil
}

func parentPath(runtime, display string) (string, error) {
	if display == "" {
		return "", errors.New("parent Wayland: run from a Wayland terminal with WAYLAND_DISPLAY set")
	}
	if !filepath.IsAbs(display) {
		if filepath.Base(display) != display || display == "." || display == ".." {
			return "", errors.New("parent Wayland: invalid display")
		}
		display = filepath.Join(runtime, display)
	}
	info, err := os.Stat(display)
	if err != nil || info.Mode()&os.ModeSocket == 0 {
		return "", fmt.Errorf("parent Wayland: display socket unavailable: %s", display)
	}
	return display, nil
}

func startupError(ctx context.Context, err error) error {
	if ctx.Err() != nil {
		return nil
	}
	return err
}

func (s *session) start(part, path string, env []string, panelIdentity *os.File, args ...string) (*child, error) {
	cmd := exec.Command(path, args...)
	cmd.Env, cmd.Stderr = env, s.err
	if panelIdentity != nil {
		cmd.ExtraFiles = []*os.File{panelIdentity}
		cmd.Env = append(cmd.Env, screenshotPanelFD+"=3")
	}
	cmd.SysProcAttr = &syscall.SysProcAttr{Setpgid: true}
	// The child's stdout is a plain pipe so its exit is seen even when an
	// app it launched still holds that pipe open.
	stdout, w, err := os.Pipe()
	if err != nil {
		return nil, fmt.Errorf("%s startup: %w", part, err)
	}
	cmd.Stdout = w
	err = cmd.Start()
	w.Close()
	if err != nil {
		stdout.Close()
		return nil, fmt.Errorf("%s startup: %w", part, err)
	}
	c := &child{process: cmd.Process, done: make(chan struct{})}
	if part != "Shell" {
		s.children = append(s.children, c)
	}
	read := make(chan struct{})
	go func() {
		defer close(read)
		defer stdout.Close()
		readControlLines(stdout, func(line string) {
			switch {
			case line == "DESKTOPD_READY", line == "SHELL_READY",
				line == "WM_STOPPING", strings.HasPrefix(line, "WAYLAND_DISPLAY="):
				s.tell(notice{part: part, line: line, from: c})
			}
		})
	}()
	go func() {
		err := cmd.Wait()
		// Report the child's last lines before its exit.
		select {
		case <-read:
		case <-time.After(100 * time.Millisecond):
		}
		close(c.done)
		s.tell(notice{part: part, exit: true, err: err, from: c})
	}()
	return c, nil
}

// Ignore oversized output while continuing to drain the pipe. Child programs
// may inherit it, and closing the reader would break their stdout writes.
func readControlLines(r io.Reader, accept func(string)) {
	reader := bufio.NewReader(r)
	var line []byte
	oversized := false
	for {
		fragment, err := reader.ReadSlice('\n')
		if !oversized {
			if len(line)+len(fragment) > 64*1024 {
				line = nil
				oversized = true
			} else {
				line = append(line, fragment...)
			}
		}
		if err == bufio.ErrBufferFull {
			continue
		}
		if !oversized && len(line) > 0 {
			accept(strings.TrimSuffix(strings.TrimSuffix(string(line), "\n"), "\r"))
		}
		line, oversized = nil, false
		if err != nil {
			return
		}
	}
}

// startPanel starts a Panel from build in its own process group and makes
// it the current Panel. Its group identifies the apps it launches.
func (s *session) startPanel(build string, env []string) (*child, error) {
	c, err := s.start("Shell", filepath.Join(build, panelBinary), env, nil, "--nested", s.socket)
	if err != nil {
		return nil, err
	}
	s.groups.Lock()
	s.panelPGIDs[c.process.Pid] = true
	s.groups.Unlock()
	s.panel, s.panelBuild = c, build
	return c, nil
}

func (s *session) tell(n notice) {
	select {
	case s.notices <- n:
	case <-s.ctx.Done():
	}
}

func (s *session) wait(part, prefix string) (string, error) {
	timer := time.NewTimer(startTimeout)
	defer timer.Stop()
	for {
		select {
		case <-s.ctx.Done():
			return "", s.ctx.Err()
		case <-timer.C:
			return "", fmt.Errorf("%s startup: readiness timed out", part)
		case n := <-s.notices:
			if n.exit {
				return "", exitError(n, "before readiness")
			}
			source := part
			if prefix == "SHELL_READY" {
				source = "WM" // WM acknowledges the shell buffer mapped.
			}
			if n.part == source && strings.HasPrefix(n.line, prefix) {
				return n.line, nil
			}
		}
	}
}

func (s *session) monitor() error {
	for {
		select {
		case <-s.ctx.Done():
			return nil
		case job := <-s.jobs:
			reply, end, err := s.replace(job.candidate)
			job.reply <- reply
			s.swapping.Store(false)
			if end {
				return err
			}
		case n := <-s.notices:
			if end, err := sessionNotice(n); end {
				return err
			}
			// A replaced Panel's exit is expected; the current one ends the session.
			if n.exit && s.panel != nil && n.from == s.panel {
				return exitError(n, "while running")
			}
		}
	}
}

// sessionNotice reports whether a WM or desktopd notice ends the session.
func sessionNotice(n notice) (bool, error) {
	if n.part == "WM" && (n.line == "WM_STOPPING" || n.exit && n.err == nil) {
		return true, nil
	}
	if n.exit && n.part != "Shell" {
		return true, exitError(n, "while running")
	}
	return false, nil
}

func exitError(n notice, phase string) error {
	if n.err == nil {
		return fmt.Errorf("%s exited %s", n.part, phase)
	}
	return fmt.Errorf("%s exited %s: %w", n.part, phase, n.err)
}

func (s *session) stop() {
	// A frozen app handles no signal but SIGKILL; thaw the session first.
	_ = reactor.ThawAll(os.Getenv(reactor.RootEnv))
	if s.panel != nil {
		terminate(s.panel)
	}
	s.stopAdopted()
	for _, c := range slices.Backward(s.children) {
		terminate(c)
	}
}

func terminate(c *child) {
	select {
	case <-c.done:
		return
	default:
	}
	_ = c.process.Signal(syscall.SIGTERM)
	timer := time.NewTimer(stopTimeout)
	select {
	case <-c.done:
		timer.Stop()
	case <-timer.C:
		_ = c.process.Kill()
		<-c.done
	}
}
