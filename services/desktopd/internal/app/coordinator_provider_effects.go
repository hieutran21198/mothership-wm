package app

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"sort"
	"strings"
	"time"
	"unicode"
	"unicode/utf8"

	"mothership-wm/internal/domainipc"
	"mothership-wm/services/desktopd/internal/agentprovider"
	"mothership-wm/services/desktopd/internal/domain"
)

func (run *providerRun) fact(kind, source, text string) domainipc.PreviewEvent {
	return domainipc.PreviewEvent{Goal: run.goal, Kind: kind, Source: source, Text: text, Objective: run.objective, Node: run.node, Attempt: run.attempt, Provider: run.provider, Run: run.id}
}

func (s *Service) stopProvider(run *providerRun) (domainipc.PreviewReceipt, error) {
	if run == nil || run.stopping || run.terminal != "" {
		return domainipc.PreviewReceipt{}, errors.New("this provider turn has already settled or is stopping")
	}
	kind := "stop.requested"
	if run.objective == 0 {
		kind = "native.home.stop"
	}
	r, err := s.commitPreviewEvent(run.fact(kind, "operator", "You requested interruption."))
	if err == nil {
		run.stopping, run.pending = true, nil
		run.cancel()
	}
	return r, err
}

func (s *Service) approveProvider(ctx context.Context, run *providerRun, approval agentprovider.Approval) (bool, error) {
	if len(approval.Summary) > 720 || strings.TrimSpace(approval.Summary) == "" ||
		providerText(approval.Summary, 720) != approval.Summary {
		return false, nil
	}
	s.mu.Lock()
	if err := ctx.Err(); err != nil {
		s.mu.Unlock()
		return false, err
	}
	if s.coordinatorPreview.native.runs[run.objective] != run || run.stopping || run.terminal != "" || run.pending != nil {
		s.mu.Unlock()
		return false, nil
	}
	kind := "approval.requested"
	if run.objective == 0 {
		kind = "native.home.approval"
	}
	fact := run.fact(kind, run.provider, approval.Summary)
	receipt, err := s.commitPreviewEvent(fact)
	if err != nil {
		s.mu.Unlock()
		return false, err
	}
	pending := &domainipc.PreviewProviderApproval{ID: receipt.Revision, Summary: fact.Text, Node: run.node}
	decision := make(chan bool, 1)
	run.pending, run.decision = pending, decision
	s.mu.Unlock()

	timeout := time.NewTimer(10 * time.Minute)
	defer timeout.Stop()
	select {
	case allow := <-decision:
		return allow, nil
	case <-ctx.Done():
		s.mu.Lock()
		defer s.mu.Unlock()
		if run.pending == pending {
			kind := "approval.withdrawn"
			if run.objective == 0 {
				kind = "native.home.withdrawn"
			}
			run.pending = nil
			if _, err := s.commitPreviewEvent(run.fact(kind, run.provider, "The provider withdrew the tool request.")); err != nil {
				s.coordinatorProviderError(err)
			}
		}
		return false, ctx.Err()
	case <-timeout.C:
		s.mu.Lock()
		defer s.mu.Unlock()
		if run.pending == pending {
			_, err := s.respondProvider(run, pending.ID, false)
			return false, err
		}
		// A decision committed while the timer fired.
		select {
		case allow := <-decision:
			return allow, nil
		default:
			return false, nil
		}
	}
}

func (s *Service) respondProvider(run *providerRun, request uint64, allow bool) (domainipc.PreviewReceipt, error) {
	if run == nil || run.stopping || run.pending == nil || run.pending.ID != request {
		return domainipc.PreviewReceipt{}, errors.New("the exact request is no longer pending")
	}
	if allow && run.node != "" && !s.previewTargetCurrent(domainipc.PreviewTarget{Node: run.node, CreatedAt: run.created}) {
		return domainipc.PreviewReceipt{}, errors.New("this Node changed; stop the attempt")
	}
	kind, text := "approval.responded", "The tool request was denied."
	if run.objective == 0 {
		kind = "native.home.decision"
	}
	if allow {
		text = "The tool request was approved."
	}
	r, err := s.commitPreviewEvent(run.fact(kind, "operator", text))
	if err == nil {
		run.pending = nil
		run.decision <- allow
	}
	return r, err
}

const emptyProviderResult = "The provider finished without a text response."

