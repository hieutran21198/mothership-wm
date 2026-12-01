//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "native.h"
#include "coordinator-preview.h"
*/
import "C"

import (
	"crypto/rand"
	"encoding/json"
	"fmt"
	"os"
	"slices"
	"strconv"
	"strings"
	"time"
	"unsafe"

	"mothership-wm/internal/domainipc"
)

// The Panel holds only display state and the latest desktopd projection.
// It never advances an attempt from a timer or interprets provider output.
type coordinatorCatalog struct {
	provider string
	pending  bool
	err      error
}

var coordinatorUI struct {
	catalog                                                        *coordinatorCatalog
	online, ready, open, fetching, refreshAgain, busy, focus       bool
	selected, inspect, providerOptions, settingsOpen, loadSettings bool
	generation, objective, before                                  uint64
	mode, node, selectedNode, key, keyText, message                string
	summary, detail, conversation                                  domainipc.PreviewView
}

func coordinatorCall[T any](method string, body any) (T, error) {
	_, reply, done, err := connection(active.ctx, active.path, method, 1, body)
	defer done()
	var empty T
	if err != nil {
		return empty, err
	}
	return domainipc.Decode[T](reply.Body)
}

// Called by the existing desktopd subscription on snapshot, delta and
// disconnect. At most one projection read is outstanding.
func coordinatorChanged(available bool) {
	onGTK(func() {
		coordinatorUI.online = available
		if !available {
			coordinatorUI.ready = false
			coordinatorUI.summary = domainipc.PreviewView{}
			coordinatorUI.catalog = nil
			coordinatorUI.detail = domainipc.PreviewView{}
			coordinatorUI.conversation = domainipc.PreviewView{}
			coordinatorUI.generation++
			if coordinatorUI.open {
				coordinatorUI.message = "Mothership is offline. Reconnecting…"
				renderCoordinator()
			}
			syncNodeAttention()
			return
		}
		refreshCoordinator()
	})
}

func refreshCoordinator() {
	ui := &coordinatorUI
	if !ui.online {
		return
	}
	if ui.fetching {
		ui.refreshAgain = true
		return
	}
	ui.fetching = true
	generation, id, node, mode, before := ui.generation, ui.objective, ui.node, ui.mode, ui.before
	if node == "" {
		node = ui.selectedNode
	}
	open := ui.open
	go func() {
		summary, summaryErr := coordinatorCall[domainipc.PreviewView](domainipc.CoordinatorPreviewGet, domainipc.PreviewQuery{})
		var detail, conversation domainipc.PreviewView
		var detailErr, conversationErr error
		if summaryErr == nil && open && id != 0 {
			detail, detailErr = coordinatorCall[domainipc.PreviewView](domainipc.CoordinatorPreviewGet, domainipc.PreviewQuery{Objective: id, Node: node})
		}
		if summaryErr == nil && open && mode == "conversation" {
			conversation, conversationErr = coordinatorCall[domainipc.PreviewView](domainipc.CoordinatorPreviewGet, domainipc.PreviewQuery{Conversation: true, Before: before})
		}
		onGTK(func() {
			ui.fetching = false
			if ui.online && summaryErr == nil {
				if ui.ready && summary.Revision > ui.summary.Revision {
					coordinatorNotices(ui.summary, summary)
				}
				ui.summary, ui.ready = summary, true
				syncNodeAttention()
			}
			if generation == ui.generation && ui.open {
				switch {
				case summaryErr != nil:
					ui.message = summaryErr.Error()
				case detailErr != nil:
					ui.message = detailErr.Error()
				case conversationErr != nil:
					ui.message = conversationErr.Error()
				case ui.message == "Mothership is offline. Reconnecting…":
					ui.message = ""
				}
				if mode == "conversation" && conversationErr == nil && summaryErr == nil {
					ui.conversation = conversation
				}
				if id != 0 && summaryErr == nil && detailErr == nil {
					ui.detail = detail
				}
				renderCoordinator()
			}
			if ui.refreshAgain {
				ui.refreshAgain = false
				refreshCoordinator()
			}
		})
	}()
}

func coordinatorAttentionNodes() []string {
	var nodes []string
	for _, o := range coordinatorUI.summary.Objectives {
		for _, a := range o.Assignments {
			if (a.State == "Needs approval" || a.State == "Failed" || a.State == "Interrupted") &&
				slices.Contains(coordinatorUI.summary.Nodes, a.Target.Node) && !slices.Contains(nodes, a.Target.Node) {
				nodes = append(nodes, a.Target.Node)
			}
		}
	}
	return nodes
}

