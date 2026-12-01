package codex

import (
	"context"
	"encoding/json"
	"fmt"
	"os"
	"reflect"
	"strings"
	"testing"
	"time"

	"mothership-wm/services/desktopd/internal/agentprovider"
)

func TestMain(m *testing.M) {
	if len(os.Args) == 2 && os.Args[1] == "app-server" {
		runFakeAppServer(os.Getenv("MOTHERSHIP_CODEX_PROTOCOL_CASE"))
		return
	}
	os.Exit(m.Run())
}

func TestHomeRegistersAndResumesScopedDynamicTools(t *testing.T) {
	for _, session := range []string{"", "t-native"} {
		t.Run("session "+session, func(t *testing.T) {
			t.Setenv("MOTHERSHIP_CODEX_PROTOCOL_CASE", "home")
			var calls int
			tool := agentprovider.Tool{Name: "discover_ships", InputSchema: json.RawMessage(`{"type":"object"}`)}
			request := agentprovider.Request{
				Workspace: t.TempDir(), Prompt: "Which ships can help?", SessionID: session,
				Model: "provider-model", Effort: "high", Speed: "fast", Tools: []agentprovider.Tool{tool},
				CallTool: func(_ context.Context, name string, args json.RawMessage) (string, error) {
					calls++
					if name != tool.Name || string(args) != "{}" {
						t.Errorf("tool = %q args = %s", name, args)
					}
					return "Docs is available", nil
				},
			}
			events, err := runProvider(t, request, nil)
			if err != nil {
				t.Fatal(err)
			}
			if calls != 1 {
				t.Fatalf("dynamic tool invoked %d times", calls)
			}
			want := []agentprovider.Event{
				{Kind: agentprovider.Session, SessionID: "t-native"},
				{Kind: agentprovider.Started, SessionID: "t-native", TurnID: "turn-1"},
				{Kind: agentprovider.Delta, SessionID: "t-native", TurnID: "turn-1", Text: "Docs "},
				{Kind: agentprovider.Delta, SessionID: "t-native", TurnID: "turn-1", Text: "can help."},
				{Kind: agentprovider.Completed, SessionID: "t-native", TurnID: "turn-1", Text: "Docs can help."},
			}
			if !reflect.DeepEqual(events, want) {
				t.Fatalf("events = %#v, want %#v", events, want)
			}
		})
	}
}

func TestOneTimeApprovalAndScopedInterrupt(t *testing.T) {
	for _, scenario := range []string{"approval", "cancel"} {
		t.Run(scenario, func(t *testing.T) {
			t.Setenv("MOTHERSHIP_CODEX_PROTOCOL_CASE", scenario)
			workspace := t.TempDir()
			asked := make(chan agentprovider.Approval, 1)
			ctx, cancel := context.WithTimeout(context.Background(), 7*time.Second)
			defer cancel()
			request := agentprovider.Request{
				Workspace: workspace, Prompt: "Verify docs",
				Approve: func(ctx context.Context, request agentprovider.Approval) (bool, error) {
					asked <- request
					if scenario == "cancel" {
						<-ctx.Done()
						return false, ctx.Err()
					}
					return true, nil
				},
			}
			if scenario == "cancel" {
				go func() {
					select {
					case approval := <-asked:
						asked <- approval
						cancel()
					case <-ctx.Done():
					}
				}()
			}
			events, err := runProvider(t, request, ctx)
			if err != nil {
				t.Fatalf("run = %v, events %#v", err, events)
			}
			select {
			case request := <-asked:
				if request.ID != `"approval-1"` || !strings.Contains(request.Summary, "printf verified") {
					t.Fatalf("approval = %#v", request)
				}
			default:
				t.Fatal("provider never requested human approval")
			}
			want := agentprovider.Completed
			if scenario == "cancel" {
				want = agentprovider.Interrupted
			}
			last := events[len(events)-1]
			if last.Kind != want || last.SessionID != "t-native" || last.TurnID != "turn-1" {
				t.Fatalf("last event = %#v; want %s", last, want)
			}
		})
	}
}

func TestRuntimeFailuresRemainFailures(t *testing.T) {
	for _, scenario := range []struct{ name, message string }{
		{"offline", "codex login"},
		{"failed", "native failure"},
		{"malformed", "invalid Codex App Server frame"},
	} {
		t.Run(scenario.name, func(t *testing.T) {
			t.Setenv("MOTHERSHIP_CODEX_PROTOCOL_CASE", scenario.name)
			events, err := runProvider(t, agentprovider.Request{Workspace: t.TempDir(), Prompt: "Review docs"}, nil)
			if err == nil || !strings.Contains(err.Error(), scenario.message) {
				t.Fatalf("run = %v; want %q", err, scenario.message)
			}
			for _, event := range events {
				if event.Kind == agentprovider.Completed {
					t.Fatalf("unexpected completion: %#v", events)
				}
			}
		})
	}
}

