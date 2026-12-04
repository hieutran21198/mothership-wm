package app

import (
	"errors"
	"fmt"
	"testing"
	"time"

	"mothership-wm/internal/command"
	"mothership-wm/internal/domainipc"
	"mothership-wm/services/desktopd/internal/domain"
)

func shortAgentTimers(t *testing.T) {
	t.Helper()
	tombstone, lifetime, interval := agentTombstone, requestLifetime, activityInterval
	agentTombstone, requestLifetime, activityInterval = 30*time.Millisecond, 30*time.Millisecond, 40*time.Millisecond
	t.Cleanup(func() { agentTombstone, requestLifetime, activityInterval = tombstone, lifetime, interval })
}

func connect(t *testing.T, s *Service, name string, ancestors ...int) (domainipc.AgentWelcome, uint64) {
	t.Helper()
	welcome, gen, err := s.ConnectAgent(name, "", "", ancestors, func() {})
	if err != nil {
		t.Fatal(err)
	}
	return welcome, gen
}

func drain(updates <-chan Update) []Update {
	var out []Update
	for {
		select {
		case u, ok := <-updates:
			if !ok {
				return out
			}
			out = append(out, u)
		default:
			return out
		}
	}
}

func eventually(t *testing.T, what string, ok func() bool) {
	t.Helper()
	deadline := time.Now().Add(2 * time.Second)
	for !ok() {
		if time.Now().After(deadline) {
			t.Fatalf("timed out waiting for %s", what)
		}
		time.Sleep(5 * time.Millisecond)
	}
}

func TestAgentRecordsExpireAndReconnect(t *testing.T) {
	shortAgentTimers(t)
	s := New([]domain.Node{{Name: "Dev"}}, nil, nil)
	first, gen := connect(t, s, "Codex", 900, 800)
	if err := s.AttachAgent(first.Agent.ID, "Dev"); err != nil {
		t.Fatal(err)
	}
	if _, err := s.BeginDelete("Dev", true); err == nil {
		t.Fatal("a live agent did not hold its Node")
	}

	// The same runtime keeps its identity and Node across a bridge restart.
	s.DisconnectAgent(first.Agent.ID, gen)
	again, newGen := connect(t, s, "Codex", 901, 800)
	if again.Agent.ID != first.Agent.ID || again.Agent.Node != "Dev" || again.Token == first.Token {
		t.Fatalf("reconnect %+v, first %+v", again, first)
	}
	// A late close of the replaced connection must not end the new session.
	s.DisconnectAgent(first.Agent.ID, gen)
	if err := s.AgentStatus(again.Agent.ID, newGen, domainipc.AgentWorking, "", "", domainipc.SourceAgent); err != nil {
		t.Fatal(err)
	}
	if err := s.AgentStatus(again.Agent.ID, gen, domainipc.AgentIdle, "", "", domainipc.SourceAgent); !errors.Is(err, ErrAgentGone) {
		t.Fatalf("a replaced session still reported: %v", err)
	}

	// A disconnected agent releases its Node and leaves after a while.
	s.DisconnectAgent(again.Agent.ID, newGen)
	plan, err := s.BeginDelete("Dev", false)
	if err != nil {
		t.Fatalf("a disconnected agent blocked deletion: %v", err)
	}
	s.CancelDelete(plan)
	eventually(t, "the disconnected record to expire", func() bool { return len(s.Snapshot().Agents) == 0 })
}

func TestAgentLimitKeepsLiveSessions(t *testing.T) {
	s := &Service{}
	var gens []uint64
	var ids []string
	for i := range domainipc.MaxAgents {
		w, gen := connect(t, s, fmt.Sprintf("Agent %d", i), 1000+i, 2000+i)
		ids, gens = append(ids, w.Agent.ID), append(gens, gen)
	}
	if _, _, err := s.ConnectAgent("One more", "", "", []int{1, 2}, nil); !errors.Is(err, ErrAgentLimit) {
		t.Fatalf("expected the agent limit: %v", err)
	}
	// A disconnected record makes room; a live one never does.
	s.DisconnectAgent(ids[0], gens[0])
	w, _ := connect(t, s, "One more", 3000, 3001)
	snapshot := s.Snapshot()
	if len(snapshot.Agents) != domainipc.MaxAgents || w.Agent.ID == ids[0] {
		t.Fatalf("unexpected table %+v", snapshot.Agents)
	}
	for _, a := range snapshot.Agents {
		if a.ID == ids[0] {
			t.Fatal("the disconnected record was kept over a live session")
		}
	}
}

