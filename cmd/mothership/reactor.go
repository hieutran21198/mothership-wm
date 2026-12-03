package main

import (
	"crypto/rand"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"syscall"

	"mothership-wm/internal/reactor"
)

const (
	// reactorScopeEnv carries the caller's runtime and bus values across
	// the re-exec into the scope, so the session sees its original ones.
	reactorScopeEnv = "MOTHERSHIP_REACTOR_SCOPE"
	// reactorEnv set to "off" starts the session without Node reactors.
	reactorEnv = "MOTHERSHIP_REACTOR"
)

var restoredKeys = []string{"XDG_RUNTIME_DIR", "DBUS_SESSION_BUS_ADDRESS"}

// enterReactorScope re-executes the launcher, with the same PID, inside a
// delegated systemd user scope. It returns only when that is not possible;
// the session then starts without Node reactors.
func enterReactorScope(stderr io.Writer) {
	if os.Getenv(reactorEnv) == "off" || os.Getenv(reactorScopeEnv) != "" {
		return
	}
	run, err := exec.LookPath("systemd-run")
	if err != nil {
		return
	}
	// A Mothership session replaces XDG_RUNTIME_DIR with its own directory,
	// so reach the user manager at its standard place.
	manager := filepath.Join("/run/user", strconv.Itoa(os.Getuid()))
	if _, err := os.Stat(filepath.Join(manager, "systemd", "private")); err != nil {
		fmt.Fprintln(stderr, "mothership: Node reactors unavailable: no systemd user manager")
		return
	}
	env, err := scopeEnv(os.Environ(), manager)
	if err != nil {
		return
	}
	scope := []string{"--user", "--scope", "--quiet", "--collect", "-p", "Delegate=yes"}
	// The exec cannot fall back, so prove the user manager accepts a scope first.
	probe := exec.Command(run, append(scope, "--", "true")...)
	probe.Env = env
	if out, err := probe.CombinedOutput(); err != nil {
		fmt.Fprintf(stderr, "mothership: Node reactors unavailable: %s\n", strings.TrimSpace(string(out)))
		return
	}
	self, err := os.Executable()
	if err != nil {
		return
	}
	raw := make([]byte, 4)
	_, _ = rand.Read(raw)
	args := append([]string{run}, scope...)
	args = append(args, "--unit", "mothership-session-"+hex.EncodeToString(raw), "--", self)
	err = syscall.Exec(run, append(args, os.Args[1:]...), env)
	fmt.Fprintln(stderr, "mothership: Node reactors unavailable:", err)
}

func scopeEnv(environ []string, manager string) ([]string, error) {
	saved := make(map[string]*string)
	for _, k := range restoredKeys {
		saved[k] = nil
	}
	out := make([]string, 0, len(environ)+3)
	for _, entry := range environ {
		k, v, _ := strings.Cut(entry, "=")
		if _, ok := saved[k]; ok {
			saved[k] = &v
			continue
		}
		out = append(out, entry)
	}
	state, err := json.Marshal(saved)
	if err != nil {
		return nil, err
	}
	return append(out, "XDG_RUNTIME_DIR="+manager, "DBUS_SESSION_BUS_ADDRESS=unix:path="+filepath.Join(manager, "bus"),
		reactorScopeEnv+"="+string(state)), nil
}

// leaveReactorScope restores the caller's environment after the re-exec and
// reports whether the launcher now runs inside its scope.
func leaveReactorScope() bool {
	state := os.Getenv(reactorScopeEnv)
	os.Unsetenv(reactorScopeEnv)
	os.Unsetenv(reactor.RootEnv) // never inherit an outer session's root
	if state == "" {
		return false
	}
	var saved map[string]*string
	if json.Unmarshal([]byte(state), &saved) != nil {
		return false
	}
	for _, k := range restoredKeys {
		if v := saved[k]; v != nil {
			os.Setenv(k, *v)
		} else {
			os.Unsetenv(k)
		}
	}
	return true
}

// prepareReactor makes the scope the session's reactor root and names it to
// the session parts through the environment.
func prepareReactor(stderr io.Writer) {
	root, enabled, err := reactor.Prepare()
	if err != nil {
		fmt.Fprintln(stderr, "mothership: Node reactors unavailable:", err)
		return
	}
	if len(enabled) < len(reactor.Controllers) {
		fmt.Fprintf(stderr, "mothership: Node reactors without some accounting; enabled %v\n", enabled)
	}
	os.Setenv(reactor.RootEnv, root)
}