func coordinatorNotices(before, after domainipc.PreviewView) {
	for _, objective := range after.Objectives {
		for _, a := range objective.Assignments {
			title := ""
			switch a.State {
			case "Needs approval", "Failed", "Result returned":
				title = a.State
			}
			if title == "" {
				continue
			}
			same := false
			for _, old := range before.Objectives {
				if old.ID == objective.ID && slices.ContainsFunc(old.Assignments, func(b domainipc.PreviewAssignment) bool {
					return b.Target == a.Target && b.Attempt == a.Attempt && b.State == a.State
				}) {
					same = true
					break
				}
			}
			if !same {
				deliverNotification(notification{Source: a.Target.Node, App: "Mothership", Title: title,
					Body: objective.Text + " · Open /coordinate to review."}, notificationSnapshot(), a.State == "Needs approval")
			}
		}
	}
}

//export panelCoordinatorOpen
func panelCoordinatorOpen(prefill *C.char) {
	ui := &coordinatorUI
	ui.open, ui.focus = true, true
	ui.node = panelCommandContext().Node
	ui.mode, ui.objective, ui.before, ui.message = "conversation", 0, 0, ""
	ui.selected, ui.inspect, ui.providerOptions = false, false, false
	ui.settingsOpen = false
	if ui.node != "" {
		ui.mode = "list"
	}
	ui.generation++
	renderCoordinator()
	if text := C.GoString(prefill); text != "" && ui.node == "" {
		withCoordinatorText([]string{text}, func(v []*C.char) { C.coordinator_preview_set_entry(v[0]) })
		submitCoordinatorMessage(text)
	}
	refreshCoordinator()
}

//export panelCoordinatorClosed
func panelCoordinatorClosed() {
	coordinatorUI.open = false
	coordinatorUI.selected = false
	coordinatorUI.selectedNode = ""
	coordinatorUI.objective = 0
	coordinatorUI.mode = ""
	coordinatorUI.generation++
}

//export panelCoordinatorMapSelected
func panelCoordinatorMapSelected(name *C.char) {
	ui := &coordinatorUI
	node := C.GoString(name)
	if !ui.open || ui.node != "" || (ui.selected == (name != nil) && ui.selectedNode == node) {
		return
	}
	coordinatorSelect(node, name != nil, 0)
}

func coordinatorSelect(node string, selected bool, objective uint64) {
	ui := &coordinatorUI
	if selected && node != "" && objective == 0 {
		for _, work := range ui.summary.Objectives {
			if slices.ContainsFunc(work.Assignments, func(a domainipc.PreviewAssignment) bool { return a.Target.Node == node }) {
				objective = work.ID
				break
			}
		}
	}
	ui.selectedNode, ui.selected, ui.objective = node, selected, objective
	ui.inspect, ui.message = false, ""
	ui.detail = domainipc.PreviewView{}
	ui.generation++
	renderCoordinator()
	refreshCoordinator()
}

