package main

import (
	"encoding/json"
	"slices"
	"strings"
	"testing"

	"mothership-wm/internal/domainipc"
)

func agentEvent(t *testing.T, s *domainipc.Snapshot, kind string, body any) (domainipc.Snapshot, domainipc.Event) {
	t.Helper()
	raw, _ := json.Marshal(body)
	before := domainipc.Snapshot{Agents: slices.Clone(s.Agents), Requests: slices.Clone(s.Requests)}
	e := domainipc.Event{Revision: s.Revision + 1, Event: kind, Body: raw}
	if err := reduce(s, e); err != nil {
		t.Fatal(err)
	}
	return before, e
}

func TestAgentNoticesTellOnlyWhatTheHumanNeeds(t *testing.T) {
	s := domainipc.Snapshot{Domains: []string{"Dev"}}
	codex := domainipc.Agent{ID: "codex-1", Name: "Codex", Node: "Dev", State: domainipc.AgentConnected, Source: domainipc.SourceMothership}
	tell := func(kind string, body any) []agentNotice {
		t.Helper()
		before, e := agentEvent(t, &s, kind, body)
		return agentNotices(before, s, e)
	}
	if got := tell(domainipc.AgentUpdatedEvent, codex); len(got) != 1 || got[0].source != "Dev" || got[0].app != "Codex" ||
		got[0].title != "Connected" || got[0].request {
		t.Fatalf("arrival %+v", got)
	}
	// Progress while working is quiet.
	codex.State, codex.Source, codex.Activity = domainipc.AgentWorking, domainipc.SourceAgent, "Running tests"
	if got := tell(domainipc.AgentUpdatedEvent, codex); got != nil {
		t.Fatalf("working told %+v", got)
	}
	codex.Activity = "Reading the failure"
	if got := tell(domainipc.AgentUpdatedEvent, codex); got != nil {
		t.Fatalf("progress told %+v", got)
	}
	// A request is addressed to the human and names how to answer it.
	codex.State, codex.Source = domainipc.AgentWaitingApproval, domainipc.SourceMothership
	request := domainipc.AgentRequest{ID: 4, Agent: "codex-1", Kind: domainipc.RequestApproval, Title: "Run nodes connect Dev",
		Detail: "Connect to a named Node", Command: "nodes connect Dev", State: domainipc.RequestOpen}
	got := tell(domainipc.RequestUpdatedEvent, request)
	if len(got) != 1 || !got[0].request || got[0].title != request.Title ||
		!strings.Contains(got[0].body, "/agents approve codex-1") || !strings.Contains(got[0].body, "/agents deny codex-1") {
		t.Fatalf("request %+v", got)
	}
	if got := tell(domainipc.AgentUpdatedEvent, codex); got != nil {
		t.Fatalf("the request's state change told twice: %+v", got)
	}
	if nodes := agentAttentionNodes(s); !slices.Equal(nodes, []string{"Dev"}) {
		t.Fatalf("attention %v", nodes)
	}
	if rows := agentRows(s, "agents approve"); len(rows) != 1 || rows[0].id != "codex-1" ||
		rows[0].note != "Codex · Dev · Needs approval · Run nodes connect Dev" {
		t.Fatalf("approve rows %+v", rows)
	}
	if rows := agentRows(s, "agents answer"); rows != nil {
		t.Fatalf("an approval is not answered with text: %+v", rows)
	}
	// Settling a request tells nothing; the agent's outcome does.
	request.State = domainipc.RequestApproved
	if got := tell(domainipc.RequestUpdatedEvent, request); got != nil || len(s.Requests) != 0 {
		t.Fatalf("settled request %+v %+v", got, s.Requests)
	}
	codex.State, codex.Source, codex.Activity = domainipc.AgentCompleted, domainipc.SourceAgent, "3 tests fixed"
	if got := tell(domainipc.AgentUpdatedEvent, codex); len(got) != 1 || got[0].title != "Completed" || got[0].body != "3 tests fixed" {
		t.Fatalf("outcome %+v", got)
	}
	if nodes := agentAttentionNodes(s); nodes != nil {
		t.Fatalf("attention stayed %v", nodes)
	}
	// The runtime waiting in its own window is told once, as the runtime's word.
	claude := domainipc.Agent{ID: "claude-code-1", Name: "Claude Code", State: domainipc.AgentWorking, Source: domainipc.SourceAgent}
	if got := tell(domainipc.AgentUpdatedEvent, claude); len(got) != 1 || got[0].source != noticeHome {
		t.Fatalf("an agent without a Node reports on Home: %+v", got)
	}
	claude.State, claude.Source, claude.Activity = domainipc.AgentWaitingInput, domainipc.SourceRuntime, "Needs permission: Bash"
	if got := tell(domainipc.AgentUpdatedEvent, claude); len(got) != 1 || got[0].title != "Needs your input" || got[0].request {
		t.Fatalf("runtime wait %+v", got)
	}
	if nodes := agentAttentionNodes(s); nodes != nil {
		t.Fatalf("an agent without a Node marks no ship: %v", nodes)
	}
	// A renamed Node carries its agent; a removed agent takes its request.
	before, e := agentEvent(t, &s, domainipc.DomainRenamedEvent, domainipc.RenameBody{Domain: "Dev", Name: "Backend"})
	if got := agentNotices(before, s, e); got != nil || s.Agents[0].Node != "Backend" {
		t.Fatalf("rename %+v %+v", got, s.Agents[0])
	}
	codex.Node, codex.State = "Backend", domainipc.AgentDisconnected
	if got := tell(domainipc.AgentUpdatedEvent, codex); len(got) != 1 || got[0].title != "Disconnected" || got[0].source != "Backend" {
		t.Fatalf("disconnect %+v", got)
	}
	if rows := agentRows(s, "agents tell"); len(rows) != 1 || rows[0].id != "claude-code-1" {
		t.Fatalf("a disconnected agent cannot be told: %+v", rows)
	}
	if rows := agentRows(s, "agents disconnect"); len(rows) != 2 {
		t.Fatalf("both records can be dismissed: %+v", rows)
	}
	if got := tell(domainipc.AgentRemovedEvent, domainipc.AgentRef{Agent: "codex-1"}); got != nil || len(s.Agents) != 1 {
		t.Fatalf("removal %+v %+v", got, s.Agents)
	}
}
