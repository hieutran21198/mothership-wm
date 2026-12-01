// Package claude runs Claude Code through the official Agent SDK.
package claude

import (
	"bufio"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"sync"
	"syscall"
	"time"

	"mothership-wm/services/desktopd/internal/agentprovider"
)

type Provider struct {
	runner string
}

func New(runner string) *Provider {
	return &Provider{runner: runner}
}

var _ agentprovider.Provider = (*Provider)(nil)

// Available verifies local setup without contacting Anthropic or testing a credential.
func (p *Provider) Available() error {
	if !filepath.IsAbs(p.runner) {
		return errors.New("configure the absolute path to the Claude Agent SDK runner")
	}
	if info, err := os.Stat(p.runner); err != nil || !info.Mode().IsRegular() {
		return errors.New("Claude Agent SDK runner is missing")
	}
	if _, err := exec.LookPath("node"); err != nil {
		return errors.New("Node.js is required for the Claude Agent SDK")
	}
	manifest := filepath.Join(filepath.Dir(p.runner), "node_modules", "@anthropic-ai", "claude-agent-sdk", "package.json")
	if _, err := os.Stat(manifest); err != nil {
		return errors.New("install the optional Claude Agent SDK dependencies with npm ci beside the runner")
	}
	if _, err := p.executable(); err != nil {
		return err
	}
	return checkAuthentication(os.Getenv)
}

func (p *Provider) executable() (string, error) {
	if path := os.Getenv("MOTHERSHIP_CLAUDE_EXECUTABLE"); path != "" {
		if !filepath.IsAbs(path) {
			return "", errors.New("MOTHERSHIP_CLAUDE_EXECUTABLE must be absolute")
		}
		if _, err := exec.LookPath(path); err != nil {
			return "", errors.New("the configured Claude Code executable could not be run")
		}
		return path, nil
	}
	if path, err := exec.LookPath("claude"); err == nil {
		return path, nil
	}
	arch := runtime.GOARCH
	if arch == "amd64" {
		arch = "x64"
	}
	sdkPackages := filepath.Join(filepath.Dir(p.runner), "node_modules", "@anthropic-ai")
	for _, suffix := range []string{"", "-musl"} {
		name := "claude-agent-sdk-linux-" + arch + suffix
		if _, err := os.Stat(filepath.Join(sdkPackages, name, "package.json")); err == nil {
			return "", nil // The SDK resolves its bundled Claude Code.
		}
	}
	return "", errors.New("Claude Code is missing from PATH and the Agent SDK install")
}

func checkAuthentication(getenv func(string) string) error {
	for _, name := range []string{
		"CLAUDE_CODE_USE_BEDROCK", "CLAUDE_CODE_USE_ANTHROPIC_AWS", "CLAUDE_CODE_USE_VERTEX", "CLAUDE_CODE_USE_FOUNDRY",
	} {
		if getenv(name) == "1" {
			return nil
		}
	}
	if strings.TrimSpace(getenv("ANTHROPIC_API_KEY")) == "" {
		return errors.New("Claude Agent SDK requires a Console API key or supported cloud provider credentials")
	}
	return nil
}

type runMessage struct {
	Type         string               `json:"type"`
	Workspace    string               `json:"workspace"`
	SessionID    string               `json:"sessionId,omitempty"`
	Prompt       string               `json:"prompt"`
	Model        string               `json:"model,omitempty"`
	Effort       string               `json:"effort,omitempty"`
	Mode         string               `json:"mode,omitempty"`
	Speed        string               `json:"speed,omitempty"`
	Instructions string               `json:"instructions,omitempty"`
	Tools        []agentprovider.Tool `json:"tools"`
}

type runnerEvent struct {
	Type      string          `json:"type"`
	SessionID string          `json:"sessionId"`
	TurnID    string          `json:"turnId"`
	Text      string          `json:"text"`
	ID        string          `json:"id"`
	Name      string          `json:"name"`
	Input     json.RawMessage `json:"input"`
}

type runnerResponse struct {
	Type  string `json:"type"`
	ID    string `json:"id,omitempty"`
	Allow bool   `json:"allow,omitempty"`
	Text  string `json:"text"`
	Error bool   `json:"error"`
}

func (p *Provider) Run(ctx context.Context, request agentprovider.Request, emit func(agentprovider.Event) error) error {
	if err := ctx.Err(); err != nil {
		return err
	}
	if err := p.Available(); err != nil {
		return err
	}
	if !filepath.IsAbs(request.Workspace) {
		return errors.New("Claude Agent SDK requires an absolute workspace path")
	}
	// Let the SDK interrupt first. The separate process context is the fallback
	// if the SDK or its subprocess doesn't respond to the request.
	processCtx, kill := context.WithCancel(context.Background())
	defer kill()
	cmd, err := p.command(processCtx, request.Workspace)
	if err != nil {
		return err
	}
	return runProcess(ctx, cmd, kill, request, emit)
}