//export panelCoordinatorAction
func panelCoordinatorAction(action, value *C.char) {
	ui := &coordinatorUI
	op, arg := C.GoString(action), C.GoString(value)
	switch op {
	case "provider-options":
		ui.providerOptions = !ui.providerOptions
		ui.settingsOpen = false
		renderCoordinator()
	case "select-provider":
		ui.providerOptions = false
		ui.settingsOpen = false
		ui.message = ""
		sendCoordinator(domainipc.PreviewCommand{Op: "provider", Provider: arg})
	case "provider-status":
		for _, provider := range ui.summary.Providers {
			if provider.ID == arg {
				ui.message = provider.Reason
				ui.providerOptions = false
				renderCoordinator()
				break
			}
		}
	case "settings":
		ui.providerOptions = false
		ui.settingsOpen = !ui.settingsOpen
		ui.loadSettings = ui.settingsOpen
		if ui.settingsOpen {
			ui.message = ""
			loadCoordinatorCatalog()
		}
		renderCoordinator()
	case "locate":
		var command domainipc.PreviewCommand
		if json.Unmarshal([]byte(arg), &command) == nil {
			withCoordinatorText([]string{command.Node}, func(v []*C.char) { C.panel_coordinator_select(v[0]) })
			coordinatorSelect(command.Node, true, command.Objective)
		}
	case "close-detail":
		C.panel_coordinator_select(nil)
		coordinatorSelect("", false, 0)
	case "ship-conversation":
		ui.inspect = !ui.inspect
		ui.objective, _ = strconv.ParseUint(arg, 10, 64)
		ui.generation++
		renderCoordinator()
		refreshCoordinator()
	case "list", "conversation", "earlier":
		if op == "earlier" {
			if len(ui.conversation.Messages) == 0 {
				return
			}
			ui.before = ui.conversation.Messages[0].Sequence
			op = "conversation"
		} else {
			ui.before = 0
		}
		ui.mode, ui.objective, ui.message = op, 0, ""
		ui.focus = true
		ui.generation++
		renderCoordinator()
		refreshCoordinator()
	case "example":
		withCoordinatorText([]string{arg}, func(v []*C.char) { C.coordinator_preview_set_entry(v[0]) })
	case "say":
		submitCoordinatorMessage(arg)
	case "steer":
		if o := ui.detail.Objective; ui.node != "" && o != nil && len(o.Assignments) == 1 {
			a := o.Assignments[0]
			sendCoordinator(domainipc.PreviewCommand{Op: "steer", Objective: o.ID, Node: ui.node, Attempt: a.Attempt, Text: arg})
		}
	case "inspect":
		id, _ := strconv.ParseUint(arg, 10, 64)
		ui.mode, ui.objective, ui.message = "detail", id, ""
		ui.detail = domainipc.PreviewView{}
		ui.focus = true
		ui.generation++
		renderCoordinator()
		refreshCoordinator()
	case "open-node":
		submitPanelCommand("nodes connect", []string{arg}, func(err error) {
			if err != nil {
				onGTK(func() {
					ui.message = err.Error()
					renderCoordinator()
				})
			}
		})
	default:
		var command domainipc.PreviewCommand
		if err := json.Unmarshal([]byte(arg), &command); err == nil {
			sendCoordinator(command)
		}
	}
}

//export panelCoordinatorSettings
func panelCoordinatorSettings(model, effort, mode, speed *C.char) {
	ui := &coordinatorUI
	if !ui.settingsOpen || ui.summary.Busy || ui.summary.Provider == "" {
		return
	}
	ui.settingsOpen = false
	ui.providerOptions = false
	sendCoordinator(domainipc.PreviewCommand{
		Op: "provider", Provider: ui.summary.Provider, ResetSettings: true,
		Model: C.GoString(model), Effort: C.GoString(effort), Mode: C.GoString(mode), Speed: C.GoString(speed),
	})
}

func submitCoordinatorMessage(text string) {
	ui := &coordinatorUI
	if ui.node != "" || ui.busy || ui.summary.Busy || strings.TrimSpace(text) == "" {
		return
	}
	if text != ui.keyText || ui.key == "" {
		ui.key, ui.keyText = rand.Text(), text
	}
	sendCoordinator(domainipc.PreviewCommand{Op: "say", Key: ui.key, Text: text})
}

func sendCoordinator(cmd domainipc.PreviewCommand) {
	ui := &coordinatorUI
	if ui.busy {
		return
	}
	ui.busy = true
	input := cmd.Op == "say" || cmd.Op == "steer"
	if input {
		withCoordinatorText([]string{cmd.Text}, func(v []*C.char) { C.coordinator_preview_clear_entry(v[0]) })
	}
	generation := ui.generation
	go func() {
		_, err := coordinatorCall[domainipc.PreviewReceipt](domainipc.CoordinatorPreviewCommand, cmd)
		onGTK(func() {
			ui.busy = false
			if ui.open && ui.generation == generation {
				if err != nil {
					ui.message = err.Error()
					renderCoordinator()
					if input {
						withCoordinatorText([]string{cmd.Text}, func(v []*C.char) { C.coordinator_preview_restore_entry(v[0]) })
					}
				} else {
					ui.message = ""
					if input {
						ui.key = ""
					}
					if cmd.Op == "say" && ui.before != 0 {
						ui.before = 0
						ui.generation++
						ui.focus = true
					}
				}
			}
			refreshCoordinator()
		})
	}()
}

func withCoordinatorText(values []string, f func([]*C.char)) {
	p := make([]*C.char, len(values))
	for i, s := range values {
		p[i] = C.CString(s)
		defer C.free(unsafe.Pointer(p[i]))
	}
	f(p)
}

