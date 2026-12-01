package app

import (
	"context"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"slices"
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
	if len(home.request.Tools) != 4 || home.request.Model != "codex-native" || home.request.SessionID != "" {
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

func newProviderGoalFixture(t *testing.T) (*previewFixture, coordinatorTestProvider, CoordinatorConfig, string) {
	t.Helper()
	ctx, cancel := context.WithCancel(context.Background())
	t.Cleanup(cancel)
	runtime := make(coordinatorTestProvider, 8)
	config := CoordinatorConfig{
		Providers: []CoordinatorProvider{{PreviewProvider: domainipc.PreviewProvider{ID: "codex", Available: true}, Runtime: runtime}},
		Ships:     map[string]CoordinatorShip{"Docs": {Workspace: t.TempDir()}, "QA": {Workspace: t.TempDir()}},
	}
	journal := filepath.Join(t.TempDir(), "journal.json")
	s := New([]domain.Node{{Name: "Docs", CreatedAt: 1}, {Name: "QA", CreatedAt: 2}}, nil, nil)
	if err := s.UseCoordinatorProviders(ctx, journal, config); err != nil {
		t.Fatal(err)
	}
	return &previewFixture{t: t, service: s}, runtime, config, journal
}

func (turn coordinatorTestTurn) tool(t *testing.T, name, args string, wantSuccess bool) {
	t.Helper()
	_, err := turn.request.CallTool(turn.ctx, name, json.RawMessage(args))
	if (err == nil) != wantSuccess {
		t.Fatalf("%s(%s) error = %v; wanted success %t", name, args, err, wantSuccess)
	}
}

func TestProviderGoalSharesReportsAndScopesFollowup(t *testing.T) {
	f, runtime, _, _ := newProviderGoalFixture(t)
	const intent = "Publish a local draft after checking its references"
	f.command(domainipc.PreviewCommand{Op: "say", Key: "start", Text: intent, Completion: "automatic"})
	home := runtime.next(t)
	home.tool(t, "delegate", `{"node":"Docs","task":"write the draft","check":"original references","completion":"review"}`, true)
	docs := runtime.next(t)
	home.tool(t, "delegate", `{"node":"QA","task":"check references","check":"reference index"}`, true)
	qa := runtime.next(t)
	home.complete(t, "Both ships started.")
	v := f.view(0, "")
	goal := v.Objectives[0].Goal
	if goal == 0 || len(v.Objectives) != 2 || v.Objectives[1].Goal != goal {
		t.Fatalf("split goal: %+v", v.Objectives)
	}
	gv, err := f.service.CoordinatorPreviewView(domainipc.PreviewQuery{Goal: goal})
	if err != nil || gv.Goal.Text != intent || gv.Goal.Completion != "automatic" {
		t.Fatalf("operator policy lost: %+v, %v", gv, err)
	}
	docs.complete(t, "Draft expected in draft.md.\nArtifact: draft.md")
	first := runtime.next(t)
	first.tool(t, "settle_goal", `{"status":"ready","evidence":"draft.md"}`, false)
	qa.complete(t, "One stale reference in draft.md.")
	coordinatorWait(t, f.service, domainipc.PreviewQuery{Goal: goal}, func(v domainipc.PreviewView) bool {
		for _, o := range v.Objectives {
			if o.Assignments[0].State != "Result returned" {
				return false
			}
		}
		return true
	})
	first.tool(t, "delegate", `{"node":"Docs","task":"dispatch from old report","check":"use old result"}`, false)
	first.complete(t, "QA has now finished.")
	second := runtime.next(t)
	if !strings.Contains(second.request.Prompt, intent) || !strings.Contains(second.request.Prompt, "One stale reference") {
		t.Fatal(second.request.Prompt)
	}
	if !strings.Contains(second.request.Prompt, "Unavailable in the ship workspace") {
		t.Fatal(second.request.Prompt)
	}
	second.tool(t, "settle_goal", `{"status":"ready","evidence":"draft.md exists according to Docs"}`, false)
	second.tool(t, "delegate", `{"node":"Docs","task":"review the index again","check":" Reference   INDEX "}`, false)
	second.tool(t, "delegate", `{"node":"Docs","task":"fix the stale reference","check":"compare corrected link to source"}`, true)
	fix := runtime.next(t)
	second.tool(t, "delegate", `{"node":"Docs","task":"fix the stale reference","check":"compare corrected link to source"}`, true)
	second.complete(t, "I sent Docs the correction.")
	if err := os.WriteFile(filepath.Join(fix.request.Workspace, "draft.md"), []byte("Verified local draft."), 0600); err != nil {
		t.Fatal(err)
	}
	fix.complete(t, "draft.md now matches the published index.\nArtifact: draft.md")
	final := runtime.next(t)
	if !strings.Contains(final.request.Prompt, "Verified local draft.") {
		t.Fatal(final.request.Prompt)
	}
	final.tool(t, "settle_goal", `{"status":"ready","evidence":"draft.md matches the index; QA reported one issue, Docs corrected it."}`, true)
	final.tool(t, "delegate", `{"node":"QA","task":"start another task","check":"unrelated activity"}`, false)
	final.complete(t, "Ready.")
	coordinatorWait(t, f.service, domainipc.PreviewQuery{}, func(v domainipc.PreviewView) bool { return !v.Busy })
	result, err := f.service.CoordinatorPreviewView(domainipc.PreviewQuery{Goal: goal})
	if err != nil || result.Goal.State != previewCompleted || len(result.Objectives) != 3 {
		t.Fatalf("unexpected completion: %+v, %v", result, err)
	}
}

func TestProviderGoalResumesQueuedOperatorInputOnce(t *testing.T) {
	f, runtime, config, journal := newProviderGoalFixture(t)
	f.command(domainipc.PreviewCommand{Op: "say", Key: "first", Text: "Prepare a brief"})
	home := runtime.next(t)
	const task = `{"node":"Docs","task":"inspect release files","check":"release notes"}`
	home.tool(t, "delegate", task, true)
	ship := runtime.next(t)
	home.complete(t, "Checking.")
	ship.complete(t, "Could not locate release notes.")
	review := runtime.next(t)
	review.complete(t, "I could not verify the notes.") // No terminal tool call.
	goal := f.view(0, "").Objectives[0].Goal
	q := domainipc.PreviewQuery{Goal: goal}
	blocked := coordinatorWait(t, f.service, q, func(v domainipc.PreviewView) bool { return v.Goal.State == goalInput })
	if !strings.Contains(blocked.Goal.Evidence, "verify the notes") {
		t.Fatal(blocked.Goal.Evidence)
	}
	f.command(domainipc.PreviewCommand{Op: "say", Key: "other", Text: "What time is it?"})
	other := runtime.next(t)
	answer := domainipc.PreviewCommand{Op: "goal.answer", Objective: goal, Request: blocked.Goal.Revision, Text: "Look under releases/current."}
	accepted := f.command(answer)
	if replay := f.command(answer); replay != accepted {
		t.Fatalf("duplicate answer: %+v != %+v", replay, accepted)
	}
	// Restore a snapshot where Home was busy with a different request and this
	// operator answer was durably queued but not yet consumed.
	data, err := os.ReadFile(journal)
	if err != nil {
		t.Fatal(err)
	}
	copyJournal := filepath.Join(t.TempDir(), "journal.json")
	if err := os.WriteFile(copyJournal, data, 0600); err != nil {
		t.Fatal(err)
	}
	restoredRuntime := make(coordinatorTestProvider, 4)
	config.Providers = slices.Clone(config.Providers)
	config.Providers[0].Runtime = restoredRuntime
	restored := New([]domain.Node{{Name: "Docs", CreatedAt: 1}, {Name: "QA", CreatedAt: 2}}, nil, nil)
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	if err := restored.UseCoordinatorProviders(ctx, copyJournal, config); err != nil {
		t.Fatal(err)
	}
	resumed := restoredRuntime.next(t)
	if !strings.Contains(resumed.request.Prompt, answer.Text) {
		t.Fatal(resumed.request.Prompt)
	}
	resumed.tool(t, "delegate", task, true)
	rerun := restoredRuntime.next(t)
	resumed.complete(t, "Checking the path you supplied.")
	rerun.complete(t, "Found releases/current/notes.md.")
	last := restoredRuntime.next(t)
	last.tool(t, "settle_goal", `{"status":"ready","evidence":"releases/current/notes.md"}`, true)
	last.complete(t, "Please review the notes.")
	coordinatorWait(t, restored, q, func(v domainipc.PreviewView) bool { return v.Goal.State == goalReview })
	other.complete(t, "It is afternoon.")
	also := runtime.next(t)
	also.tool(t, "settle_goal", `{"status":"blocked","evidence":"Read the old draft and release notes.","question":"Which release branch should I use?"}`, true)
	also.complete(t, "Waiting.")
	coordinatorWait(t, f.service, q, func(v domainipc.PreviewView) bool { return v.Goal.State == goalInput })
}

func TestProviderGoalUpgradesReviewToolsWithoutReplacingOldCodexChat(t *testing.T) {
	f, runtime, _, _ := newProviderGoalFixture(t)
	// Existing journals bound Home sessions before ToolVersion was recorded.
	s := f.service
	s.mu.Lock()
	_, err := s.commitPreviewEvent(domainipc.PreviewEvent{Kind: "native.home.session", Provider: "codex", Session: "old-chat", Workspace: s.coordinatorPreview.native.home})
	s.mu.Unlock()
	if err != nil {
		t.Fatal(err)
	}
	f.command(domainipc.PreviewCommand{Op: "say", Key: "prepare", Text: "Prepare the release notes"})
	old := runtime.next(t)
	if old.request.SessionID != "old-chat" {
		t.Fatal("lost the original Home session")
	}
	old.tool(t, "delegate", `{"node":"Docs","task":"write notes"}`, true)
	ship := runtime.next(t)
	old.complete(t, "The ship is working.")
	ship.complete(t, "First draft is ready.")
	fresh := runtime.next(t)
	if fresh.request.SessionID != "" || len(fresh.request.Tools) != 4 {
		t.Fatal("evaluation reused outdated tools")
	}
	fresh.send(t, agentprovider.Event{Kind: agentprovider.Session, SessionID: "new-review"})
	fresh.tool(t, "settle_goal", `{"status":"ready","evidence":"first draft is ready"}`, true)
	fresh.complete(t, "Please review the first draft.")
	coordinatorWait(t, s, domainipc.PreviewQuery{}, func(v domainipc.PreviewView) bool { return !v.Busy })
	goal := f.view(0, "").Objectives[0].Goal
	gv, err := s.CoordinatorPreviewView(domainipc.PreviewQuery{Goal: goal})
	if err != nil {
		t.Fatal(err)
	}
	f.command(domainipc.PreviewCommand{Op: "goal.revise", Objective: goal, Request: gv.Goal.Revision, Text: "Revise the final paragraph."})
	revise := runtime.next(t)
	if revise.request.SessionID != "new-review" {
		t.Fatal("failed to reuse the goal evaluation session")
	}
	revise.tool(t, "settle_goal", `{"status":"ready","evidence":"The older draft already covered this."}`, false)
	revise.tool(t, "settle_goal", `{"status":"blocked","evidence":"Read the final paragraph.","question":"Which version should replace it?"}`, true)
	revise.complete(t, "Which version?")
	coordinatorWait(t, s, domainipc.PreviewQuery{}, func(v domainipc.PreviewView) bool { return !v.Busy })
	f.command(domainipc.PreviewCommand{Op: "say", Key: "again", Text: "What happened to the release notes?"})
	next := runtime.next(t)
	if next.request.SessionID != "old-chat" || !strings.Contains(next.request.Prompt, "Which version?") {
		t.Fatalf("historical chat continuity missing: %+v", next.request)
	}
	next.complete(t, "The release notes need a decision.")
	coordinatorWait(t, s, domainipc.PreviewQuery{}, func(v domainipc.PreviewView) bool { return !v.Busy })
}

func TestProviderReadsCurrentFleetAndScopesGoalReview(t *testing.T) {
	f, runtime, _, _ := newProviderGoalFixture(t)
	inspect := func(turn coordinatorTestTurn, goal uint64) providerWorkPage {
		t.Helper()
		args, _ := json.Marshal(map[string]uint64{"goal": goal})
		if goal == 0 {
			args = []byte("{}")
		}
		wire, err := turn.request.CallTool(turn.ctx, "get_work", args)
		if err != nil {
			t.Fatal(err)
		}
		if len(wire) >= domainipc.MaxPacket || strings.Contains(wire, "unrelated-file-content") {
			t.Fatal("work query leaked file contents or exceeded the packet limit")
		}
		var page providerWorkPage
		if err := json.Unmarshal([]byte(wire), &page); err != nil {
			t.Fatal(err)
		}
		return page
	}
	f.command(domainipc.PreviewCommand{Op: "say", Key: "one", Text: "Write a draft"})
	one := runtime.next(t)
	one.tool(t, "delegate", `{"node":"Docs","task":"write the draft"}`, true)
	docs := runtime.next(t)
	id := f.view(0, "").Objectives[0].Goal
	one.complete(t, "Docs is working.")
	coordinatorWait(t, f.service, domainipc.PreviewQuery{}, func(v domainipc.PreviewView) bool { return !v.Busy })
	f.command(domainipc.PreviewCommand{Op: "say", Key: "two", Text: "Check a different release"})
	two := runtime.next(t)
	two.tool(t, "delegate", `{"node":"QA","task":"check QA release"}`, true)
	qa := runtime.next(t)
	otherID := f.view(0, "").Objectives[0].Goal
	decision := make(chan bool, 1)
	go func() {
		ok, _ := docs.request.Approve(docs.ctx, agentprovider.Approval{ID: "1", Summary: "Allow editing draft.md?"})
		decision <- ok
	}()
	await := coordinatorWait(t, f.service, domainipc.PreviewQuery{Objective: id, Node: "Docs"}, func(v domainipc.PreviewView) bool { return v.Pending != nil })
	list := inspect(two, 0)
	if len(list.Goals) != 2 {
		t.Fatalf("missing open goals: %+v", list)
	}
	detail := inspect(two, id)
	a := detail.Tasks[0].Assignments[0]
	if a.State != "Needs approval" || a.Question != "Allow editing draft.md?" || a.Request != await.Pending.ID {
		t.Fatalf("wrong approval: %+v", detail)
	}
	if list.Goals[1].Approvals[0].Request != a.Request {
		t.Fatalf("fleet did not report blocked work: %+v", list.Goals)
	}
	f.command(domainipc.PreviewCommand{Op: "approve", Objective: id, Node: "Docs", Attempt: a.Attempt, Request: a.Request})
	if !<-decision {
		t.Fatal("approval lost")
	}
	if err := os.WriteFile(filepath.Join(docs.request.Workspace, "draft.md"), []byte("unrelated-file-content"), 0600); err != nil {
		t.Fatal(err)
	}
	docs.complete(t, "Draft ready.\nArtifact: draft.md")
	coordinatorWait(t, f.service, domainipc.PreviewQuery{Objective: id}, func(v domainipc.PreviewView) bool { return !v.Busy })
	detail = inspect(two, id)
	files := detail.Tasks[0].Assignments[0].Artifacts
	if len(files) != 1 || files[0].Status != "Captured text" || files[0].Excerpt != "" || files[0].Digest == "" {
		t.Fatalf("wrong output evidence: %+v", files)
	}
	two.complete(t, "QA started. Docs returned its draft.")
	wake := runtime.next(t)
	only := inspect(wake, 0)
	if only.Goal == nil || only.Goal.ID != id || len(only.Goals) != 0 {
		t.Fatalf("cross-goal data in automatic turn: %+v", only)
	}
	cross, _ := json.Marshal(map[string]uint64{"goal": otherID})
	wake.tool(t, "get_work", string(cross), false)
	wake.tool(t, "settle_goal", `{"status":"ready","evidence":"draft.md captured"}`, true)
	wake.complete(t, "Ready.")
	qa.complete(t, "QA is complete.")
	final := runtime.next(t)
	final.tool(t, "settle_goal", `{"status":"ready","evidence":"QA returned its check"}`, true)
	final.complete(t, "QA is ready for review.")
	coordinatorWait(t, f.service, domainipc.PreviewQuery{}, func(v domainipc.PreviewView) bool { return !v.Busy })
}
