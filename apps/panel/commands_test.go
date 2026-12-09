package main

import (
	"errors"
	"regexp"
	"strings"
	"testing"
)

func TestCommandRegistry(t *testing.T) {
	path := regexp.MustCompile(`^[a-z][a-z0-9-]*( [a-z][a-z0-9-]*)*$`)
	seen := map[string]bool{}
	for _, spec := range commandRegistry {
		if seen[spec.Name] || !path.MatchString(spec.Name) || spec.Description == "" ||
			strings.ContainsAny(spec.Description+spec.Arguments+spec.Confirmation, "\t\r\n") {
			t.Errorf("invalid or duplicate catalog record: %+v", spec)
		}
		seen[spec.Name] = true
		params := spec.ArgumentList()
		if len(params) > 2 {
			t.Errorf("native Slash cannot pass %v", params)
		}
		if len(params) == 2 && strings.HasSuffix(params[0], "?") && !strings.HasSuffix(params[1], "?") {
			t.Errorf("optional argument must follow required arguments in %s", spec.Name)
		}
		switch spec.Scope {
		case globalCommand, homeScope, nodeCommand, contextCommand:
		default:
			t.Errorf("%s has no scope", spec.Name)
		}
	}
	for _, name := range []string{"apps", "nodes", "nodes connect", "nodes new", "nodes rename",
		"nodes delete", "nodes force-delete", "nodes launch", "windows", "missions", "systems",
		"systems sound", "systems bluetooth", "systems scan", "systems mute", "systems network", "systems power", "muster",
		"systems wifi scan", "notices", "settings", "settings display", "settings shortcuts", "settings rules",
		"screenshot", "calendar", "telemetry", "help"} {
		if !seen[name] {
			t.Errorf("missing existing Slash command %q", name)
		}
	}
}

func TestExecuteCommand(t *testing.T) {
	home := commandContext{Screenshot: true}
	node := commandContext{InNode: true, Node: "Dev", Session: "wm-1", Screenshot: true, WindowActions: true}
	for _, tc := range []struct {
		label, name string
		args        []string
		ctx         commandContext
		handler     string
		failure     string
	}{
		{label: "shorthand number", name: "nodes", args: []string{"2"}, ctx: node, handler: "nodes connect"},
		{label: "shorthand name", name: "nodes", args: []string{"Review"}, ctx: home, handler: "nodes connect"},
		{label: "number 1 is Home", name: "nodes", args: []string{"1"}, ctx: home, handler: "nodes connect"},
		{label: "connect from a Node", name: "nodes connect", args: []string{"Review"}, ctx: node, handler: "nodes connect"},
		{label: "connect needs a valid name", name: "nodes connect", args: []string{"Dev+Ops"}, ctx: home, failure: "name or a number"},
		{label: "home from Node", name: "home", ctx: node, handler: "home"},
		{label: "home only", name: "nodes rename", args: []string{"Dev", "Review"}, ctx: node, failure: "unavailable"},
		{label: "Node only", name: "layout", args: []string{"flow"}, ctx: home, failure: "unavailable"},
		{label: "Default Node layout", name: "layout", args: []string{"flow"}, ctx: commandContext{InNode: true}, handler: "layout"},
		{label: "invalid layout", name: "layout", args: []string{"grid"}, ctx: node, failure: "Choose"},
		{label: "next window is a windows verb", name: "windows next", ctx: node, handler: "windows next"},
		{label: "varied contextual mute", name: "nodes silent", args: []string{"audio"}, ctx: node, handler: "nodes silent"},
		{label: "implicit contextual mute", name: "nodes silent", ctx: node, handler: "nodes silent"},
		{label: "mute a named Node from Home", name: "nodes silent", args: []string{"notices", "Dev"}, ctx: home, handler: "nodes silent"},
		{label: "launch defaults to this Node", name: "nodes launch", ctx: node, handler: "nodes launch"},
		{label: "launch a named Node from Home", name: "nodes launch", args: []string{"Dev"}, ctx: home, handler: "nodes launch"},
		{label: "no loadout in the Default Node", name: "nodes launch", ctx: commandContext{InNode: true}, failure: "unavailable"},
		{label: "retired names are gone", name: "nodes number", args: []string{"2"}, ctx: home, failure: "Unknown"},
		{label: "percent bounds", name: "systems volume", args: []string{"101"}, ctx: home, failure: "percentage"},
		{label: "screenshot capability", name: "screenshot window", ctx: commandContext{}, failure: "unavailable"},
		{label: "screenshot from Node", name: "screenshot display", ctx: node, handler: "screenshot display"},
		{label: "native host lock unavailable", name: "lock", ctx: commandContext{NativeSession: true}, failure: "unavailable"},
		{label: "old WM action unavailable", name: "windows close", ctx: commandContext{InNode: true, Node: "Dev"}, failure: "unavailable"},
		{label: "focused window", name: "windows close", ctx: node, handler: "windows close"},
		{label: "exact window ID", name: "windows move", args: []string{"Review", "9876543210"}, ctx: node, handler: "windows move"},
		{label: "invalid window ID", name: "windows", args: []string{"0"}, ctx: node, failure: "live window"},
		{label: "missing window ID", name: "windows move", args: []string{"Review"}, ctx: node, failure: "Use /windows move"},
		{label: "installed app ID", name: "apps", args: []string{"com.example.App.desktop"}, ctx: node, handler: "apps"},
		{label: "no arbitrary path", name: "apps", args: []string{"../entry.desktop"}, ctx: node, failure: "desktop entry"},
		{label: "Node name rules", name: "nodes new", args: []string{"Dev+Ops"}, ctx: home, failure: "letters"},
		{label: "confirm destructive command", name: "nodes force-delete", args: []string{"Dev"}, ctx: home, failure: "Confirm"},
		{label: "confirmed delete", name: "nodes delete", args: []string{"Dev"}, ctx: commandContext{Confirmed: true}, handler: "nodes delete"},
		{label: "lifecycle stays private", name: "replace-panel", ctx: home, failure: "Unknown"},
	} {
		t.Run(tc.label, func(t *testing.T) {
			var ran bool
			var result error
			var callbacks int
			executeCommand(tc.name, tc.args, tc.ctx, func(name string, args []string, ctx commandContext, done func(error)) {
				ran = true
				if name != tc.handler || ctx != tc.ctx || strings.Join(args, " ") != strings.Join(tc.args, " ") {
					t.Errorf("unexpected dispatch %q %v %+v", name, args, ctx)
				}
				done(nil)
			}, func(err error) {
				result = err
				callbacks++
			})
			if callbacks != 1 || ran != (tc.failure == "") {
				t.Fatalf("dispatched=%v callbacks=%d error=%v", ran, callbacks, result)
			}
			if tc.failure == "" && result != nil || tc.failure != "" && (result == nil || !strings.Contains(result.Error(), tc.failure)) {
				t.Fatalf("result error %v, want %q", result, tc.failure)
			}
		})
	}
}

func TestCommandCompletionWaitsForOwner(t *testing.T) {
	var reply func(error)
	var finished bool
	stale := errors.New("Window closed.")
	executeCommand("windows", []string{"42"}, commandContext{}, func(_ string, _ []string, _ commandContext, done func(error)) {
		reply = done
	}, func(err error) {
		finished = true
		if !errors.Is(err, stale) {
			t.Errorf("reply = %v, want %v", err, stale)
		}
	})
	if finished || reply == nil {
		t.Fatal("execution did not wait for the operation's result")
	}
	reply(stale)
	if !finished {
		t.Fatal("owner reply did not complete the command")
	}
}
