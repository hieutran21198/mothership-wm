//go:build linux && cgo && panel

package main

/*
#include "coordinator-preview.h"
*/
import "C"

import (
	"encoding/json"
	"fmt"
	"strconv"
	"strings"

	"mothership-wm/internal/domainipc"
)

type coordinatorTaskChoice struct {
	Goal, Objective uint64
	Node            string
	Attempt         int
}

func showCoordinatorGoal(goal uint64) {
	if goal == 0 || C.panel_coordinator_present() == 0 || coordinatorUI.node != "" {
		return
	}
	coordinatorUI.mode = "conversation"
	C.panel_coordinator_select(nil)
	coordinatorSelectWork(goal, 0, "", 0, true)
}

func showCoordinatorAssignment(goal, objective uint64, node string, attempt int) {
	if objective == 0 || node == "" || C.panel_coordinator_present() == 0 || coordinatorUI.node != "" {
		return
	}
	if goal == 0 {
		for _, work := range coordinatorUI.summary.Objectives {
			if work.ID == objective {
				goal = work.Goal
				break
			}
		}
	}
	coordinatorUI.mode = "conversation"
	withCoordinatorText([]string{node}, func(v []*C.char) { C.panel_coordinator_select(v[0]) })
	coordinatorSelectWork(goal, objective, node, attempt, true)
}

func handleCoordinatorGoalAction(op, arg string) bool {
	ui := &coordinatorUI
	switch op {
	case "goal.report":
		id, _ := strconv.ParseUint(arg, 10, 64)
		showCoordinatorGoal(id)
	case "goal.members":
		before, err := strconv.ParseUint(arg, 10, 64)
		if err == nil && ui.goal != 0 {
			ui.memberBefore = before
			ui.generation++
			refreshCoordinator()
		}
	case "goal.compose":
		var reply domainipc.PreviewCommand
		if json.Unmarshal([]byte(arg), &reply) == nil && validCoordinatorReply(reply) {
			ui.replyGoal = ui.goalReport.Goal
			ui.reply, ui.focus, ui.message = reply, true, ""
			renderCoordinator()
		}
	case "goal.leave-reply":
		ui.reply, ui.focus, ui.message = domainipc.PreviewCommand{}, true, ""
		renderCoordinator()
	case "goal.reply":
		reply := ui.reply
		switch {
		case !validCoordinatorReply(reply):
			ui.message = "This request has changed. Open its current report before responding."
			renderCoordinator()
		case strings.TrimSpace(arg) == "":
			ui.message = "Enter your response before sending."
			renderCoordinator()
		case len(strings.TrimSpace(arg)) > 2000:
			ui.message = "Shorten your response to 2000 UTF-8 bytes."
			renderCoordinator()
		default:
			reply.Text = arg
			sendCoordinator(reply)
		}
	default:
		return false
	}
	return true
}

func validCoordinatorReply(reply domainipc.PreviewCommand) bool {
	g := coordinatorUI.goalReport.Goal
	if g == nil || g.ID != reply.Objective {
		g = coordinatorUI.replyGoal
	}
	return coordinatorUI.online && currentGoalReply(reply, g)
}

func currentGoalReply(reply domainipc.PreviewCommand, g *domainipc.PreviewGoal) bool {
	return g != nil && g.ID == reply.Objective && g.Revision == reply.Request &&
		((g.State == "Waiting for input" && reply.Op == "goal.answer") || (g.State == "Ready for review" && reply.Op == "goal.revise"))
}

func renderCoordinatorArtifacts(objective uint64, node string, attempt int, files []domainipc.PreviewArtifact) {
	for _, file := range files {
		coordinatorLine(file.Path+" · "+file.Status, "coordinator-meta")
		if file.Digest != "" {
			withCoordinatorText([]string{"SHA-256 " + file.Digest}, func(v []*C.char) { C.coordinator_preview_excerpt(v[0]) })
		}
		if file.Excerpt != "" {
			withCoordinatorText([]string{file.Excerpt}, func(v []*C.char) { C.coordinator_preview_excerpt(v[0]) })
		}
		if file.Digest != "" && node != "" && attempt > 0 {
			q := domainipc.PreviewArtifactQuery{Objective: objective, Node: node, Attempt: attempt, Path: file.Path, Digest: file.Digest}
			value, _ := json.Marshal(q)
			coordinatorButton("Open returned file", "file.open", string(value))
		}
	}
}