// ModelCatalog obtains the CLI's supported models through the SDK control
// channel without submitting a user message or saving a session.
func (p *Provider) ModelCatalog(ctx context.Context) ([]agentprovider.Model, error) {
	if err := p.Available(); err != nil {
		return nil, err
	}
	ctx, cancel := context.WithTimeout(ctx, 8*time.Second)
	defer cancel()
	cmd, err := p.command(ctx, "", "--models")
	if err != nil {
		return nil, err
	}
	output, err := cmd.Output()
	if ctx.Err() != nil {
		return nil, ctx.Err()
	}
	if err != nil {
		return nil, errors.New("could not read Claude's model catalog")
	}
	var models []agentprovider.Model
	if json.Unmarshal(output, &models) != nil {
		return nil, errors.New("Claude Agent SDK returned an invalid model catalog")
	}
	return models, nil
}

func (p *Provider) command(ctx context.Context, workspace string, flags ...string) (*exec.Cmd, error) {
	configDir, err := sdkConfigDir()
	if err != nil {
		return nil, fmt.Errorf("Claude Agent SDK state directory: %w", err)
	}
	executable, err := p.executable()
	if err != nil {
		return nil, err
	}
	if workspace == "" {
		workspace = configDir
	}
	cmd := exec.CommandContext(ctx, "node", append([]string{p.runner}, flags...)...)
	cmd.Dir = workspace
	cmd.Env = sdkEnvironment(os.Environ(), configDir, executable)
	cmd.SysProcAttr = &syscall.SysProcAttr{Setpgid: true}
	cmd.Cancel = func() error {
		err := syscall.Kill(-cmd.Process.Pid, syscall.SIGKILL)
		if errors.Is(err, syscall.ESRCH) {
			return os.ErrProcessDone
		}
		return err
	}
	cmd.WaitDelay = 2 * time.Second
	return cmd, nil
}

func sdkConfigDir() (string, error) {
	if dir := os.Getenv("MOTHERSHIP_CLAUDE_CONFIG_DIR"); dir != "" {
		if !filepath.IsAbs(dir) {
			return "", errors.New("MOTHERSHIP_CLAUDE_CONFIG_DIR must be absolute")
		}
		return dir, os.MkdirAll(dir, 0o700)
	}
	dir, err := os.UserConfigDir()
	if err != nil {
		return "", err
	}
	dir = filepath.Join(dir, "mothership", "claude-sdk")
	return dir, os.MkdirAll(dir, 0o700)
}

func sdkEnvironment(inherited []string, configDir, executable string) []string {
	env := make([]string, 0, len(inherited)+5)
	for _, variable := range inherited {
		name, _, _ := strings.Cut(variable, "=")
		switch name {
		case "CLAUDE_CONFIG_DIR", "CLAUDE_CODE_OAUTH_TOKEN", "ANTHROPIC_AUTH_TOKEN", "ANTHROPIC_PROFILE", "CLAUDECODE",
			"CLAUDE_CODE_DISABLE_BACKGROUND_TASKS", "CLAUDE_CODE_RESUME_INTERRUPTED_TURN", "CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC",
			"MOTHERSHIP_CLAUDE_EXECUTABLE":
			continue
		}
		env = append(env, variable)
	}
	return append(env,
		"CLAUDE_CONFIG_DIR="+configDir,
		"CLAUDE_CODE_DISABLE_BACKGROUND_TASKS=1",
		"CLAUDE_CODE_RESUME_INTERRUPTED_TURN=0",
		"CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC=1",
		"MOTHERSHIP_CLAUDE_EXECUTABLE="+executable,
	)
}