func coordinatorLine(text, style string) {
	withCoordinatorText([]string{text, style}, func(v []*C.char) { C.coordinator_preview_line(v[0], v[1]) })
}

func coordinatorButton(label, op, arg string) {
	withCoordinatorText([]string{label, op, arg}, func(v []*C.char) { C.coordinator_preview_button(v[0], v[1], v[2]) })
}

func coordinatorCommandButton(label string, cmd domainipc.PreviewCommand) {
	value, _ := json.Marshal(cmd)
	coordinatorButton(label, "command", string(value))
}

func renderCoordinator() {
	ui := &coordinatorUI
	if !ui.open {
		return
	}
	scope := "Home"
	if ui.node != "" {
		scope = "Node " + ui.node
	}
	conversation := ui.mode == "conversation"
	withCoordinatorText([]string{scope}, func(v []*C.char) {
		C.coordinator_preview_begin(v[0], cBool(ui.node == ""), cBool(conversation))
	})
	if ui.message != "" {
		coordinatorLine(ui.message, "notification-body")
	}
	renderCoordinatorProvider()
	composer := ""
	switch ui.mode {
	case "conversation":
		composer = "say"
		renderCoordinatorConversation()
		renderCoordinatorDelegations()
		renderCoordinatorShip()
	case "detail":
		if ui.node == "" {
			coordinatorButton("Back to conversation", "conversation", "")
		}
		renderCoordinatorDetail()
		if o := ui.detail.Objective; ui.node != "" && o != nil && len(o.Assignments) == 1 && o.Assignments[0].State == "Working" {
			composer = "steer"
		}
	default:
		renderCoordinatorList()
	}
	withCoordinatorText([]string{composer}, func(v []*C.char) {
		C.coordinator_preview_composer(v[0])
	})
	C.coordinator_preview_finish(cBool(ui.focus))
	if ui.mode != "detail" || ui.detail.Objective != nil {
		ui.focus = false
	}
}

func loadCoordinatorCatalog() {
	ui := &coordinatorUI
	id := ui.summary.Provider
	if id == "" || (ui.catalog != nil && ui.catalog.provider == id && ui.catalog.err == nil) {
		return
	}
	load := &coordinatorCatalog{provider: id, pending: true}
	ui.catalog = load
	C.coordinator_preview_catalog_begin()
	C.coordinator_preview_catalog_finish()
	go func() {
		catalog, err := coordinatorCall[domainipc.PreviewModels](domainipc.CoordinatorModelsGet, domainipc.PreviewModelQuery{Provider: id})
		onGTK(func() {
			if ui.catalog != load {
				return
			}
			load.pending, load.err = false, err
			C.coordinator_preview_catalog_begin()
			for _, model := range catalog.Models {
				withCoordinatorText([]string{model.ID, model.Label, strings.Join(model.Efforts, ","), model.DefaultEffort}, func(v []*C.char) {
					C.coordinator_preview_catalog_model(v[0], v[1], v[2], v[3], cBool(model.Default))
				})
			}
			C.coordinator_preview_catalog_finish()
			renderCoordinator()
		})
	}()
}

func renderCoordinatorProvider() {
	ui := &coordinatorUI
	label := "Simulated provider"
	var available bool
	if len(ui.summary.Providers) > 0 {
		label = "Choose provider  ⌄"
		for _, provider := range ui.summary.Providers {
			if provider.ID == ui.summary.Provider {
				label = provider.Label + "  ⌄"
				available = provider.Available
				break
			}
		}
	}
	real := len(ui.summary.Providers) > 0 || os.Getenv(domainipc.CoordinatorProvidersEnv) != ""
	if real && len(ui.summary.Providers) == 0 {
		label = "Provider"
	}
	withCoordinatorText([]string{label}, func(v []*C.char) {
		C.coordinator_preview_provider(v[0], cBool(ui.node == "" && real), cBool(ui.summary.Busy), cBool(real), cBool(available))
	})
	options := ui.providerOptions && !ui.summary.Busy
	C.coordinator_preview_provider_options(cBool(options))
	if options {
		for _, provider := range ui.summary.Providers {
			switch {
			case !provider.Available:
				coordinatorButton(provider.Label+" · Setup required", "provider-status", provider.ID)
			case provider.ID == ui.summary.Provider:
				coordinatorLine(provider.Label+" · Selected", "coordinator-sender")
			default:
				coordinatorButton(provider.Label, "select-provider", provider.ID)
			}
		}
	}
	status := ""
	if ui.catalog != nil {
		switch {
		case ui.catalog.pending:
			status = "Loading provider choices…"
		case ui.catalog.err != nil:
			status = "Provider choices unavailable. You can enter a custom value."
		}
	}
	withCoordinatorText([]string{status}, func(v []*C.char) { C.coordinator_preview_catalog_status(v[0]) })
	settings := ui.summary.Settings
	withCoordinatorText([]string{settings.Model, settings.Effort, settings.Mode, settings.Speed}, func(v []*C.char) {
		C.coordinator_preview_settings(cBool(ui.settingsOpen && available && !ui.summary.Busy), cBool(ui.loadSettings), v[0], v[1], v[2], v[3])
	})
	ui.loadSettings = false
	C.coordinator_preview_left()
}