func TestModelCatalogPaginatesAndPreservesProviderEfforts(t *testing.T) {
	t.Setenv("MOTHERSHIP_CODEX_PROTOCOL_CASE", "catalog")
	executable, err := os.Executable()
	if err != nil {
		t.Fatal(err)
	}
	ctx, cancel := context.WithTimeout(context.Background(), 7*time.Second)
	defer cancel()
	got, err := New(executable).ModelCatalog(ctx)
	if err != nil {
		t.Fatal(err)
	}
	want := []agentprovider.Model{
		{ID: "provider-model", Label: "Provider Model", DefaultEffort: "medium", Efforts: []string{"medium", "high"}},
		{ID: "legacy-model", Label: "legacy-model", DefaultEffort: "low", Efforts: []string{"low"}},
	}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("catalog = %#v; want %#v", got, want)
	}
}

func runProvider(t *testing.T, request agentprovider.Request, ctx context.Context) ([]agentprovider.Event, error) {
	t.Helper()
	if ctx == nil {
		var cancel context.CancelFunc
		ctx, cancel = context.WithTimeout(context.Background(), 7*time.Second)
		defer cancel()
	}
	executable, err := os.Executable()
	if err != nil {
		t.Fatal(err)
	}
	var events []agentprovider.Event
	err = New(executable).Run(ctx, request, func(event agentprovider.Event) error {
		events = append(events, event)
		return nil
	})
	return events, err
}

type fakeServer struct {
	input  *json.Decoder
	output *json.Encoder
}

func runFakeAppServer(scenario string) {
	s := fakeServer{input: json.NewDecoder(os.Stdin), output: json.NewEncoder(os.Stdout)}
	request := s.expect("initialize")
	s.response(request, map[string]any{})
	s.expect("initialized")
	if scenario == "catalog" {
		s.serveModelCatalog()
		return
	}

	request = s.expect("account/read")
	if scenario == "offline" {
		s.response(request, map[string]any{"account": nil, "requiresOpenaiAuth": true})
		return
	}
	s.response(request, map[string]any{"account": map[string]string{"type": "chatgpt"}, "requiresOpenaiAuth": true})

	sandbox, approval := "workspaceWrite", "on-request"
	if scenario == "home" {
		request = s.expect("config/read")
		s.response(request, map[string]any{"config": map[string]any{
			"mcp_servers": map[string]any{"user-tools": map[string]string{"command": "fixture"}},
		}})
		sandbox, approval = "readOnly", "never"
	}
	request = s.receive()
	if request.Method != "thread/start" && request.Method != "thread/resume" {
		panic("expected thread/start or thread/resume")
	}
	if scenario == "home" {
		verifyHomeThreadOptions(request)
	}
	s.response(request, map[string]any{"thread": map[string]string{"id": "t-native"}, "model": "provider-model",
		"sandbox": map[string]string{"type": sandbox}, "approvalPolicy": approval})
	turn := s.expect("turn/start")
	if scenario == "home" {
		var params struct{ ThreadID, Model, Effort, ServiceTierForTurn string }
		if err := json.Unmarshal(turn.Params, &params); err != nil {
			panic(err)
		}
		if params.ThreadID != "t-native" || params.Model != "provider-model" || params.Effort != "high" || params.ServiceTierForTurn != "fast" {
			panic("native turn should receive selected model, effort and service tier")
		}
	}
	s.notify("turn/started", map[string]any{"threadId": "t-native", "turn": fakeTurn("inProgress")})
	s.response(turn, map[string]any{"turn": fakeTurn("inProgress")})

	switch scenario {
	case "home":
		s.serveHomeTool()
	case "approval", "cancel":
		s.serveApproval(scenario)
	case "failed":
		failure := fakeTurn("failed")
		failure["error"] = map[string]string{"message": "native failure"}
		s.notify("turn/completed", map[string]any{"threadId": "t-native", "turn": failure})
	case "malformed":
		_, _ = fmt.Fprintln(os.Stdout, "{")
	}
}

func (s fakeServer) serveModelCatalog() {
	request := s.expect("model/list")
	entry := map[string]any{
		"id": "catalog-metadata-id", "model": "provider-model", "displayName": "Provider Model",
		"defaultReasoningEffort": "medium", "supportedReasoningEfforts": []map[string]string{
			{"reasoningEffort": "medium"}, {"reasoningEffort": "high"},
		},
	}
	s.response(request, map[string]any{"data": []any{entry}, "nextCursor": "page-2"})
	request = s.expect("model/list")
	var params struct{ Cursor string }
	if err := json.Unmarshal(request.Params, &params); err != nil || params.Cursor != "page-2" {
		panic("model/list did not continue at the provider cursor")
	}
	legacy := map[string]any{
		"id": "legacy-model", "defaultReasoningEffort": "low", "supportedReasoningEfforts": []map[string]string{{"reasoningEffort": "low"}},
	}
	s.response(request, map[string]any{"data": []any{entry, legacy}, "nextCursor": nil})
}

