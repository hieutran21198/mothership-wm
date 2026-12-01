package unixapi

import (
	"encoding/json"
	"fmt"
	"net"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"mothership-wm/internal/domainipc"
	"mothership-wm/services/desktopd/internal/app"
)

// processes stands in for the kernel's view of who is calling. Each test
// request is answered before the next one is sent, so one current peer is enough.
type processes struct {
	peer    atomic.Int64
	mu      sync.Mutex
	parents map[int]int
	shells  map[int]bool
}

// The process hooks are replaced once, before any server runs, and then
// read the test's current fake. Tests without one see the real kernel.
var currentProcesses atomic.Pointer[processes]

func init() {
	// A Panel that never answers is part of one test; do not wait five seconds for it.
	shellTimeout = 150 * time.Millisecond
	realPeer, realParent, realShell := peerProcess, processParent, trustedShell
	peerProcess = func(c *net.UnixConn) int {
		if p := currentProcesses.Load(); p != nil {
			return int(p.peer.Load())
		}
		return realPeer(c)
	}
	processParent = func(pid int) int {
		p := currentProcesses.Load()
		if p == nil {
			return realParent(pid)
		}
		p.mu.Lock()
		defer p.mu.Unlock()
		return p.parents[pid]
	}
	trustedShell = func(pid int) bool {
		p := currentProcesses.Load()
		if p == nil {
			return realShell(pid)
		}
		p.mu.Lock()
		defer p.mu.Unlock()
		return p.shells[pid]
	}
}

func fakeProcesses(t *testing.T) *processes {
	t.Helper()
	p := &processes{parents: map[int]int{}, shells: map[int]bool{}}
	p.as(human)
	currentProcesses.Store(p)
	t.Cleanup(func() { currentProcesses.Store(nil) })
	return p
}

// as makes the following connections come from pid.
func (p *processes) as(pid int) { p.peer.Store(int64(pid)) }

func (p *processes) tree(chain ...int) {
	p.mu.Lock()
	defer p.mu.Unlock()
	for i := 0; i+1 < len(chain); i++ {
		p.parents[chain[i]] = chain[i+1]
	}
}

// A terminal (500) runs a shell (700) that runs the runtime (800), which
// starts the bridge (900) and its own tools (950). The Panel is 300.
const (
	human, panel, terminal, userShell, runtimePID, bridge, tool = 100, 300, 500, 700, 800, 900, 950
)

type agentConn struct {
	t       *testing.T
	c       *net.UnixConn
	next    uint64
	welcome domainipc.AgentWelcome
}

func (s testServer) agent(p *processes, name, runtime string) *agentConn {
	s.t.Helper()
	p.tree(bridge, runtimePID, userShell, terminal, panel)
	p.tree(tool, runtimePID)
	p.as(bridge)
	body, _ := json.Marshal(domainipc.AgentConnectBody{Name: name, Runtime: runtime})
	c := s.request(1, domainipc.AgentConnectMethod, string(body))
	a := &agentConn{t: s.t, c: c, next: 1}
	a.welcome = decode[domainipc.AgentWelcome](s.t, success(s.t, c, 1))
	p.as(human)
	return a
}

func (a *agentConn) call(method, body string) domainipc.Response {
	a.t.Helper()
	a.next++
	_ = a.c.SetReadDeadline(time.Now().Add(domainipc.Timeout))
	if err := domainipc.WriteJSON(a.c, domainipc.Request{ID: a.next, Method: method, Body: json.RawMessage(body)}); err != nil {
		a.t.Fatal(err)
	}
	return reply(a.t, a.c, a.next)
}

func (a *agentConn) ok(method, body string) []byte {
	a.t.Helper()
	r := a.call(method, body)
	if r.Error != nil {
		a.t.Fatalf("%s %s failed: %+v", method, body, r.Error)
	}
	return r.Body
}

func (a *agentConn) run(body string) domainipc.CommandsRunResult {
	a.t.Helper()
	return decode[domainipc.CommandsRunResult](a.t, a.ok(domainipc.CommandsRunMethod, body))
}

