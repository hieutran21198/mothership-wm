package unixapi

import (
	"strings"
	"testing"
)

func TestNodeLayoutPresetsAHiddenNodeOnly(t *testing.T) {
	s := newTestServer(t)
	wm := s.register()
	send(t, wm, "ready_cryo")
	log := &wmLog{}
	autoApply(t, wm, log)
	s.ok("create", `{"domain":"Dev"}`)
	s.ok("create", `{"domain":"Ops"}`)
	s.ok("home", `{}`)
	s.ok("node.layout", `{"domain":"Dev","mode":"flow-vertical"}`)
	log.take()
	s.ok("focus", `{"domain":"Dev"}`)
	lines := log.take()
	if len(lines) == 0 || !strings.HasPrefix(lines[len(lines)-1], "node flow-vertical") {
		t.Fatalf("Dev should open in its preset layout, WM saw %q", lines)
	}
	s.refused("node.layout", `{"domain":"Dev","mode":"stage"}`, "rejected")
	s.refused("node.layout", `{"domain":"Nope","mode":"stage"}`, "unknown_domain")
	s.refused("node.layout", `{"domain":"Ops","mode":"sideways"}`, "invalid_body")
}