func renderCoordinatorConversation() {
	ui := &coordinatorUI
	messages := ui.conversation.Messages
	if len(messages) == 0 {
		if ui.ready && len(ui.summary.Providers) == 0 {
			coordinatorLine("What are you thinking about?", "notification-title")
			coordinatorButton("Talk through release priorities", "example", "What should we prioritize for the release?")
			coordinatorButton("Compare release notes", "example", "Compare the release notes across Docs and Research")
		} else if ui.ready {
			coordinatorLine("What are you thinking about?", "notification-title")
		} else if ui.message == "" {
			coordinatorLine("Opening your conversation…", "notification-meta")
		}
	}
	if ui.before != 0 {
		coordinatorButton("Latest messages", "conversation", "")
	}
	if ui.conversation.HasEarlier {
		coordinatorButton("Earlier messages", "earlier", "")
	}
	latest := make(map[uint64]uint64)
	for _, m := range messages {
		if m.Role != "operator" && m.Objective != 0 {
			latest[m.Objective] = m.Sequence
		}
	}
	for _, m := range messages {
		who := "Mothership"
		style := "coordinator-sender"
		if m.Role == "operator" {
			who = "You"
			style = "coordinator-operator"
		}
		withCoordinatorText([]string{who, time.Unix(m.At, 0).Format("15:04"), m.Text, style}, func(v []*C.char) {
			C.coordinator_preview_message(v[0], v[1], v[2], v[3])
		})
		if m.Role != "operator" && m.Objective != 0 && latest[m.Objective] == m.Sequence {
			if m.Request != 0 && coordinatorRequestOpen(m) {
				cmd := domainipc.PreviewCommand{Op: "approve", Objective: m.Objective, Node: m.Node, Attempt: m.Attempt, Request: m.Request}
				coordinatorCommandButton("Approve", cmd)
				cmd.Op = "deny"
				coordinatorCommandButton("Deny", cmd)
			}
			if m.Node != "" {
				coordinatorLocate("Locate "+m.Node, m.Objective, m.Node)
			}
		}
	}
	if ui.summary.Busy {
		coordinatorLine("Mothership · Responding", "coordinator-sender")
		if ui.summary.Streaming != "" {
			coordinatorLine(ui.summary.Streaming, "coordinator-message")
		}
		coordinatorCommandButton("Stop response", domainipc.PreviewCommand{Op: "stop-home"})
	}
	if pending := ui.summary.Pending; pending != nil {
		coordinatorLine(pending.Summary, "coordinator-message")
		coordinatorCommandButton("Allow", domainipc.PreviewCommand{Op: "provider.approval", Request: pending.ID})
		coordinatorCommandButton("Deny", domainipc.PreviewCommand{Op: "provider.deny", Request: pending.ID})
	}
}

func coordinatorLocate(label string, objective uint64, node string) {
	if C.coordinator_preview_reserved() == 0 {
		coordinatorButton(label, "inspect", strconv.FormatUint(objective, 10))
		return
	}
	value, _ := json.Marshal(domainipc.PreviewCommand{Objective: objective, Node: node})
	coordinatorButton(label, "locate", string(value))
}

