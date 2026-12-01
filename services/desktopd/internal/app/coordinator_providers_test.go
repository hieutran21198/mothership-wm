package app

import (
	"context"
	"encoding/json"
	"errors"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"mothership-wm/internal/domainipc"
	"mothership-wm/services/desktopd/internal/agentprovider"
	"mothership-wm/services/desktopd/internal/domain"
)

type coordinatorTestTurn struct {
	request agentprovider.Request
	ctx     context.Context
	emit    func(agentprovider.Event) error
	finish  chan error
}

type coordinatorTestProvider chan coordinatorTestTurn

func (p coordinatorTestProvider) Run(ctx context.Context, request agentprovider.Request, emit func(agentprovider.Event) error) error {
	turn := coordinatorTestTurn{request: request, ctx: ctx, emit: emit, finish: make(chan error, 1)}
	select {
	case p <- turn:
	case <-ctx.Done():
		return ctx.Err()
	}
	select {
	case err := <-turn.finish:
		return err
	case <-ctx.Done():
		if err := emit(agentprovider.Event{Kind: agentprovider.Interrupted}); err != nil {
			return err
		}
		return ctx.Err()
	}
}

func (p coordinatorTestProvider) next(t *testing.T) coordinatorTestTurn {
	t.Helper()
	select {
	case turn := <-p:
		return turn
	case <-time.After(3 * time.Second):
		t.Fatal("provider did not receive a turn")
		return coordinatorTestTurn{}
	}
}

func (turn coordinatorTestTurn) send(t *testing.T, e agentprovider.Event) {
	t.Helper()
	if err := turn.emit(e); err != nil {
		t.Fatal(err)
	}
}

func (turn coordinatorTestTurn) complete(t *testing.T, text string) {
	t.Helper()
	turn.send(t, agentprovider.Event{Kind: agentprovider.Completed, Text: text})
	turn.finish <- nil
}

func coordinatorWait(t *testing.T, s *Service, query domainipc.PreviewQuery, ready func(domainipc.PreviewView) bool) domainipc.PreviewView {
	t.Helper()
	deadline := time.Now().Add(3 * time.Second)
	for {
		view, err := s.CoordinatorPreviewView(query)
		if err != nil {
			t.Fatal(err)
		}
		if ready(view) {
			return view
		}
		if time.Now().After(deadline) {
			t.Fatalf("coordinator projection did not settle: %+v", view)
		}
		time.Sleep(time.Millisecond)
	}
}