func (a *agentConn) refused(method, body, code string) {
	a.t.Helper()
	if r := a.call(method, body); r.Error == nil || r.Error.Code != code {
		a.t.Fatalf("%s %s = %+v, want %s", method, body, r, code)
	}
}

func (s testServer) wait(a *agentConn) []domainipc.Directive {
	s.t.Helper()
	body, _ := json.Marshal(domainipc.AgentWaitBody{Agent: a.welcome.Agent.ID, Token: a.welcome.Token, TimeoutMS: 2000})
	return decode[domainipc.AgentDirectives](s.t, success(s.t, s.request(9, domainipc.AgentWaitMethod, string(body)), 9)).Directives
}

func (s testServer) snapshot() domainipc.Snapshot {
	s.t.Helper()
	return decode[domainipc.Snapshot](s.t, success(s.t, s.request(8, "snapshot", "{}"), 8))
}

func (s testServer) refused(method, body, code string) domainipc.Failure {
	s.t.Helper()
	r := reply(s.t, s.request(7, method, body), 7)
	if r.Error == nil || r.Error.Code != code {
		s.t.Fatalf("%s %s = %+v, want %s", method, body, r, code)
	}
	return *r.Error
}

func (s testServer) ok(method, body string) {
	s.t.Helper()
	success(s.t, s.request(6, method, body), 6)
}

// window adds one mapped window owned by pid to a Node and waits until
// desktopd has seen it; WM packets and client requests use different sockets.
func (s testServer) window(wm *net.UnixConn, id uint64, pid int, node string) {
	s.t.Helper()
	send(s.t, wm, fmt.Sprintf("new %d %d", id, pid))
	send(s.t, wm, fmt.Sprintf("map %d", id))
	deadline := time.Now().Add(domainipc.Timeout)
	for mapped := false; !mapped; {
		for _, w := range s.snapshot().Windows {
			mapped = mapped || (w.ID == id && w.Mapped)
		}
		if time.Now().After(deadline) {
			s.t.Fatalf("window %d never appeared", id)
		}
	}
	s.ok("assign", fmt.Sprintf(`{"domain":%q,"window_id":%d,"session":%q}`, node, id, sessionID))
}

func TestAgentAppearsInTheNodeOfItsWindow(t *testing.T) {
	s := newTestServer(t)
	p := fakeProcesses(t)
	wm := s.register()
	send(t, wm, "ready")
	s.ok("create", `{"domain":"Dev"}`)
	s.window(wm, 7, terminal, "Dev")
	sub := s.request(101, "subscribe", "{}")
	before := decode[domainipc.Snapshot](t, success(t, sub, 101))

	a := s.agent(p, "Codex", "codex")
	got := a.welcome.Agent
	if got.ID != "codex-1" || got.Node != "Dev" || got.WindowID != 7 || got.PID != bridge ||
		got.State != domainipc.AgentConnected || got.Source != domainipc.SourceMothership || a.welcome.Session != sessionID {
		t.Fatalf("unexpected welcome %+v", a.welcome)
	}
	event := decode[domainipc.Agent](t, next(t, sub, before.Revision+1, app.AgentUpdated))
	if event != got {
		t.Fatalf("event %+v, welcome %+v", event, got)
	}
	a.ok(domainipc.AgentStatusMethod, `{"state":"working","activity":"Running tests","task":"Fix the flaky test"}`)
	working := decode[domainipc.Agent](t, next(t, sub, before.Revision+2, app.AgentUpdated))
	if working.State != domainipc.AgentWorking || working.Source != domainipc.SourceAgent ||
		working.Activity != "Running tests" || working.Task != "Fix the flaky test" {
		t.Fatalf("unexpected status %+v", working)
	}
	a.refused(domainipc.AgentStatusMethod, `{"state":"waiting_approval"}`, "rejected")
	a.refused(domainipc.AgentStatusMethod, `{"state":"disconnected"}`, "rejected")

	// A lifecycle hook of the same runtime reports as the runtime, not the agent.
	p.as(tool)
	s.ok(domainipc.AgentReportMethod, `{"state":"waiting_input","activity":"Needs permission: Bash"}`)
	hooked := decode[domainipc.Agent](t, next(t, sub, before.Revision+3, app.AgentUpdated))
	if hooked.State != domainipc.AgentWaitingInput || hooked.Source != domainipc.SourceRuntime {
		t.Fatalf("unexpected hook report %+v", hooked)
	}
	p.as(human)
	s.refused(domainipc.AgentReportMethod, `{"state":"idle"}`, "unknown_agent")

	if state := s.snapshot(); len(state.Agents) != 1 || state.Agents[0] != hooked {
		t.Fatalf("snapshot agents %+v", state.Agents)
	}
	// The session ends with its connection; the record stays as disconnected.
	a.c.Close()
	gone := decode[domainipc.Agent](t, next(t, sub, before.Revision+4, app.AgentUpdated))
	if gone.State != domainipc.AgentDisconnected || gone.Source != domainipc.SourceMothership || gone.Node != "Dev" || gone.PID != 0 {
		t.Fatalf("unexpected disconnect %+v", gone)
	}
	s.ok(domainipc.AgentsDisconnectMethod, `{"agent":"codex-1"}`)
	if removed := decode[domainipc.AgentRef](t, next(t, sub, before.Revision+5, app.AgentRemoved)); removed.Agent != "codex-1" {
		t.Fatal(removed)
	}
}