func (s *Service) finishProvider(run *providerRun, runtimeErr error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	p := s.coordinatorPreview
	if p.native.runs[run.objective] != run {
		return
	}
	var text, kind string
	switch run.terminal {
	case agentprovider.Completed:
		kind, text = "result", providerText(run.answer, 6000)
		if strings.TrimSpace(text) == "" {
			text = emptyProviderResult
		}
	case agentprovider.Interrupted:
		kind, text = "interrupted", "The provider confirmed interruption."
	default:
		kind, text = "failed", "The provider disconnected before confirming the turn outcome."
		if runtimeErr != nil {
			text = providerText(runtimeErr.Error(), 800)
		}
		if run.stopping {
			kind, text = "interrupted", "The runtime closed. The interruption outcome is unknown."
		}
	}
	fact := run.fact(kind, run.provider, text)
	if run.objective != 0 && kind == "result" {
		// Keep the run registered while reading its reported files so its workspace
		// cannot receive another managed turn between completion and capture.
		answer := run.answer
		s.mu.Unlock()
		fact.Artifacts = captureProviderArtifacts(run.workspace, answer)
		s.mu.Lock()
		if s.coordinatorPreview != p || p.native.runs[run.objective] != run {
			return
		}
	}
	delete(p.native.runs, run.objective)
	if run.objective == 0 {
		fact.Kind, fact.Text, fact.Reply, fact.Session = "native.home.reply", "", text, run.session
	}
	facts := []domainipc.PreviewEvent{fact}
	if run.objective == 0 && run.goal != 0 && !run.operatorInput {
		if stalled := s.stalledProviderGoal(run, kind, text); stalled != nil {
			facts = append(facts, *stalled)
		}
	}
	if _, err := s.commitPreviewEvents(facts...); err != nil {
		s.coordinatorProviderError(err)
		p.transient++
		s.publish(Update{Kind: domainipc.CoordinatorPreviewEvent, CoordinatorRevision: p.viewRevision()})
		return
	}
	s.wakeProviderHome()
}

func (s *Service) coordinatorProviderError(err error) {
	if s.reportPersistence != nil {
		s.reportPersistence(fmt.Errorf("coordinator: %w", err))
	}
}

func (s *Service) recoverProviderRuns() error {
	p := s.coordinatorPreview
	var lastHome, settled uint64
	var interruptedGoal uint64
	for _, e := range p.events {
		switch e.Kind {
		case "native.home.input", "native.home.wake":
			lastHome, interruptedGoal = e.Sequence, e.Goal
		case "native.home.reply":
			settled = e.Run
		}
	}
	if lastHome > settled {
		if _, err := s.commitPreviewEvent(domainipc.PreviewEvent{Kind: "native.home.reply", Source: "desktopd", Provider: p.activeProvider(), Run: lastHome,
			Reply: "Home lost its previous connection before the provider confirmed the outcome. Send a new message to continue."}); err != nil {
			return err
		}
	}
	unknown := make(map[uint64]uint64)
	if lastHome > settled && interruptedGoal != 0 {
		unknown[interruptedGoal] = lastHome
	}
	for _, o := range p.objectives {
		for _, a := range o.Assignments {
			if !previewExecuting(a.State) {
				continue
			}
			if _, err := s.commitPreviewEvent(domainipc.PreviewEvent{Goal: o.Goal, Objective: o.ID, Kind: "interrupted", Source: "desktopd", Provider: a.Provider, Node: a.Target.Node, Attempt: a.Attempt,
				Text: "Mothership restarted before the provider confirmed the outcome. Retry only after reviewing the workspace."}); err != nil {
				return err
			}
		}
	}
	// Rebuild the projection before running a queued operator response. An interrupted
	// run or an unprocessed ship report needs review before another provider effect.
	for _, pending := range p.providerWakeQueue() {
		if pending.Goal != 0 {
			if operatorGoalInput(pending.Kind) && pending.Sequence > unknown[pending.Goal] {
				delete(unknown, pending.Goal)
			} else {
				unknown[pending.Goal] = max(pending.Sequence, unknown[pending.Goal])
			}
		}
		if pending.Goal == 0 {
			if _, err := s.commitPreviewEvent(domainipc.PreviewEvent{Kind: "native.recovered", Source: "desktopd", Run: pending.Sequence}); err != nil {
				return err
			}
		}
	}
	for goal, cause := range unknown {
		latest := p.latestGoalAction(goal)
		if latest.Kind == "goal.accepted" || latest.Kind == "goal.blocked" || latest.Kind == "goal.ready" {
			continue
		}
		if _, err := s.commitPreviewEvent(domainipc.PreviewEvent{Kind: "goal.blocked", Goal: goal, Objective: goal, Source: "desktopd", Cause: cause,
			Text: "Mothership restarted before confirming the next step. Review the latest ship activity and workspace. What should Home verify before continuing?"}); err != nil {
			return err
		}
	}
	s.wakeProviderHome()
	return nil
}

