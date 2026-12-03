package main

import (
	"os"
	"slices"
	"strings"
	"testing"

	"mothership-wm/internal/reactor"
)

func TestReactorScopeRestoresCallerEnvironment(t *testing.T) {
	env, err := scopeEnv([]string{"HOME=/h", "XDG_RUNTIME_DIR=/run/user/1000/mothership-1"}, "/run/user/1000")
	if err != nil {
		t.Fatal(err)
	}
	if !slices.Contains(env, "XDG_RUNTIME_DIR=/run/user/1000") ||
		!slices.Contains(env, "DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus") || !slices.Contains(env, "HOME=/h") {
		t.Fatalf("scope environment = %v", env)
	}
	var state string
	for _, e := range env {
		if v, ok := strings.CutPrefix(e, reactorScopeEnv+"="); ok {
			state = v
		}
	}
	t.Setenv("XDG_RUNTIME_DIR", "/run/user/1000")
	t.Setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/run/user/1000/bus")
	t.Setenv(reactorScopeEnv, state)
	t.Setenv(reactor.RootEnv, "/outer/root")
	if !leaveReactorScope() {
		t.Fatal("not recognised as inside the scope")
	}
	if got := os.Getenv("XDG_RUNTIME_DIR"); got != "/run/user/1000/mothership-1" {
		t.Errorf("XDG_RUNTIME_DIR = %q", got)
	}
	if _, set := os.LookupEnv("DBUS_SESSION_BUS_ADDRESS"); set {
		t.Error("an unset bus address must stay unset")
	}
	for _, k := range []string{reactorScopeEnv, reactor.RootEnv} {
		if _, set := os.LookupEnv(k); set {
			t.Errorf("%s still set", k)
		}
	}
}

func TestOutsideScopeDropsInheritedRoot(t *testing.T) {
	t.Setenv(reactor.RootEnv, "/outer/root")
	os.Unsetenv(reactorScopeEnv)
	if leaveReactorScope() {
		t.Fatal("inside scope without state")
	}
	if _, set := os.LookupEnv(reactor.RootEnv); set {
		t.Fatal("an outer session's reactor root leaked into this one")
	}
}
