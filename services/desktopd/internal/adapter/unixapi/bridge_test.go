package unixapi

import (
	"bufio"
	"context"
	"encoding/json"
	"fmt"
	"io"
	"strings"
	"testing"
	"time"

	"mothership-wm/internal/agentbridge"
	"mothership-wm/internal/domainipc"
)

// mcpClient drives the bridge the way an agent runtime does: JSON-RPC
// lines over the bridge's stdio.
type mcpClient struct {
	t    *testing.T
	in   io.Writer
	out  *bufio.Reader
	next int
}

func (s testServer) bridge(t *testing.T) *mcpClient {
	t.Helper()
	toBridge, write := io.Pipe()
	read, fromBridge := io.Pipe()
	ctx, cancel := context.WithCancel(s.ctx)
	done := make(chan error, 1)
	go func() {
		done <- agentbridge.ServeOn(ctx, s.path, toBridge, fromBridge, domainipc.AgentConnectBody{})
	}()
	t.Cleanup(func() {
		write.Close()
		select {
		case err := <-done:
			if err != nil {
				t.Error(err)
			}
		case <-time.After(domainipc.Timeout):
			t.Error("the bridge did not stop when its input closed")
		}
		cancel()
	})
	return &mcpClient{t: t, in: write, out: bufio.NewReader(read)}
}

func (c *mcpClient) send(method string, params any) int {
	c.t.Helper()
	c.next++
	raw, _ := json.Marshal(params)
	fmt.Fprintf(c.in, `{"jsonrpc":"2.0","id":%d,"method":%q,"params":%s}`+"\n", c.next, method, raw)
	return c.next
}

func (c *mcpClient) result(id int) map[string]any {
	c.t.Helper()
	type line struct {
		text string
		err  error
	}
	got := make(chan line, 1)
	go func() {
		text, err := c.out.ReadString('\n')
		got <- line{text, err}
	}()
	select {
	case l := <-got:
		if l.err != nil {
			c.t.Fatal(l.err)
		}
		var reply struct {
			ID     int
			Result map[string]any
			Error  map[string]any
		}
		if err := json.Unmarshal([]byte(l.text), &reply); err != nil || reply.ID != id || reply.Error != nil {
			c.t.Fatalf("unexpected reply to %d: %s", id, l.text)
		}
		return reply.Result
	case <-time.After(2 * domainipc.Timeout):
		c.t.Fatalf("no reply to request %d", id)
		return nil
	}
}

// call runs one tool and returns its text and whether it reported an error.
func (c *mcpClient) call(name string, args any) (string, bool) {
	c.t.Helper()
	result := c.result(c.send("tools/call", map[string]any{"name": name, "arguments": args}))
	content := result["content"].([]any)[0].(map[string]any)["text"].(string)
	failed, _ := result["isError"].(bool)
	return content, failed
}

func (c *mcpClient) ok(name string, args any) string {
	c.t.Helper()
	out, failed := c.call(name, args)
	if failed {
		c.t.Fatalf("%s %v failed: %s", name, args, out)
	}
	return out
}