func TestAgentCommandsFollowThePolicy(t *testing.T) {
	s := newTestServer(t)
	p := fakeProcesses(t)
	wm := s.register()
	send(t, wm, "ready")
	s.ok("create", `{"domain":"Ops"}`)
	a := s.agent(p, "Codex", "codex")
	id := a.welcome.Agent.ID
	if a.welcome.Agent.Node != "" {
		t.Fatalf("an agent outside every window has no Node: %+v", a.welcome.Agent)
	}

	list := decode[domainipc.CommandsList](t, a.ok(domainipc.CommandsListMethod, "{}"))
	seen := map[string]domainipc.CommandInfo{}
	for _, c := range list.Commands {
		seen[c.Name] = c
	}
	if list.Next != 0 || seen["nodes new"].Access != "fleet" || !seen["nodes connect"].Approval ||
		seen["apps"].Access != "node" || seen["apps"].Approval {
		t.Fatalf("unexpected command list %+v", list)
	}
	for _, name := range []string{"systems", "agents approve", "lock", "screenshot", "notifications clear"} {
		if _, listed := seen[name]; listed {
			t.Errorf("%q is for the human only", name)
		}
	}

	a.refused(domainipc.CommandsRunMethod, `{"name":"systems"}`, "forbidden")
	a.refused(domainipc.CommandsRunMethod, `{"name":"agents approve","args":["codex-1"]}`, "forbidden")
	a.refused(domainipc.CommandsRunMethod, `{"name":"replace-panel"}`, "unknown_command")
	a.refused(domainipc.CommandsRunMethod, `{"name":"nodes new","args":["Bad+Name"]}`, "invalid_args")
	a.refused(domainipc.CommandsRunMethod, `{"name":"node layout","args":["stage"]}`, "rejected")
	a.refused(domainipc.CommandsRunMethod, `{"name":"nodes new","args":["Ops"]}`, "rejected")

	// Its own Node: created and attached without asking.
	if r := a.run(`{"name":"nodes new","args":["Lab"]}`); r.Status != domainipc.RunDone {
		t.Fatal(r)
	}
	if r := decode[domainipc.CommandsRunResult](t, a.ok(domainipc.AgentAttachMethod, `{"node":"Lab"}`)); r.Status != domainipc.RunDone {
		t.Fatal(r)
	}
	// A Node it did not create needs the human.
	attach := decode[domainipc.CommandsRunResult](t, a.ok(domainipc.AgentAttachMethod, `{"node":"Ops"}`))
	if attach.Status != domainipc.RunApprovalPending || attach.Request == 0 {
		t.Fatal(attach)
	}
	state := s.snapshot()
	if len(state.Requests) != 1 || state.Requests[0].Kind != domainipc.RequestApproval || state.Requests[0].Agent != id ||
		state.Agents[0].State != domainipc.AgentWaitingApproval || state.Agents[0].Source != domainipc.SourceMothership || state.Agents[0].Node != "Lab" {
		t.Fatalf("unexpected pending attach %+v", state)
	}
	s.ok(domainipc.AgentsResolveMethod, `{"agent":"`+id+`","decision":"deny","text":"Stay in Lab"}`)
	if d := s.wait(a); len(d) != 1 || d[0].Kind != domainipc.DirectiveApproval || d[0].Approved || d[0].Text != "Stay in Lab" || d[0].Request != attach.Request {
		t.Fatalf("unexpected denial %+v", d)
	}
	if state = s.snapshot(); len(state.Requests) != 0 || state.Agents[0].Node != "Lab" || state.Agents[0].State != domainipc.AgentConnected {
		t.Fatalf("denial changed the agent %+v", state)
	}

	// Changing what the human sees always waits for approval, and the
	// approved command is the one that runs.
	pending := a.run(`{"name":"nodes connect","args":["Lab"]}`)
	if pending.Status != domainipc.RunApprovalPending {
		t.Fatal(pending)
	}
	if state = s.snapshot(); state.Requests[0].Command != "nodes connect Lab" || state.Selection.State != app.SelectionNotSelected {
		t.Fatalf("unexpected pending command %+v", state)
	}
	s.refused(domainipc.AgentsResolveMethod, `{"agent":"`+id+`","decision":"answer","text":"yes"}`, "rejected")
	s.refused(domainipc.AgentsResolveMethod, `{"agent":"`+id+`","decision":"approve","request":999}`, "no_open_request")
	approve := s.request(21, domainipc.AgentsResolveMethod, `{"agent":"`+id+`","decision":"approve"}`)
	f := strings.Fields(read(t, wm))
	if len(f) != 2 || f[0] != "focus" {
		t.Fatalf("approval did not reach the WM: %v", f)
	}
	assertQuiet(t, approve)
	send(t, wm, "applied "+f[1])
	success(t, approve, 21)
	if d := s.wait(a); len(d) != 1 || !d[0].Approved || d[0].Error != "" || d[0].Request != pending.Request {
		t.Fatalf("unexpected approval %+v", d)
	}
	if state = s.snapshot(); state.Selection.Domain != "Lab" || len(state.Requests) != 0 {
		t.Fatalf("approved command did not apply %+v", state)
	}

	// The agent's own process tree cannot approve for the human or use the
	// shell's methods; it can still read.
	a.run(`{"name":"home"}`)
	p.as(tool)
	s.refused(domainipc.AgentsResolveMethod, `{"agent":"`+id+`","decision":"approve"}`, "forbidden")
	s.refused("delete", `{"domain":"Ops"}`, "forbidden")
	s.refused("focus", `{"domain":"Ops"}`, "forbidden")
	if state = s.snapshot(); len(state.Requests) != 1 {
		t.Fatalf("an agent could not read state: %+v", state)
	}
	p.as(human)

	// DOM-5: a Node an agent works in cannot be deleted from under it.
	if r := a.run(`{"name":"nodes new","args":["Scratch"]}`); r.Status != domainipc.RunDone {
		t.Fatal(r)
	}
	a.ok(domainipc.AgentAttachMethod, `{"node":"Scratch"}`)
	if failure := s.refused("delete", `{"domain":"Scratch"}`, "rejected"); !strings.Contains(failure.Message, "Codex (codex-1)") {
		t.Fatal(failure)
	}
	a.refused(domainipc.CommandsRunMethod, `{"name":"nodes delete","args":["Scratch"]}`, "rejected")
	a.ok(domainipc.AgentAttachMethod, `{"node":""}`)
	if r := a.run(`{"name":"nodes delete","args":["Scratch"]}`); r.Status != domainipc.RunDone {
		t.Fatal(r)
	}
	if r := a.run(`{"name":"nodes delete","args":["Ops"]}`); r.Status != domainipc.RunApprovalPending {
		t.Fatalf("deleting the human's Node must wait for approval: %+v", r)
	}
}