func TestProviderSwitchKeepsHomeContinuityAndShipAttempt(t *testing.T) {
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	codex, claude := make(coordinatorTestProvider, 4), make(coordinatorTestProvider, 4)
	workspace := t.TempDir()
	journal := filepath.Join(t.TempDir(), "real.json")
	nodes := []domain.Node{{Name: "Docs", CreatedAt: 1}}
	config := CoordinatorConfig{Providers: []CoordinatorProvider{
		{PreviewProvider: domainipc.PreviewProvider{ID: "codex", Available: true}, Runtime: codex},
		{PreviewProvider: domainipc.PreviewProvider{ID: "claude", Available: true}, Runtime: claude},
	}, Ships: map[string]CoordinatorShip{"Docs": {Workspace: workspace}}}
	s := New(nodes, nil, nil)
	if err := s.UseCoordinatorProviders(ctx, journal, config); err != nil {
		t.Fatal(err)
	}
	f := &previewFixture{t: t, service: s}
	f.command(domainipc.PreviewCommand{Op: "provider", Provider: "codex", Model: "codex-native", Effort: "high"})
	message := domainipc.PreviewCommand{Op: "say", Key: "home1", Text: "Draft a guide for Docs"}
	first := f.command(message)
	if again := f.command(message); first != again {
		t.Fatalf("duplicate message: %+v vs %+v", first, again)
	}
	home := codex.next(t)
	if len(home.request.Tools) != 2 || home.request.Model != "codex-native" || home.request.SessionID != "" {
		t.Fatalf("invalid Home request %+v", home.request)
	}
	home.send(t, agentprovider.Event{Kind: agentprovider.Session, SessionID: "codex-home"})
	home.send(t, agentprovider.Event{Kind: agentprovider.Delta, Text: "I can send this."})
	coordinatorWait(t, s, domainipc.PreviewQuery{Conversation: true}, func(v domainipc.PreviewView) bool { return v.Busy && v.Streaming == "I can send this." })
	f.rejected(domainipc.PreviewCommand{Op: "provider", Provider: "claude"})
	args := json.RawMessage(`{"node":"Docs","task":"draft the guide"}`)
	if _, err := home.request.CallTool(home.ctx, "delegate", args); err != nil {
		t.Fatal(err)
	}
	if _, err := home.request.CallTool(home.ctx, "delegate", args); err != nil {
		t.Fatal(err)
	}
	ship := codex.next(t)
	if ship.request.Workspace != workspace || ship.request.CallTool != nil || ship.request.SessionID != "" {
		t.Fatalf("invalid child request %+v", ship.request)
	}
	ship.send(t, agentprovider.Event{Kind: agentprovider.Session, SessionID: "codex-docs"})
	ship.send(t, agentprovider.Event{Kind: agentprovider.Started, TurnID: "1"})
	home.complete(t, "Docs has the guide brief.")
	coordinatorWait(t, s, domainipc.PreviewQuery{Conversation: true}, func(v domainipc.PreviewView) bool { return !v.Busy })
	f.command(domainipc.PreviewCommand{Op: "provider", Provider: "claude", Model: "claude-native", Speed: "fast"})
	f.command(domainipc.PreviewCommand{Op: "say", Key: "home2", Text: "Can I continue talking here?"})
	next := claude.next(t)
	if next.request.SessionID != "" || !strings.Contains(next.request.Prompt, "Docs has the guide brief.") || next.request.Speed != "fast" {
		t.Fatalf("provider handoff missing: %+v", next.request)
	}
	next.send(t, agentprovider.Event{Kind: agentprovider.Session, SessionID: "claude-home"})
	objective := f.view(0, "").Objectives[0].ID
	approved := make(chan bool, 1)
	go func() {
		allow, _ := ship.request.Approve(ship.ctx, agentprovider.Approval{ID: "one", Summary: "Review proposed change"})
		approved <- allow
	}()
	detail := coordinatorWait(t, s, domainipc.PreviewQuery{Objective: objective, Node: "Docs"}, func(v domainipc.PreviewView) bool { return v.Pending != nil })
	a := detail.Objective.Assignments[0]
	if detail.Provider != "codex" || a.Provider != "codex" || a.Session != "codex-docs" || a.Request != detail.Pending.ID {
		t.Fatalf("ship changed provider: %+v", detail)
	}
	f.rejected(domainipc.PreviewCommand{Op: "approve", Node: "Docs", Objective: objective, Attempt: 1, Request: a.Request + 1})
	f.command(domainipc.PreviewCommand{Op: "approve", Node: "Docs", Objective: objective, Attempt: 1, Request: a.Request})
	select {
	case allow := <-approved:
		if !allow {
			t.Fatal("approval was declined")
		}
	case <-time.After(time.Second):
		t.Fatal("provider did not receive a decision")
	}
	ship.complete(t, "Guide draft is ready.")
	coordinatorWait(t, s, domainipc.PreviewQuery{Objective: objective}, func(v domainipc.PreviewView) bool { return !v.Busy })
	next.complete(t, "Yes, we can keep talking.")
	wake := claude.next(t)
	if wake.request.SessionID != "claude-home" || !strings.Contains(wake.request.Prompt, "Guide draft is ready.") {
		t.Fatalf("invalid result wake %+v", wake.request)
	}
	if _, err := wake.request.CallTool(wake.ctx, "delegate", args); err == nil {
		t.Fatal("result wake was able to delegate")
	}
	wake.complete(t, "I reviewed the guide result.")
	coordinatorWait(t, s, domainipc.PreviewQuery{Conversation: true}, func(v domainipc.PreviewView) bool { return !v.Busy })

	restored := New(nodes, nil, nil)
	if err := restored.UseCoordinatorProviders(ctx, journal, config); err != nil {
		t.Fatal(err)
	}
	f.service = restored
	if v := f.view(0, ""); v.Provider != "claude" || len(v.Objectives) != 1 {
		t.Fatalf("unexpected restored projection: %+v", v)
	}
	f.command(domainipc.PreviewCommand{Op: "provider", Provider: "codex"})
	f.command(domainipc.PreviewCommand{Op: "say", Key: "home3", Text: "What just happened?"})
	returned := codex.next(t)
	if returned.request.SessionID != "codex-home" || returned.request.Model != "codex-native" || !strings.Contains(returned.request.Prompt, "I reviewed the guide result.") {
		t.Fatalf("prior thread/preset or continuity missing: %+v", returned.request)
	}
	f.command(domainipc.PreviewCommand{Op: "stop-home"})
	coordinatorWait(t, restored, domainipc.PreviewQuery{Conversation: true}, func(v domainipc.PreviewView) bool {
		return !v.Busy && v.Messages[len(v.Messages)-1].Text == "The provider confirmed interruption."
	})
}