func TestRuntimeOperatesTheDesktopThroughMCP(t *testing.T) {
	s := newTestServer(t)
	p := fakeProcesses(t)
	p.tree(bridge, runtimePID, userShell, terminal, panel)
	wm := s.register()
	send(t, wm, "ready")
	s.ok("create", `{"domain":"Dev"}`)
	s.window(wm, 7, terminal, "Dev")
	send(t, wm, "app 7 com.mitchellh.ghostty")
	for s.snapshot().Windows[0].AppID == "" {
		time.Sleep(time.Millisecond)
	}

	p.as(bridge)
	c := s.bridge(t)
	hello := c.result(c.send("initialize", map[string]any{"protocolVersion": "2025-06-18",
		"clientInfo": map[string]any{"name": "codex-mcp-client", "version": "0.172.0"}}))
	if hello["protocolVersion"] != "2025-06-18" || !strings.Contains(hello["instructions"].(string), "approval") {
		t.Fatalf("unexpected handshake %v", hello)
	}
	fmt.Fprintln(c.in, `{"jsonrpc":"2.0","method":"notifications/initialized"}`)
	listed := c.result(c.send("tools/list", map[string]any{}))["tools"].([]any)
	if len(listed) != 7 {
		t.Fatalf("expected seven tools, got %d", len(listed))
	}

	// Discover: who am I, where am I, what is on the desktop.
	var state struct {
		You        domainipc.Agent
		Human_view string
		Nodes      []struct {
			Name    string
			Windows []struct {
				ID  uint64
				App string
			}
			Agents []string
		}
	}
	if err := json.Unmarshal([]byte(c.ok("mothership_state", nil)), &state); err != nil {
		t.Fatal(err)
	}
	p.as(human)
	if state.You.ID != "codex-1" || state.You.Name != "Codex" || state.You.Node != "Dev" || state.You.WindowID != 7 ||
		len(state.Nodes) != 1 || state.Nodes[0].Windows[0].App != "com.mitchellh.ghostty" || state.Nodes[0].Agents[0] != "codex-1" {
		t.Fatalf("unexpected state %+v", state)
	}
	if commands := c.ok("mothership_commands", nil); !strings.Contains(commands, "nodes new <name>") ||
		!strings.Contains(commands, "view, needs approval") || strings.Contains(commands, "agents approve") {
		t.Fatalf("unexpected commands:\n%s", commands)
	}

	// Organize: its own Node, created and attached without asking.
	c.ok("mothership_status", map[string]any{"state": "working", "activity": "Setting up a review Node", "task": "Review the release"})
	if out := c.ok("mothership_run", map[string]any{"command": "nodes new Review"}); out != "Done." {
		t.Fatal(out)
	}
	if out := c.ok("mothership_attach", map[string]any{"node": "Review"}); !strings.HasPrefix(out, "Done.") {
		t.Fatal(out)
	}
	if out, failed := c.call("mothership_run", map[string]any{"command": "systems"}); !failed || !strings.Contains(out, "person at the seat") {
		t.Fatalf("a human-only command was not refused: %s", out)
	}

	// Intervene: the person approves a view change, which then runs.
	pending := c.ok("mothership_run", map[string]any{"command": "nodes connect", "args": []string{"Review"}})
	if !strings.Contains(pending, "Approval pending (request ") {
		t.Fatal(pending)
	}
	waiting := c.send("tools/call", map[string]any{"name": "mothership_wait", "arguments": map[string]any{"seconds": 30}})
	approve := s.request(21, domainipc.AgentsResolveMethod, `{"agent":"codex-1","decision":"approve"}`)
	f := strings.Fields(read(t, wm))
	if len(f) != 2 || f[0] != "focus" {
		t.Fatalf("the approved command did not reach the WM: %v", f)
	}
	send(t, wm, "applied "+f[1])
	success(t, approve, 21)
	answer := c.result(waiting)["content"].([]any)[0].(map[string]any)["text"].(string)
	if !strings.Contains(answer, "approved request") || !strings.Contains(answer, "the human's view is now Node Review") {
		t.Fatalf("unexpected wait result: %s", answer)
	}

	// Guidance and a question travel with the agent's next calls.
	s.ok(domainipc.AgentsDirectMethod, `{"agent":"codex-1","kind":"tell","text":"Start with the changelog"}`)
	asked := c.send("tools/call", map[string]any{"name": "mothership_ask", "arguments": map[string]any{
		"kind": "input", "title": "Ship today or Monday?", "options": []string{"Today", "Monday"}, "wait_seconds": 30}})
	deadline := time.Now().Add(domainipc.Timeout)
	for len(s.snapshot().Requests) == 0 {
		if time.Now().After(deadline) {
			t.Fatal("the question never opened")
		}
		time.Sleep(5 * time.Millisecond)
	}
	s.ok(domainipc.AgentsResolveMethod, `{"agent":"codex-1","decision":"answer","text":"Monday"}`)
	reply := c.result(asked)["content"].([]any)[0].(map[string]any)["text"].(string)
	if !strings.Contains(reply, "The person says: Start with the changelog") || !strings.Contains(reply, "answered request") || !strings.Contains(reply, "Monday") {
		t.Fatalf("unexpected answer: %s", reply)
	}

	// Result: the outcome is the agent's last word on the desktop.
	c.ok("mothership_status", map[string]any{"state": "completed", "activity": "Release notes drafted; ship Monday"})
	final := s.snapshot().Agents[0]
	if final.State != domainipc.AgentCompleted || final.Node != "Review" || final.Activity != "Release notes drafted; ship Monday" {
		t.Fatalf("unexpected final record %+v", final)
	}
}