func TestAgentAsksAndTheHumanAnswers(t *testing.T) {
	s := newTestServer(t)
	p := fakeProcesses(t)
	a := s.agent(p, "Claude Code", "claude-code")
	id := a.welcome.Agent.ID
	if id != "claude-code-1" {
		t.Fatal(id)
	}
	a.ok(domainipc.AgentStatusMethod, `{"state":"working","activity":"Planning the migration"}`)
	first := decode[domainipc.RequestRef](t, a.ok(domainipc.AgentAskMethod, `{"kind":"input","title":"Which database?","options":["SQLite","Postgres"]}`))
	state := s.snapshot()
	if state.Agents[0].State != domainipc.AgentWaitingInput || state.Agents[0].Source != domainipc.SourceMothership ||
		len(state.Requests) != 1 || len(state.Requests[0].Options) != 2 {
		t.Fatalf("unexpected question %+v", state)
	}
	s.refused(domainipc.AgentsResolveMethod, `{"agent":"`+id+`","decision":"approve"}`, "rejected")
	// A newer question replaces the open one.
	second := decode[domainipc.RequestRef](t, a.ok(domainipc.AgentAskMethod, `{"kind":"input","title":"SQLite or Postgres?"}`))
	if state = s.snapshot(); second.Request == first.Request || len(state.Requests) != 1 || state.Requests[0].ID != second.Request {
		t.Fatalf("unexpected replacement %+v", state)
	}
	s.ok(domainipc.AgentsDirectMethod, `{"agent":"`+id+`","kind":"tell","text":"Keep the schema small"}`)
	s.ok(domainipc.AgentsResolveMethod, `{"agent":"`+id+`","decision":"answer","text":"SQLite"}`)
	d := s.wait(a)
	if len(d) != 2 || d[0].Kind != domainipc.DirectiveTell || d[1].Kind != domainipc.DirectiveAnswer ||
		d[1].Text != "SQLite" || d[1].Request != second.Request {
		t.Fatalf("unexpected directives %+v", d)
	}
	if state = s.snapshot(); state.Agents[0].State != domainipc.AgentWorking || len(state.Requests) != 0 {
		t.Fatalf("answer did not return the agent to work %+v", state)
	}
	s.refused(domainipc.AgentsResolveMethod, `{"agent":"`+id+`","decision":"answer","text":"again"}`, "no_open_request")

	s.ok(domainipc.AgentsDirectMethod, `{"agent":"`+id+`","kind":"interrupt"}`)
	if state = s.snapshot(); !state.Agents[0].Interrupted {
		t.Fatalf("interrupt is not visible %+v", state.Agents[0])
	}
	if d = s.wait(a); len(d) != 1 || d[0].Kind != domainipc.DirectiveInterrupt {
		t.Fatalf("unexpected interrupt %+v", d)
	}
	a.ok(domainipc.AgentStatusMethod, `{"state":"idle"}`)
	if state = s.snapshot(); state.Agents[0].Interrupted || state.Agents[0].State != domainipc.AgentIdle {
		t.Fatalf("stopping did not clear the interrupt %+v", state.Agents[0])
	}

	// Only the session that holds the token can read the human's messages.
	wrong, _ := json.Marshal(domainipc.AgentWaitBody{Agent: id, Token: "0123", TimeoutMS: 10})
	s.refused(domainipc.AgentWaitMethod, string(wrong), "unknown_agent")

	// The human ends the session: the connection closes and the record leaves.
	a.ok(domainipc.AgentAskMethod, `{"kind":"approval","title":"Push the branch?"}`)
	sub := s.request(101, "subscribe", "{}")
	before := decode[domainipc.Snapshot](t, success(t, sub, 101))
	s.ok(domainipc.AgentsDisconnectMethod, `{"agent":"`+id+`"}`)
	if r := decode[domainipc.AgentRequest](t, next(t, sub, before.Revision+1, app.RequestUpdated)); r.State != domainipc.RequestCancelled {
		t.Fatal(r)
	}
	next(t, sub, before.Revision+2, app.AgentRemoved)
	_ = a.c.SetReadDeadline(time.Now().Add(domainipc.Timeout))
	if _, err := domainipc.Read(a.c); err == nil {
		t.Fatal("the removed agent's session stayed open")
	}
	s.refused(domainipc.AgentsDirectMethod, `{"agent":"`+id+`","kind":"tell","text":"hello"}`, "unknown_agent")
}