func TestAgentStatusIsCalmAndBounded(t *testing.T) {
	shortAgentTimers(t)
	s := &Service{}
	w, gen := connect(t, s, "Codex", 900, 800)
	_, updates, stop, err := s.Subscribe()
	if err != nil {
		t.Fatal(err)
	}
	defer stop()
	id := w.Agent.ID
	if err := s.AgentStatus(id, gen, domainipc.AgentWorking, "step 0", "", domainipc.SourceAgent); err != nil {
		t.Fatal(err)
	}
	// A burst of progress lines is one later event with the latest line.
	for i := 1; i <= 500; i++ {
		if err := s.AgentStatus(id, gen, "", fmt.Sprintf("step %d", i), "", domainipc.SourceAgent); err != nil {
			t.Fatal(err)
		}
	}
	if burst := drain(updates); len(burst) != 1 || burst[0].Agent.Activity != "step 0" {
		t.Fatalf("a burst published %d events", len(burst))
	}
	eventually(t, "the latest activity", func() bool {
		for _, u := range drain(updates) {
			if u.Agent.Activity == "step 500" {
				return true
			}
		}
		return false
	})
	// Repeating the same report publishes nothing.
	if err := s.AgentStatus(id, gen, "", "step 500", "", domainipc.SourceAgent); err != nil || len(drain(updates)) != 0 {
		t.Fatalf("an unchanged report was published: %v", err)
	}
	// State flapping is refused before it can flood subscribers.
	var limited bool
	for i := range 40 {
		state := domainipc.AgentIdle
		if i%2 == 0 {
			state = domainipc.AgentCompleted
		}
		if err := s.AgentStatus(id, gen, state, "", "", domainipc.SourceAgent); errors.Is(err, ErrAgentRate) {
			limited = true
			break
		}
	}
	if published := len(drain(updates)); !limited || published > maxAgentPublishes {
		t.Fatalf("limited=%v after %d events", limited, published)
	}
	// Text is bounded and flattened before it reaches any surface.
	time.Sleep(time.Second)
	long := "line one\nline two\t" + string(make([]byte, 400))
	if err := s.AgentStatus(id, gen, domainipc.AgentWorking, long, long, domainipc.SourceAgent); err != nil {
		t.Fatal(err)
	}
	got := s.Snapshot().Agents[0]
	if len(got.Activity) > domainipc.MaxAgentActivity || len(got.Task) > domainipc.MaxAgentTask || got.Activity != "line one line two" {
		t.Fatalf("unbounded text %q / %q", got.Activity, got.Task)
	}
}

func TestOpenRequestExpiresAndTellsTheAgent(t *testing.T) {
	shortAgentTimers(t)
	s := &Service{}
	w, gen := connect(t, s, "Codex", 900, 800)
	request, err := s.OpenRequest(w.Agent.ID, gen, domainipc.AgentRequest{Kind: domainipc.RequestApproval, Title: "Deploy?"}, nil)
	if err != nil {
		t.Fatal(err)
	}
	eventually(t, "the request to expire", func() bool { return len(s.Snapshot().Requests) == 0 })
	directives, _, err := s.TakeDirectives(w.Agent.ID, w.Token)
	if err != nil || len(directives) != 1 || directives[0].Request != request || directives[0].Approved {
		t.Fatalf("unexpected expiry %+v %v", directives, err)
	}
	if _, err := s.ResolveRequest(w.Agent.ID, request, domainipc.DecisionApprove, ""); !errors.Is(err, ErrNoOpenRequest) {
		t.Fatalf("an expired request was approved: %v", err)
	}
	if got := s.Snapshot().Agents[0]; got.State != domainipc.AgentConnected {
		t.Fatalf("the agent still waits: %+v", got)
	}
}

