//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "native.h"
*/
import "C"

import (
	"context"
	"errors"
	"fmt"
	"slices"
	"strings"
	"time"

	"mothership-wm/internal/domainipc"
)

// agentSnapshot copies the agents and their open requests. It is empty
// while the Panel is offline, so nothing stale is shown or answered.
func agentSnapshot(c *controller) domainipc.Snapshot {
	if c == nil {
		return domainipc.Snapshot{}
	}
	c.mu.Lock()
	defer c.mu.Unlock()
	if !c.online {
		return domainipc.Snapshot{}
	}
	return domainipc.Snapshot{Session: c.state.Session, Agents: slices.Clone(c.state.Agents), Requests: slices.Clone(c.state.Requests)}
}

// panelAgentsChanged runs on the controller goroutine after an agent or
// request event, a fresh snapshot, or going offline. Agent presence uses
// the surfaces the shell already has: a Node-scoped notification for what
// the human should know, and the Node's attention mark while an agent waits.
func panelAgentsChanged(before, after domainipc.Snapshot, e domainipc.Event) {
	notices := agentNotices(before, after, e)
	onGTK(func() {
		syncNodeAttention()
		syncWindowStatus()
		if e.Event == "" || e.Event == domainipc.RequestUpdatedEvent {
			syncNotificationApprovals(e)
		}
		for _, n := range notices {
			if n.approval != nil {
				continue // Approval notices follow the live request projection.
			}
			deliverNotification(notification{Source: n.source, App: n.app, Title: n.title, Body: n.body},
				notificationSnapshot(), n.request)
		}
	})
}

//export panelSlashAgentRows
func panelSlashAgentRows(command *C.char) *C.char {
	var b strings.Builder
	for _, row := range agentRows(agentSnapshot(active), C.GoString(command)) {
		fmt.Fprintf(&b, "%s\t%s\n", row.id, strings.NewReplacer("\t", " ", "\n", " ").Replace(row.note))
	}
	return C.CString(b.String())
}

// agentCall sends one of the human's agent requests to desktopd. It does
// not need the WM and never holds the view's pending state.
func agentCall(method string, body any, done func(error)) {
	go func() {
		_, _, closeRequest, err := connection(active.ctx, active.path, method, 1, body)
		closeRequest()
		done(err)
	}()
}

// runAgentCommand executes the Slash agents commands. Call it on the GTK thread.
func runAgentCommand(name string, args []string, ctx commandContext, done func(error)) bool {
	agent := ""
	if len(args) > 0 {
		agent = args[0]
	}
	resolve := func(decision, text string) {
		agentCall(domainipc.AgentsResolveMethod, domainipc.AgentsResolveBody{Agent: agent, Decision: decision, Text: text}, done)
	}
	direct := func(kind, text string) {
		agentCall(domainipc.AgentsDirectMethod, domainipc.AgentsDirectBody{Agent: agent, Kind: kind, Text: text}, done)
	}
	switch name {
	case "agents":
		// Go to the window that hosts the agent's runtime.
		a, found := findAgent(agentSnapshot(active), agent)
		if !found || a.WindowID == 0 {
			done(errors.New("That agent does not run in a window of this session."))
			return true
		}
		focusPanelWindow(domainipc.WindowRef{Session: ctx.Session, WindowID: a.WindowID}, done)
	case "agents approve":
		resolve(domainipc.DecisionApprove, "")
	case "agents deny":
		resolve(domainipc.DecisionDeny, "")
	case "agents answer":
		resolve(domainipc.DecisionAnswer, args[1])
	case "agents tell":
		direct(domainipc.DirectiveTell, args[1])
	case "agents stop":
		direct(domainipc.DirectiveInterrupt, "")
	case "agents resume":
		direct(domainipc.DirectiveResume, "")
	case "agents attach":
		agentCall(domainipc.AgentsAttachMethod, domainipc.AgentsAttachBody{Agent: agent, Node: args[1]}, done)
	case "agents detach":
		agentCall(domainipc.AgentsAttachMethod, domainipc.AgentsAttachBody{Agent: agent}, done)
	case "agents disconnect":
		agentCall(domainipc.AgentsDisconnectMethod, domainipc.AgentRef{Agent: agent}, done)
	default:
		return false
	}
	return true
}

// runRelayedCommand executes, on the GTK thread, a command desktopd already
// authorized for an agent. It goes through the same registry checks and
// executors as Slash. A Node command runs for the agent's Node, not for the
// view the human is in; Home and current-view commands keep the human's
// real view, so they stay unavailable where a person could not run them.
func runRelayedCommand(run domainipc.ShellRun, done func(error)) {
	spec, found := lookupCommand(run.Name)
	if !found {
		done(fmt.Errorf("Unknown command %q.", run.Name))
		return
	}
	ctx := panelCommandContext()
	if view := run.View; view != nil {
		if active == nil || ctx.Session != view.Session || ctx.Node != view.Node || ctx.InNode != view.InNode {
			done(errors.New("The desktop view changed after the approval request."))
			return
		}
		active.mu.Lock()
		current := relayedViewCurrent(*view, active.state)
		active.mu.Unlock()
		if !current {
			done(errors.New("The desktop view or a target Node changed after the approval request."))
			return
		}
	}
	shown, shownInNode := ctx.Node, ctx.InNode
	ctx.Confirmed = true // The human approved it in desktopd, or the policy allowed it.
	if run.Node != "" && spec.Scope != homeScope && spec.Scope != contextCommand {
		ctx.Node, ctx.InNode = run.Node, true
		// The WM applies window operations to the shown projection only.
		if spec.Route == windowCommand && !(shownInNode && shown == run.Node) {
			done(fmt.Errorf("Node %s is not shown. Window actions apply to the Node on screen.", run.Node))
			return
		}
	}
	executeCommand(run.Name, run.Args, ctx, dispatchPanelCommand, done)
}

func relayedViewCurrent(view domainipc.ShellView, state domainipc.Snapshot) bool {
	selection := state.Selection
	if !state.WMReady || selection.State != "acknowledged" || state.Session != view.Session ||
		selection.Domain != view.Node || (selection.Domain != "" || selection.View == "home_node") != view.InNode {
		return false
	}
	for name, created := range view.Targets {
		if !slices.ContainsFunc(state.NodeProfiles, func(node domainipc.NodeProfile) bool {
			return node.Domain == name && node.CreatedAt == created
		}) {
			return false
		}
	}
	return true
}

// serveShellCommands keeps the Panel's executor connection to desktopd and
// reconnects after either side restarts.
func serveShellCommands(ctx context.Context, c *controller) {
	for ctx.Err() == nil {
		serveShellConnection(ctx, c)
		select {
		case <-time.After(time.Second):
		case <-ctx.Done():
		}
	}
}

func serveShellConnection(ctx context.Context, c *controller) {
	conn, _, closeConn, err := connection(ctx, c.path, domainipc.ShellServeMethod, 1, domainipc.Empty{})
	if err != nil {
		return
	}
	defer closeConn()
	_ = conn.SetReadDeadline(time.Time{})
	for {
		packet, err := domainipc.Read(conn)
		if err != nil {
			return
		}
		run, err := domainipc.Decode[domainipc.ShellRun]([]byte(packet))
		if err != nil {
			return
		}
		onGTK(func() {
			runRelayedCommand(run, func(err error) {
				result := domainipc.ShellResult{Run: run.Run}
				if err != nil {
					result.Error = err.Error()
				}
				_ = domainipc.WriteJSON(conn, result)
			})
		})
	}
}