func TestProviderRetryResumesExactWorkspace(t *testing.T) {
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	runtime := make(coordinatorTestProvider, 4)
	config := CoordinatorConfig{Providers: []CoordinatorProvider{{PreviewProvider: domainipc.PreviewProvider{ID: "codex", Available: true}, Runtime: runtime}},
		Ships: map[string]CoordinatorShip{"Docs": {Workspace: t.TempDir()}}}
	s := New(nil, nil, nil)
	if err := s.UseCoordinatorProviders(ctx, filepath.Join(t.TempDir(), "real.json"), config); err != nil {
		t.Fatal(err)
	}
	f := &previewFixture{t: t, service: s}
	f.command(domainipc.PreviewCommand{Op: "say", Key: "home1", Text: "Create Docs and review the guide"})
	home := runtime.next(t)
	if _, err := home.request.CallTool(home.ctx, "delegate", json.RawMessage(`{"node":"Docs","task":"review guide","create_node":true}`)); err != nil {
		t.Fatal(err)
	}
	ship := runtime.next(t)
	ship.send(t, agentprovider.Event{Kind: agentprovider.Session, SessionID: "docs"})
	ship.finish <- errors.New("connection lost")
	v := coordinatorWait(t, s, domainipc.PreviewQuery{}, func(v domainipc.PreviewView) bool {
		return len(v.Objectives) == 1 && v.Objectives[0].Assignments[0].State == "Failed"
	})
	f.command(domainipc.PreviewCommand{Op: "retry", Objective: v.Objectives[0].ID, Node: "Docs", Attempt: 1})
	retry := runtime.next(t)
	if retry.request.SessionID != "docs" || retry.request.Workspace != ship.request.Workspace {
		t.Fatalf("retry escaped the original provider session: %+v", retry.request)
	}
	f.command(domainipc.PreviewCommand{Op: "cancel", Objective: v.Objectives[0].ID, Node: "Docs", Attempt: 2})
	coordinatorWait(t, s, domainipc.PreviewQuery{Objective: v.Objectives[0].ID}, func(v domainipc.PreviewView) bool {
		return !v.Busy && v.Objective.Assignments[0].State == "Interrupted"
	})
	home.complete(t, "The task was dispatched.")
	wake := runtime.next(t)
	wake.complete(t, "The provider stopped Docs after a retry.")
	coordinatorWait(t, s, domainipc.PreviewQuery{}, func(v domainipc.PreviewView) bool { return !v.Busy })
}
