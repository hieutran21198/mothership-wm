package claude

import (
	"bufio"
	"context"
	"encoding/json"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"slices"
	"strings"
	"testing"
	"time"

	"mothership-wm/services/desktopd/internal/agentprovider"
)

func TestRunHomeMCPAndStreaming(t *testing.T) {
	request := agentprovider.Request{
		Prompt: "home", Model: "opus", Effort: "high", Speed: "fast",
		Tools: []agentprovider.Tool{{Name: "delegate", InputSchema: json.RawMessage(`{"type":"object"}`)}},
		CallTool: func(_ context.Context, name string, input json.RawMessage) (string, error) {
			if name != "delegate" || string(input) != `{"ship":"docs"}` {
				t.Errorf("tool call = %s %s", name, input)
			}
			return "delegated", nil
		},
	}
	testTurn(t, request, nil, agentprovider.Session, agentprovider.Started, agentprovider.Delta, agentprovider.Completed)
}

func TestRunResumeAndApprove(t *testing.T) {
	request := agentprovider.Request{
		Prompt: "ship", SessionID: "claude-native-session", Mode: "acceptEdits",
		Approve: func(_ context.Context, approval agentprovider.Approval) (bool, error) {
			if approval.ID == "" || approval.Summary != "Bash\n{\"command\":\"pwd\"}" {
				t.Errorf("approval = %+v", approval)
			}
			return true, nil
		},
	}
	testTurn(t, request, nil, agentprovider.Session, agentprovider.Started, agentprovider.Delta, agentprovider.Completed)
}

func TestRunInterrupt(t *testing.T) {
	testTurn(t, agentprovider.Request{Prompt: "interrupt"}, func(cancel context.CancelFunc, event agentprovider.Event) {
		if event.Kind == agentprovider.Started {
			cancel()
		}
	}, agentprovider.Session, agentprovider.Started, agentprovider.Interrupted)
}

func TestRunFailure(t *testing.T) {
	err := testProcess(t, agentprovider.Request{Prompt: "auth failure"}, nil)
	if err == nil || !strings.Contains(err.Error(), "credentials were rejected") {
		t.Fatalf("error = %v", err)
	}
}

func TestModelCatalogUsesControlMode(t *testing.T) {
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("Node.js is optional")
	}
	dir := t.TempDir()
	runner := filepath.Join(dir, "runner.mjs")
	manifestDir := filepath.Join(dir, "node_modules", "@anthropic-ai", "claude-agent-sdk")
	if err := os.MkdirAll(manifestDir, 0o700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(manifestDir, "package.json"), []byte(`{}`), 0o600); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(runner, []byte(`
if (process.argv[2] !== "--models" || process.cwd() !== process.env.CLAUDE_CONFIG_DIR) process.exit(1);
console.log(JSON.stringify([{id:"default", label:"Default (recommended)", default:true, efforts:["low", "xhigh"]}]));
`), 0o600); err != nil {
		t.Fatal(err)
	}
	t.Setenv("MOTHERSHIP_CLAUDE_EXECUTABLE", node)
	t.Setenv("MOTHERSHIP_CLAUDE_CONFIG_DIR", filepath.Join(dir, "config"))
	t.Setenv("ANTHROPIC_API_KEY", "fixture")
	models, err := New(runner).ModelCatalog(t.Context())
	if err != nil {
		t.Fatal(err)
	}
	if len(models) != 1 || models[0].ID != "default" || !models[0].Default || models[0].DefaultEffort != "" || !slices.Equal(models[0].Efforts, []string{"low", "xhigh"}) {
		t.Fatalf("unexpected model catalog: %+v", models)
	}
}