func TestShellRunsTheCommandsItOwnsForAnAgent(t *testing.T) {
	s := newTestServer(t)
	p := fakeProcesses(t)
	wm := s.register()
	send(t, wm, "ready")
	s.ok("create", `{"domain":"Dev"}`)
	s.window(wm, 7, terminal, "Dev")
	a := s.agent(p, "Codex", "codex")
	launch := `{"name":"apps","args":["com.example.Editor.desktop"]}`
	a.refused(domainipc.CommandsRunMethod, launch, "shell_unavailable")

	// Only this session's Panel may execute for desktopd.
	s.refused(domainipc.ShellServeMethod, "{}", "forbidden")
	p.mu.Lock()
	p.shells[panel] = true
	p.mu.Unlock()
	p.as(panel)
	shell := s.request(31, domainipc.ShellServeMethod, "{}")
	success(t, shell, 31)
	p.as(human)

	answer := func(message string) chan error {
		done := make(chan error, 1)
		go func() {
			_ = shell.SetReadDeadline(time.Now().Add(domainipc.Timeout))
			packet, err := domainipc.Read(shell)
			if err != nil {
				done <- err
				return
			}
			run, err := domainipc.Decode[domainipc.ShellRun]([]byte(packet))
			if err != nil || run.Name != "apps" || len(run.Args) != 1 || run.Node != "Dev" || run.Agent != "codex-1" {
				done <- fmt.Errorf("unexpected relay %+v: %v", run, err)
				return
			}
			done <- domainipc.WriteJSON(shell, domainipc.ShellResult{Run: run.Run, Error: message})
		}()
		return done
	}
	relayed := answer("")
	if r := a.run(launch); r.Status != domainipc.RunDone {
		t.Fatal(r)
	}
	if err := <-relayed; err != nil {
		t.Fatal(err)
	}
	relayed = answer("That app is no longer installed.")
	if r := a.call(domainipc.CommandsRunMethod, launch); r.Error == nil || r.Error.Message != "That app is no longer installed." {
		t.Fatalf("the shell's error did not reach the agent: %+v", r)
	}
	if err := <-relayed; err != nil {
		t.Fatal(err)
	}
	// A Panel that does not answer leaves the outcome unknown, never success.
	a.refused(domainipc.CommandsRunMethod, launch, "outcome_unknown")
	_ = shell.SetReadDeadline(time.Now().Add(domainipc.Timeout))
	receive[domainipc.ShellRun](t, shell)
	// Launching into another Node is not the agent's to decide.
	s.ok("create", `{"domain":"Ops"}`)
	other := a.run(`{"name":"apps","args":["com.example.Editor.desktop"],"node":"Ops"}`)
	if other.Status != domainipc.RunApprovalPending {
		t.Fatal(other)
	}
	shell.Close()
	deadline := time.Now().Add(domainipc.Timeout)
	for {
		s.ok(domainipc.AgentsDirectMethod, `{"agent":"codex-1","kind":"resume"}`)
		if r := a.call(domainipc.CommandsRunMethod, launch); r.Error != nil && r.Error.Code == "shell_unavailable" {
			break
		}
		if time.Now().After(deadline) {
			t.Fatal("a closed Panel still looked available")
		}
		time.Sleep(10 * time.Millisecond)
	}
}

func TestAgentsCannotTakeEverySubscription(t *testing.T) {
	s := newTestServer(t)
	p := fakeProcesses(t)
	for i := range 12 {
		success(t, s.request(uint64(200+i), "subscribe", "{}"), uint64(200+i))
	}
	s.refused("subscribe", "{}", "subscription_limit")
	p.mu.Lock()
	p.shells[panel] = true
	p.mu.Unlock()
	p.as(panel)
	success(t, s.request(300, "subscribe", "{}"), 300)
}