func renderCoordinatorDelegations() {
	ui := &coordinatorUI
	seen := map[string]bool{}
	for _, objective := range ui.summary.Objectives {
		for _, a := range objective.Assignments {
			node := a.Target.Node
			if seen[node] || !slices.Contains(ui.summary.Nodes, node) {
				continue
			}
			if len(seen) == 0 {
				C.coordinator_preview_delegations(1)
			}
			seen[node] = true
			mark := "↗"
			if a.State == "Needs approval" || a.State == "Failed" || a.State == "Interrupted" {
				mark = "!"
			}
			coordinatorLocate(mark+"   "+node+"   ·   "+a.State, objective.ID, node)
			if len(seen) == 3 {
				C.coordinator_preview_left()
				return
			}
		}
	}
	C.coordinator_preview_left()
}

func renderCoordinatorShip() {
	ui := &coordinatorUI
	if !ui.selected {
		C.coordinator_preview_detail(nil, nil, 0, 0)
		return
	}
	node, title, state := ui.selectedNode, ui.selectedNode, "No recent delegation"
	var objective *domainipc.PreviewObjective
	var assignment *domainipc.PreviewAssignment
	for i := range ui.summary.Objectives {
		o := &ui.summary.Objectives[i]
		if ui.objective != 0 && o.ID != ui.objective {
			continue
		}
		if j := slices.IndexFunc(o.Assignments, func(a domainipc.PreviewAssignment) bool { return a.Target.Node == node }); j >= 0 {
			objective, assignment = o, &o.Assignments[j]
			break
		}
	}
	if node == "" {
		title, state = "Mothership", "Flagship"
	} else if assignment != nil {
		state = assignment.State
	}
	if o := ui.detail.Objective; o != nil && objective != nil && o.ID == objective.ID {
		if j := slices.IndexFunc(o.Assignments, func(a domainipc.PreviewAssignment) bool { return a.Target.Node == node }); j >= 0 {
			objective, assignment = o, &o.Assignments[j]
		}
	}
	withCoordinatorText([]string{title, state, node}, func(v []*C.char) {
		attention := state == "Needs approval" || state == "Failed" || state == "Interrupted"
		C.coordinator_preview_detail(v[0], v[1], cBool(assignment == nil), cBool(attention))
		C.coordinator_preview_position_detail(v[2])
	})
	if node == "" {
		C.coordinator_preview_left()
		return
	}
	if assignment == nil {
		coordinatorButton("Enter Node", "open-node", node)
	} else if !ui.inspect {
		coordinatorLine(objective.Text, "coordinator-message")
		renderCoordinatorAssignmentActions(*objective, *assignment)
		coordinatorButton("Inspect session", "ship-conversation", strconv.FormatUint(objective.ID, 10))
		coordinatorButton("Enter Node", "open-node", node)
	} else {
		coordinatorButton("Ship details", "ship-conversation", strconv.FormatUint(objective.ID, 10))
		coordinatorButton("Enter Node", "open-node", node)
		if ui.detail.Objective != nil {
			renderCoordinatorEvents(*ui.detail.Objective, ui.detail.Events, node, ui.detail.Streaming)
		} else {
			coordinatorLine("Opening ship session…", "coordinator-meta")
		}
	}
	C.coordinator_preview_left()
}

func coordinatorRequestOpen(message domainipc.PreviewMessage) bool {
	for _, o := range coordinatorUI.summary.Objectives {
		if o.ID == message.Objective {
			return slices.ContainsFunc(o.Assignments, func(a domainipc.PreviewAssignment) bool {
				return a.Target.Node == message.Node && a.Attempt == message.Attempt && a.Request == message.Request
			})
		}
	}
	return false
}

func renderCoordinatorList() {
	ui := &coordinatorUI
	if !ui.ready {
		if ui.message == "" {
			coordinatorLine("Connecting to desktopd…", "notification-meta")
		}
		return
	}
	count := 0
	for _, o := range ui.summary.Objectives {
		names := make([]string, 0, len(o.Assignments))
		status := o.State
		for _, a := range o.Assignments {
			if ui.node == "" || ui.node == a.Target.Node {
				names = append(names, a.Target.Node)
				if ui.node != "" {
					status = a.State
				}
			}
		}
		if len(names) == 0 {
			continue
		}
		count++
		coordinatorLine(o.Text, "notification-title")
		coordinatorLine(status+" · "+strings.Join(names, " + "), "notification-meta")
		coordinatorButton("Inspect", "inspect", strconv.FormatUint(o.ID, 10))
	}
	if count == 0 {
		coordinatorLine("No delegated work here yet.", "notification-body")
		if ui.node == "" {
			coordinatorLine("Ask Mothership to take on work in the conversation.", "notification-meta")
		}
	}
}