func TestApprovalWithdrawalCancelsTheCallback(t *testing.T) {
	ctx, cancel := context.WithTimeout(t.Context(), 3*time.Second)
	defer cancel()
	input, events := io.Pipe()
	defer events.Close()
	defer input.Close()
	requested, withdrawn := make(chan struct{}), make(chan struct{})
	done := make(chan error, 1)
	request := agentprovider.Request{Approve: func(ctx context.Context, _ agentprovider.Approval) (bool, error) {
		close(requested)
		<-ctx.Done()
		close(withdrawn)
		return false, ctx.Err()
	}}
	go func() {
		_, err := consumeEvents(ctx, bufio.NewScanner(input), request, func(agentprovider.Event) error { return nil }, func(any) error { return nil })
		done <- err
	}()
	_, _ = io.WriteString(events, `{"type":"approval","id":"permission-a"}`+"\n")
	select {
	case <-requested:
	case <-ctx.Done():
		t.Fatal("approval callback did not start")
	}
	_, _ = io.WriteString(events, `{"type":"withdraw","id":"permission-a"}`+"\n")
	select {
	case <-withdrawn:
		if err := ctx.Err(); err != nil {
			t.Fatal("approval was only canceled when the entire turn timed out")
		}
	case <-ctx.Done():
		t.Fatal("approval callback did not see withdrawal")
	}
	events.Close()
	if err := <-done; err != nil {
		t.Fatal(err)
	}
}

func testTurn(t *testing.T, request agentprovider.Request, observe func(context.CancelFunc, agentprovider.Event), want ...agentprovider.Kind) {
	t.Helper()
	var kinds []agentprovider.Kind
	err := testProcess(t, request, func(cancel context.CancelFunc, event agentprovider.Event) {
		kinds = append(kinds, event.Kind)
		if event.SessionID != "claude-native-session" || event.TurnID == "" {
			t.Errorf("event has invalid IDs: %+v", event)
		}
		if event.Kind == agentprovider.Completed && event.Text != "Ready" {
			t.Errorf("final result = %q", event.Text)
		}
		if observe != nil {
			observe(cancel, event)
		}
	})
	if err != nil {
		t.Fatal(err)
	}
	if !slices.Equal(kinds, want) {
		t.Fatalf("events = %v, want %v", kinds, want)
	}
}

func testProcess(t *testing.T, request agentprovider.Request, observe func(context.CancelFunc, agentprovider.Event)) error {
	t.Helper()
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("Node.js is optional")
	}
	processCtx, kill := context.WithTimeout(t.Context(), 8*time.Second)
	defer kill()
	ctx, cancel := context.WithTimeout(t.Context(), 4*time.Second)
	defer cancel()
	cmd := exec.CommandContext(processCtx, node, "testdata/fake-sdk.mjs")
	return runProcess(ctx, cmd, kill, request, func(event agentprovider.Event) error {
		if observe != nil {
			observe(cancel, event)
		}
		return nil
	})
}

func TestAuthenticationRequiresSupportedCredential(t *testing.T) {
	for _, tc := range []struct {
		env           map[string]string
		authenticated bool
	}{
		{env: map[string]string{"CLAUDE_CODE_OAUTH_TOKEN": "unused"}},
		{env: map[string]string{"ANTHROPIC_API_KEY": "fixture"}, authenticated: true},
		{env: map[string]string{"CLAUDE_CODE_USE_BEDROCK": "1"}, authenticated: true},
		{env: map[string]string{"CLAUDE_CODE_USE_ANTHROPIC_AWS": "1"}, authenticated: true},
	} {
		if err := checkAuthentication(func(name string) string { return tc.env[name] }); (err == nil) != tc.authenticated {
			t.Errorf("checkAuthentication() = %v, want success = %v", err, tc.authenticated)
		}
	}
	env := sdkEnvironment([]string{
		"CLAUDE_CODE_OAUTH_TOKEN=unused", "ANTHROPIC_AUTH_TOKEN=unused", "CLAUDE_CONFIG_DIR=/personal",
		"ANTHROPIC_API_KEY=fixture",
	}, "/sdk", "/run/claude")
	for _, forbidden := range []string{"CLAUDE_CONFIG_DIR=/personal", "CLAUDE_CODE_OAUTH_TOKEN=unused", "ANTHROPIC_AUTH_TOKEN=unused"} {
		if slices.Contains(env, forbidden) {
			t.Errorf("runner inherited %q", forbidden)
		}
	}
	for _, required := range []string{"CLAUDE_CONFIG_DIR=/sdk", "ANTHROPIC_API_KEY=fixture", "MOTHERSHIP_CLAUDE_EXECUTABLE=/run/claude"} {
		if !slices.Contains(env, required) {
			t.Errorf("runner missing %q", required)
		}
	}
}