var coordinatorTools = []agentprovider.Tool{
	{Name: "list_ships", Description: "Find approved workspaces, their ship names and availability. Use before delegating.", InputSchema: json.RawMessage(`{"type":"object","properties":{},"additionalProperties":false}`)},
	{Name: "delegate", Description: "Send one task to a configured ship with its own workspace. A configured workspace without a Node can receive a new Node if the operator requested one. Choose completion on first dispatch. For a continuation supply check naming which distinct source or verification will add evidence. Returns immediately.", InputSchema: json.RawMessage(`{"type":"object","properties":{"node":{"type":"string"},"task":{"type":"string"},"completion":{"type":"string","enum":["review","automatic"]},"check":{"type":"string"},"create_node":{"type":"boolean"}},"required":["node","task"],"additionalProperties":false}`)},
	{Name: "settle_goal", Description: "Report ready with concrete evidence against the operator objective, or blocked with a precise question and sources already tried.", InputSchema: json.RawMessage(`{"type":"object","properties":{"status":{"type":"string","enum":["ready","blocked"]},"evidence":{"type":"string"},"question":{"type":"string"}},"required":["status","evidence"],"additionalProperties":false}`)},
	{Name: "get_work", Description: "Read current work from desktopd. With no arguments, list open goals and pending tool approvals. Supply goal to inspect its participants, output availability and exact approval state. Send next_before back as before for more. A goal review can only inspect its own goal.", InputSchema: json.RawMessage(`{"type":"object","properties":{"goal":{"type":"integer","minimum":1},"before":{"type":"integer","minimum":1}},"additionalProperties":false}`)},
}