func renderCoordinatorDetail() {
	ui := &coordinatorUI
	o := ui.detail.Objective
	if o == nil {
		if ui.message == "" {
			coordinatorLine("Loading objective…", "notification-meta")
		}
		return
	}
	coordinatorLine(o.Text, "notification-title")
	coordinatorLine(o.State+" · "+o.Script, "notification-meta")
	if o.State == "Plan ready" && ui.node == "" {
		coordinatorLine(coordinatorPlan(o.Script), "notification-body")
		coordinatorCommandButton("Dispatch", domainipc.PreviewCommand{Op: "dispatch", Objective: o.ID})
		coordinatorCommandButton("Discard plan", domainipc.PreviewCommand{Op: "cancel-draft", Objective: o.ID})
		coordinatorLine("Select the primary Node", "notification-meta")
		for i, node := range ui.summary.Nodes {
			if i > 0 && i%3 == 0 {
				C.coordinator_preview_actions()
			}
			coordinatorCommandButton(node, domainipc.PreviewCommand{Op: "retarget", Objective: o.ID, Node: node})
		}
	}
	for _, a := range o.Assignments {
		renderCoordinatorAssignment(*o, a, ui.node == "")
	}
	renderCoordinatorEvents(*o, ui.detail.Events, ui.node, ui.detail.Streaming)
}

func renderCoordinatorEvents(objective domainipc.PreviewObjective, events []domainipc.PreviewEvent, node, streaming string) {
	if len(events) == 0 && streaming == "" {
		return
	}
	title := "Activity"
	if node != "" {
		title = "Ship conversation"
	}
	coordinatorLine(title, "coordinator-meta")
	for _, event := range events {
		line := event.Text
		if line == "" {
			line = event.Kind
		}
		if event.Kind == "interpreted" {
			line = objective.Text
		}
		who := event.Source
		if node != "" {
			switch who {
			case "mock coordinator":
				who = "Mothership"
			case "mock provider":
				who = node + " agent"
			case "operator":
				who = "You"
			}
		} else if event.Node != "" {
			who = fmt.Sprintf("%s · %s, attempt %d", who, event.Node, event.Attempt)
		}
		coordinatorLine(who+" · "+time.Unix(event.At, 0).Format("15:04"), "coordinator-sender")
		coordinatorLine(line, "coordinator-message")
	}
	if streaming != "" {
		coordinatorLine(streaming, "coordinator-message")
	}
}

func coordinatorPlan(script string) string {
	switch script {
	case "Parallel comparison":
		return "Ask two Node agents to compare their fixtures independently, then bring both findings back for your review."
	case "Handoff with recovery":
		return "Ask one Node agent to check the handoff. The first attempt will encounter a simulated failure."
	default:
		return "Ask one Node agent to review the draft. It will request your approval before the simulated save."
	}
}

func renderCoordinatorAssignment(o domainipc.PreviewObjective, a domainipc.PreviewAssignment, home bool) {
	coordinatorLine(a.Target.Node+" · "+a.State, "notification-title")
	renderCoordinatorAssignmentActions(o, a)
	if home && a.Attempt > 0 && slices.Contains(coordinatorUI.summary.Nodes, a.Target.Node) {
		coordinatorButton("Enter Node", "open-node", a.Target.Node)
	}
}

func renderCoordinatorAssignmentActions(o domainipc.PreviewObjective, a domainipc.PreviewAssignment) {
	if a.Attempt > 0 {
		coordinatorLine(fmt.Sprintf("Attempt %d", a.Attempt), "notification-meta")
	}
	if a.Result != "" {
		coordinatorLine(a.Result, "notification-body")
	}
	if a.Request != 0 {
		coordinatorLine(a.Question, "notification-body")
	}
	cmd := domainipc.PreviewCommand{Objective: o.ID, Node: a.Target.Node, Attempt: a.Attempt, Request: a.Request}
	button := func(label, op string) {
		cmd.Op = op
		coordinatorCommandButton(label, cmd)
	}
	switch a.State {
	case "Needs approval":
		button("Approve", "approve")
		button("Deny", "deny")
		button("Cancel attempt", "cancel")
	case "Working", "Queued":
		button("Cancel attempt", "cancel")
	case "Failed", "Interrupted", "Cancelled":
		if a.Attempt < 3 {
			button("Retry attempt", "retry")
		}
	}
}