func TestPolicyKeepsAnAgentInsideItsNodes(t *testing.T) {
	s := New([]domain.Node{{Name: "Dev"}, {Name: "Ops"}}, nil, nil)
	wm := s.Connect("s")
	s.Ready(wm, true)
	for id, node := range map[uint64]string{1: "Dev", 2: "Ops", 3: ""} {
		s.WindowAddedWithProcess(wm, id, 500+int(id), "")
		s.WindowMapping(wm, id, true)
		if node != "" {
			if _, err := s.Assign("s", id, node); err != nil {
				t.Fatal(err)
			}
		}
	}
	// The bridge's ancestor 501 owns window 1 in Dev.
	w, gen := connect(t, s, "Codex", 900, 800, 501)
	if w.Agent.Node != "Dev" || w.Agent.WindowID != 1 {
		t.Fatalf("unexpected origin %+v", w.Agent)
	}
	if err := s.CreateNodeFor(w.Agent.ID, gen, "Lab"); err != nil {
		t.Fatal(err)
	}
	if err := s.CreateNodeFor(w.Agent.ID, gen, "Ops"); err == nil {
		t.Fatal("an existing Node was handed to the agent")
	}
	for _, tc := range []struct {
		name   string
		args   []string
		node   string
		want   AgentDecision
		target string
		fails  error
	}{
		{name: "apps", args: []string{"a.desktop"}, want: AgentAllowed, target: "Dev"},
		{name: "apps", args: []string{"a.desktop"}, node: "Lab", want: AgentAllowed, target: "Lab"},
		{name: "apps", args: []string{"a.desktop"}, node: "Ops", want: AgentNeedsApproval, target: "Ops"},
		{name: "apps", args: []string{"a.desktop"}, node: "Gone", fails: ErrUnknownDomain},
		{name: "nodes launch", node: "Ops", want: AgentNeedsApproval, target: "Ops"},
		{name: "nodes launch", want: AgentAllowed, target: "Dev"},
		{name: "nodes launch", args: []string{"Dev"}, want: AgentAllowed, target: "Dev"},
		// The Node a command names decides, not the Node the call claims.
		{name: "nodes launch", args: []string{"Ops"}, node: "Dev", want: AgentNeedsApproval, target: "Ops"},
		{name: "nodes launch", args: []string{"Gone"}, fails: ErrUnknownDomain},
		{name: "nodes silent", args: []string{"notices"}, want: AgentAllowed, target: "Dev"},
		{name: "nodes silent", args: []string{"notices", "Ops"}, want: AgentNeedsApproval, target: "Ops"},
		{name: "nodes new", args: []string{"Bench"}, want: AgentAllowed},
		{name: "nodes rename", args: []string{"Lab", "Bench"}, want: AgentAllowed},
		{name: "nodes rename", args: []string{"Dev", "Bench"}, want: AgentNeedsApproval},
		{name: "nodes delete", args: []string{"Ops"}, want: AgentNeedsApproval},
		{name: "nodes delete", args: []string{"Gone"}, fails: ErrUnknownDomain},
		{name: "nodes force-delete", args: []string{"Lab"}, want: AgentNeedsApproval},
		{name: "windows move", args: []string{"Lab", "1"}, want: AgentAllowed},
		{name: "windows move", args: []string{"Ops", "1"}, want: AgentNeedsApproval},
		{name: "windows move", args: []string{"Lab", "2"}, want: AgentNeedsApproval},
		{name: "windows move", args: []string{"Lab", "3"}, want: AgentNeedsApproval},
		{name: "windows move", args: []string{"Lab", "99"}, fails: domain.ErrUnknownWindow},
		{name: "windows home", args: []string{"1"}, want: AgentAllowed},
		{name: "windows home", args: []string{"2"}, want: AgentNeedsApproval},
		{name: "windows", args: []string{"1"}, want: AgentNeedsApproval},
		{name: "home", want: AgentNeedsApproval},
		{name: "nodes connect", args: []string{"Dev"}, want: AgentNeedsApproval},
		{name: "layout", args: []string{"stage"}, want: AgentNeedsApproval, target: "Dev"},
		{name: "windows close", args: []string{"1"}, want: AgentNeedsApproval, target: "Dev"},
		{name: "systems mute", want: AgentNeedsApproval},
		{name: "systems volume", args: []string{"20"}, fails: ErrHumanOnly},
		{name: "media pause", want: AgentNeedsApproval},
		{name: "systems", fails: ErrHumanOnly},
		{name: "lock", fails: ErrHumanOnly},
		{name: "agents approve", args: []string{"codex-1"}, fails: ErrHumanOnly},
		{name: "screenshot display", fails: ErrHumanOnly},
	} {
		spec, found := command.Lookup(tc.name)
		if !found {
			t.Fatalf("no command %q", tc.name)
		}
		target, decision, err := s.CommandPolicy(w.Agent.ID, gen, spec, tc.args, tc.node)
		if !errors.Is(err, tc.fails) || (err == nil && (decision != tc.want || target != tc.target)) {
			t.Errorf("%s %v in %q = %q, %d, %v; want %q, %d, %v", tc.name, tc.args, tc.node, target, decision, err, tc.target, tc.want, tc.fails)
		}
	}
	// Every command is classified on purpose: a new one stays human-only.
	for _, spec := range command.Registry {
		if spec.Access == command.HumanOnly {
			if _, _, err := s.CommandPolicy(w.Agent.ID, gen, spec, []string{"x", "y"}, ""); !errors.Is(err, ErrHumanOnly) {
				t.Errorf("%s is human-only but passed the policy: %v", spec.Name, err)
			}
		}
	}
	// The Node cap applies to what the agent creates without asking.
	for _, name := range []string{"N2", "N3", "N4"} {
		if err := s.CreateNodeFor(w.Agent.ID, gen, name); err != nil {
			t.Fatal(err)
		}
	}
	spec, _ := command.Lookup("nodes new")
	if _, decision, err := s.CommandPolicy(w.Agent.ID, gen, spec, []string{"N5"}, ""); err != nil || decision != AgentNeedsApproval {
		t.Fatalf("the Node cap did not hold: %d %v", decision, err)
	}
}