func (s *Service) providerTool(ctx context.Context, run *providerRun, name string, args json.RawMessage) (string, error) {
	switch name {
	case "desktop_state", "desktop_commands", "desktop_run":
		return s.homeDesktopTool(ctx, run, name, args)
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	p := s.coordinatorPreview
	if err := ctx.Err(); err != nil {
		return "", err
	}
	if p.native.runs[0] != run || run.stopping || !run.mayDelegate || run.terminal != "" {
		return "", errors.New("no active Home turn authorizes this tool")
	}
	if name == "get_work" {
		return p.readProviderWork(run, args)
	}
	if run.goal != 0 && !p.providerGoalCurrent(run) {
		return "", errors.New("this goal changed; wait for the current decision")
	}
	if !run.operatorInput && run.goal != 0 && p.newerGoalReport(run) {
		return "", errors.New("another ship has reported; finish this turn to review the latest evidence")
	}
	switch name {
	case "settle_goal":
		return s.settleProviderGoal(run, args)
	case "list_ships":
		type shipView struct {
			Node, Description, Provider string
			Exists, Available           bool
		}
		var ships []shipView
		for node, ship := range p.native.config.Ships {
			id := ship.Provider
			if id == "" {
				id = run.provider
			}
			_, available := p.provider(id)
			_, workspaceErr := p.resolveProviderShip(node)
			view := shipView{Node: node, Provider: id, Exists: s.names.Exists(node), Available: available && workspaceErr == nil}
			if view.Exists {
				view.Description = s.names.Node(node).Description
				if err := s.previewTargetAvailable(s.previewNamedTarget(node)); err != nil {
					view.Available = false
				}
			}
			ships = append(ships, view)
		}
		sort.Slice(ships, func(i, j int) bool { return ships[i].Node < ships[j].Node })
		b, err := json.Marshal(ships)
		return string(b), err
	case "delegate":
		var input struct {
			Node       string
			Task       string
			Check      string
			Completion string
			Create     bool `json:"create_node"`
		}
		decoder := json.NewDecoder(strings.NewReader(string(args)))
		decoder.DisallowUnknownFields()
		if err := decoder.Decode(&input); err != nil || decoder.Decode(new(any)) != io.EOF || !domain.ValidName(input.Node) {
			return "", errors.New("choose a configured Node and give it a task")
		}
		input.Task = strings.TrimSpace(input.Task)
		if len(input.Task) > 2000 || !utf8.ValidString(input.Task) || !strings.ContainsFunc(input.Task, func(r rune) bool { return unicode.IsLetter(r) || unicode.IsNumber(r) }) {
			return "", errors.New("give the ship a task up to 2000 UTF-8 bytes")
		}
		return s.delegateProvider(run, input.Node, input.Task, input.Check, input.Completion, input.Create)
	default:
		return "", errors.New("unknown Mothership tool")
	}
}

func (s *Service) delegateProvider(run *providerRun, node, task, check, completion string, create bool) (string, error) {
	p := s.coordinatorPreview
	ship, err := p.resolveProviderShip(node)
	if err != nil {
		return "", err
	}
	check = strings.TrimSpace(check)
	if !run.operatorInput && (create || check == "") {
		return "", errors.New("a continuation needs an existing ship and a distinct check")
	}
	if check == "" {
		check = task
	}
	if len(check) > 2000 || providerText(check, 2000) != check {
		return "", errors.New("give the ship a check up to 2000 UTF-8 bytes")
	}
	if completion != "" && completion != "review" && completion != "automatic" {
		return "", errors.New("choose review or automatic completion")
	}
	count, running := 0, len(p.native.runs)-1
	for i := len(p.events) - 1; i >= 0; i-- {
		e := p.events[i]
		if e.Sequence <= run.id {
			break
		}
		if e.Kind == "interpreted" && e.Run == run.id {
			count++
			if len(e.Targets) == 1 && e.Targets[0].Node == node {
				if e.Text == task && e.Check == check {
					return fmt.Sprintf("This turn already delegated task %d to %s.", e.Objective, node), nil
				}
				return "", errors.New("this turn has already assigned that ship")
			}
		}
	}
	if run.goal != 0 {
		root := p.findGoal(run.goal)
		if root == nil {
			return "", errors.New("goal is unavailable")
		}
		if completion != "" && completion != root.Completion {
			return "", errors.New("the completion policy has already been chosen")
		}
		completion = root.Completion
		if !run.operatorInput && p.providerCheckRepeated(run.goal, check, task) {
			return "", errors.New("this check was already tried; use a different source or ask the operator for the missing fact")
		}
	} else if run.completion != "" {
		completion = run.completion
	} else if completion == "" {
		completion = "review"
	}
	if count >= 4 || running >= 4 {
		return "", errors.New("the current delegation limit is four ship turns")
	}
	if p.workspaceRunning(ship.Workspace) {
		return "", errors.New("that workspace already has a running delegation")
	}
	id := ship.Provider
	if id == "" {
		id = run.provider
	}
	provider, ok := p.provider(id)
	if !ok {
		return "", errors.New("the ship's provider is unavailable")
	}
	if !s.names.Exists(node) {
		if !create {
			return "", errors.New("the workspace has no Node; ask the operator before creating one")
		}
		if err := s.createNodeLocked(node, ""); err != nil {
			return "", err
		}
	}
	target := s.previewNamedTarget(node)
	if err := s.previewTargetAvailable(target); err != nil {
		return "", err
	}
	goal := run.goal
	if goal == 0 {
		goal = p.revision() + 1
	}
	receipt, err := s.commitPreviewEvents(
		domainipc.PreviewEvent{Kind: "interpreted", Goal: goal, GoalText: run.goalText, Completion: completion, Cause: run.cause, Check: check, Source: "Mothership", Provider: id, Workspace: ship.Workspace, Text: task, Targets: []domainipc.PreviewTarget{target}, Run: run.id},
		domainipc.PreviewEvent{Kind: "dispatched", Goal: goal, Cause: run.cause, Source: "Mothership", Provider: id, Node: node, Run: run.id, Attempt: 1, Reply: fmt.Sprintf("I sent this to %s: %s", node, providerText(task, 220))},
	)
	if err != nil {
		return "", err
	}
	run.goal = goal
	s.launchProviderShip(receipt, target, id, 1, ship.Workspace, task, provider.Runtime)
	return fmt.Sprintf("Task %d delegated to %s.", receipt.Objective, node), nil
}