func runProcess(ctx context.Context, cmd *exec.Cmd, kill context.CancelFunc, request agentprovider.Request, emit func(agentprovider.Event) error) error {
	input, err := cmd.StdinPipe()
	if err != nil {
		return err
	}
	output, err := cmd.StdoutPipe()
	if err != nil {
		input.Close()
		return err
	}
	if err := cmd.Start(); err != nil {
		return fmt.Errorf("start Claude Agent SDK runner: %w", err)
	}
	defer input.Close()
	encoder := json.NewEncoder(input)
	var writeMu sync.Mutex
	write := func(message any) error {
		writeMu.Lock()
		defer writeMu.Unlock()
		return encoder.Encode(message)
	}

	callbacks, stopCallbacks := context.WithCancel(ctx)
	defer stopCallbacks()
	done := make(chan struct{})
	defer close(done)
	sent := make(chan struct{})
	go func() {
		select {
		case <-ctx.Done():
			// Start the deadline before writing in case the runner stopped reading stdin.
			timer := time.AfterFunc(3*time.Second, kill)
			defer timer.Stop()
			select {
			case <-sent:
			case <-done:
				return
			}
			if err := write(runnerResponse{Type: "interrupt"}); err != nil {
				kill()
			}
			<-done
		case <-done:
		}
	}()

	if err := write(runMessage{
		Type: "run", Workspace: request.Workspace, SessionID: request.SessionID, Prompt: request.Prompt,
		Model: request.Model, Effort: request.Effort, Mode: request.Mode, Speed: request.Speed,
		Instructions: request.Instructions, Tools: request.Tools,
	}); err != nil {
		kill()
		cmd.Wait()
		return fmt.Errorf("send Claude Agent SDK turn: %w", err)
	}
	close(sent)
	terminal, readErr := consumeEvents(callbacks, bufio.NewScanner(output), request, emit, write)
	stopCallbacks()
	if readErr != nil {
		kill()
	}
	// Close the command channel and bound the time the runner can spend
	// cleaning up its native child once no more events are needed.
	input.Close()
	timer := time.AfterFunc(3*time.Second, kill)
	defer timer.Stop()
	waitErr := cmd.Wait()
	if readErr != nil {
		return readErr
	}
	if terminal {
		return nil
	}
	if ctx.Err() != nil {
		return fmt.Errorf("Claude Agent SDK did not confirm interruption: %w", ctx.Err())
	}
	if waitErr != nil {
		return fmt.Errorf("Claude Agent SDK runner exited before completing the turn: %w", waitErr)
	}
	return errors.New("Claude Agent SDK stream closed without a turn result")
}

func consumeEvents(ctx context.Context, scanner *bufio.Scanner, request agentprovider.Request, emit func(agentprovider.Event) error, write func(any) error) (bool, error) {
	scanner.Buffer(make([]byte, 64*1024), 4*1024*1024)
	var requests sync.Map
	for scanner.Scan() {
		var event runnerEvent
		if json.Unmarshal(scanner.Bytes(), &event) != nil {
			return false, errors.New("Claude Agent SDK runner returned an invalid event")
		}
		switch event.Type {
		case "tool", "approval":
			callback, cancel := context.WithCancel(ctx)
			if _, loaded := requests.LoadOrStore(event.ID, cancel); loaded {
				cancel()
				return false, errors.New("Claude Agent SDK runner duplicated a pending request")
			}
			go func() {
				defer requests.Delete(event.ID)
				defer cancel()
				respond(callback, event, request, write)
			}()
		case "withdraw":
			if cancel, ok := requests.Load(event.ID); ok {
				cancel.(context.CancelFunc)()
			}
		case "failure":
			return false, fmt.Errorf("Claude Agent SDK: %s", event.Text)
		case string(agentprovider.Session), string(agentprovider.Started), string(agentprovider.Delta),
			string(agentprovider.Activity), string(agentprovider.Completed), string(agentprovider.Interrupted):
			kind := agentprovider.Kind(event.Type)
			if err := emit(agentprovider.Event{Kind: kind, SessionID: event.SessionID, TurnID: event.TurnID, Text: event.Text}); err != nil {
				return false, err
			}
			if kind == agentprovider.Completed || kind == agentprovider.Interrupted {
				return true, nil
			}
		default:
			return false, errors.New("Claude Agent SDK runner returned an unknown event")
		}
	}
	return false, scanner.Err()
}

func respond(ctx context.Context, event runnerEvent, request agentprovider.Request, write func(any) error) {
	response := runnerResponse{Type: "response", ID: event.ID}
	switch event.Type {
	case "tool":
		response.Error = true
		response.Text = "Mothership tool is unavailable in this session."
		if request.CallTool != nil && ctx.Err() == nil {
			text, err := request.CallTool(ctx, event.Name, event.Input)
			response.Text = text
			response.Error = err != nil
			if err != nil {
				response.Text = err.Error()
			}
		}
	case "approval":
		if request.Approve != nil && ctx.Err() == nil {
			allow, err := request.Approve(ctx, agentprovider.Approval{ID: event.ID, Summary: event.Text})
			response.Allow = allow && err == nil
		}
	}
	if ctx.Err() == nil {
		_ = write(response)
	}
}