func verifyHomeThreadOptions(frame rpcMessage) {
	var params struct {
		Sandbox, ApprovalPolicy, ThreadID string
		ExcludeTurns                      bool
		Config                            map[string]any
		DynamicTools                      []dynamicTool
	}
	if err := json.Unmarshal(frame.Params, &params); err != nil {
		panic(err)
	}
	if params.Sandbox != "read-only" || params.ApprovalPolicy != "never" ||
		params.Config["features.shell_tool"] != false || params.Config["mcp_servers.user-tools.enabled"] != false ||
		params.Config["agents.enabled"] != false {
		panic("Home cannot expose shell, agents, or user MCP tools")
	}
	if frame.Method == "thread/resume" {
		if params.ThreadID != "t-native" || !params.ExcludeTurns || len(params.DynamicTools) != 0 {
			panic("resume must restore tools from native thread history")
		}
	} else if len(params.DynamicTools) != 1 || params.DynamicTools[0].Name != "discover_ships" ||
		params.DynamicTools[0].Type != "function" {
		panic("Home did not register a Codex dynamic function")
	}
}

func (s fakeServer) serveHomeTool() {
	scope := map[string]any{"threadId": "t-native", "turnId": "stale", "tool": "discover_ships", "arguments": map[string]any{}}
	s.request("stale-1", "item/tool/call", scope)
	check := s.receive()
	if string(check.ID) != `"stale-1"` || check.Error == nil {
		panic("provider accepted a stale turn tool invocation")
	}

	scope["turnId"] = "turn-1"
	s.request("tool-1", "item/tool/call", scope)
	s.request("tool-1", "item/tool/call", scope)
	check = s.receive()
	if string(check.ID) != `"tool-1"` || check.Error != nil || !strings.Contains(string(check.Result), "Docs is available") {
		panic("dynamic tool result missing")
	}
	s.notify("item/agentMessage/delta", map[string]string{
		"threadId": "t-native", "turnId": "t-stale", "itemId": "a0", "delta": "old output",
	})
	for _, text := range []string{"Docs ", "can help."} {
		s.notify("item/agentMessage/delta", map[string]string{"threadId": "t-native", "turnId": "turn-1", "itemId": "a1", "delta": text})
	}
	item := map[string]string{"id": "a1", "type": "agentMessage", "text": "Docs can help.", "phase": "final_answer"}
	s.notify("item/completed", map[string]any{"threadId": "t-native", "turnId": "turn-1", "item": item})
	turn := fakeTurn("completed")
	turn["items"] = []any{item}
	s.notify("turn/completed", map[string]any{"threadId": "t-native", "turn": turn})
}

func (s fakeServer) serveApproval(scenario string) {
	s.request("approval-1", "item/commandExecution/requestApproval", map[string]string{
		"threadId": "t-native", "turnId": "turn-1", "itemId": "cmd-1", "command": "printf verified",
	})
	if scenario == "cancel" {
		request := s.expect("turn/interrupt")
		var scope map[string]string
		_ = json.Unmarshal(request.Params, &scope)
		if scope["threadId"] != "t-native" || scope["turnId"] != "turn-1" {
			panic("interrupt unscoped")
		}
		s.response(request, map[string]any{})
		s.notify("turn/completed", map[string]any{"threadId": "t-native", "turn": fakeTurn("interrupted")})
		return
	}
	reply := s.receive()
	if string(reply.ID) != `"approval-1"` || string(reply.Result) != `{"decision":"accept"}` {
		panic("approval must be exactly once")
	}
	s.notify("turn/completed", map[string]any{"threadId": "t-native", "turn": fakeTurn("completed")})
}

func fakeTurn(status string) map[string]any {
	return map[string]any{"id": "turn-1", "status": status, "items": []any{}}
}

func (s fakeServer) receive() rpcMessage {
	var frame rpcMessage
	if err := s.input.Decode(&frame); err != nil {
		panic(err)
	}
	return frame
}

func (s fakeServer) expect(method string) rpcMessage {
	frame := s.receive()
	if frame.Method != method {
		panic(fmt.Sprintf("method = %s, want %s", frame.Method, method))
	}
	return frame
}

func (s fakeServer) send(frame any) {
	if err := s.output.Encode(frame); err != nil {
		panic(err)
	}
}

func (s fakeServer) notify(method string, params any) {
	s.send(map[string]any{"method": method, "params": params})
}

func (s fakeServer) request(id, method string, params any) {
	s.send(map[string]any{"id": id, "method": method, "params": params})
}

func (s fakeServer) response(request rpcMessage, result any) {
	s.send(map[string]any{"id": request.ID, "result": result})
}