func coordinatorGoalReplyButton(label, op string, g domainipc.PreviewGoal) {
	encoded, _ := json.Marshal(domainipc.PreviewCommand{Op: op, Objective: g.ID, Request: g.Revision})
	coordinatorButton(label, "goal.compose", string(encoded))
}

func renderCoordinatorDecision() {
	ui := &coordinatorUI
	g := ui.goalReport.Goal
	if ui.reply.Op != "" {
		C.coordinator_preview_decision(1)
		label := fmt.Sprintf("Goal #%d · version %d", ui.reply.Objective, ui.reply.Request)
		if !validCoordinatorReply(ui.reply) {
			label += " · This version has changed. Your draft is saved."
		}
		coordinatorLine(label, "coordinator-meta")
		if g := ui.replyGoal; g != nil && g.ID == ui.reply.Objective && g.Revision == ui.reply.Request && g.State == "Waiting for input" && g.Evidence != "" {
			withCoordinatorText([]string{g.Evidence}, func(v []*C.char) { C.coordinator_preview_question(v[0]) })
		}
		if ui.message != "" {
			coordinatorLine(ui.message, "notification-body")
		}
		coordinatorButton("Back to chat", "goal.leave-reply", "")
		C.coordinator_preview_left()
		return
	}
	if g == nil || ui.goal != g.ID || (g.State != "Ready for review" && g.State != "Waiting for input") {
		return
	}
	C.coordinator_preview_decision(1)
	coordinatorLine(fmt.Sprintf("Goal #%d · version %d · %s", g.ID, g.Revision, g.State), "coordinator-meta")
	if g.State == "Ready for review" {
		coordinatorCommandButton("Accept this version", domainipc.PreviewCommand{Op: "goal.accept", Objective: g.ID, Request: g.Revision})
		coordinatorGoalReplyButton("Request changes", "goal.revise", *g)
	} else {
		if g.Evidence != "" {
			withCoordinatorText([]string{g.Evidence}, func(v []*C.char) { C.coordinator_preview_question(v[0]) })
		}
		coordinatorGoalReplyButton("Answer in Comms", "goal.answer", *g)
	}
	C.coordinator_preview_left()
}

func renderCoordinatorGoalReport() {
	ui := &coordinatorUI
	g := ui.goalReport.Goal
	title, state := fmt.Sprintf("Goal #%d", ui.goal), "Opening report…"
	if g != nil {
		state = g.State
	}
	withCoordinatorText([]string{title, state}, func(v []*C.char) {
		C.coordinator_preview_detail(v[0], v[1], 0, cBool(state == "Waiting for input" || state == "Ready for review"))
		C.coordinator_preview_position_detail(nil)
	})
	if C.coordinator_preview_reserved() == 0 {
		coordinatorLine(title+" · "+state, "notification-title")
		coordinatorButton("Close report", "close-detail", "")
	}
	if g == nil {
		C.coordinator_preview_left()
		return
	}
	coordinatorLine(g.Text, "notification-title")
	completion := "Review before completion"
	if g.Completion == "automatic" {
		completion = "Automatic completion"
	}
	coordinatorLine(fmt.Sprintf("Version %d · %s", g.Revision, completion), "coordinator-meta")
	if g.Evidence != "" {
		coordinatorLine(g.Evidence, "coordinator-message")
	}
	if g.From != "" && g.To != "" {
		coordinatorLine(g.From+" → "+g.To, "coordinator-meta")
	}
	if state == "Running" || state == "Waiting for input" {
		mode, label := "automatic", "Switch to automatic completion"
		if g.Completion == "automatic" {
			mode, label = "review", "Require final review"
		}
		coordinatorCommandButton(label, domainipc.PreviewCommand{Op: "goal.completion", Objective: g.ID, Request: g.Revision, Completion: mode})
	}
	for _, work := range ui.goalReport.Objectives {
		coordinatorLine(work.Text, "coordinator-message")
		for _, a := range work.Assignments {
			coordinatorLocate(fmt.Sprintf("%s · %s · attempt %d", a.Target.Node, a.State, a.Attempt), g.ID, work.ID, a.Target.Node, a.Attempt)
		}
	}
	if next := ui.goalReport.NextMember; next != 0 {
		coordinatorButton("Earlier tasks", "goal.members", strconv.FormatUint(next, 10))
	}
	if ui.memberBefore != 0 {
		coordinatorButton("Latest tasks", "goal.members", "0")
	}
	C.coordinator_preview_left()
}
