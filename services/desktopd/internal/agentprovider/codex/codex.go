// Package codex connects desktopd to an installed Codex App Server over stdio.
package codex

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"

	"mothership-wm/services/desktopd/internal/agentprovider"
)

type Provider struct {
	executable string
}

var _ agentprovider.Provider = (*Provider)(nil)

func New(executable string) *Provider {
	if executable == "" {
		executable = "codex"
	}
	return &Provider{executable: executable}
}

func (p *Provider) Available() error {
	_, err := p.resolveExecutable()
	return err
}

func (p *Provider) resolveExecutable() (string, error) {
	executable, err := exec.LookPath(p.executable)
	if err != nil {
		return "", fmt.Errorf("find Codex executable: %w", err)
	}
	return filepath.Abs(executable)
}

func (p *Provider) Run(ctx context.Context, request agentprovider.Request, emit func(agentprovider.Event) error) error {
	if err := ctx.Err(); err != nil {
		return err
	}
	if err := validateRequest(request); err != nil {
		return err
	}
	executable, err := p.resolveExecutable()
	if err != nil {
		return err
	}
	server, err := openServer(executable, request.Workspace)
	if err != nil {
		return err
	}
	defer server.close()
	if err := server.initialize(ctx); err != nil {
		return err
	}
	if err := server.checkAccount(ctx); err != nil {
		return err
	}
	thread, err := server.loadThread(ctx, request)
	if err != nil {
		return err
	}
	if err := emit(agentprovider.Event{Kind: agentprovider.Session, SessionID: thread.ID}); err != nil {
		return err
	}
	return runTurn(ctx, server, request, thread, emit)
}

func validateRequest(r agentprovider.Request) error {
	if !filepath.IsAbs(r.Workspace) {
		return errors.New("Codex requires an absolute workspace directory")
	}
	if info, err := os.Stat(r.Workspace); err != nil || !info.IsDir() {
		return errors.New("Codex workspace is unavailable")
	}
	if strings.TrimSpace(r.Prompt) == "" {
		return errors.New("Codex requires a prompt")
	}
	switch r.Mode {
	case "", "default", "plan":
	default:
		return fmt.Errorf("Codex collaboration mode %q is unsupported", r.Mode)
	}
	if r.CallTool == nil && len(r.Tools) > 0 {
		return errors.New("Codex tool dispatch is unavailable")
	}
	return nil
}

type accountInfo struct {
	Account            *struct{ Type string }
	RequiresOpenAIAuth bool `json:"requiresOpenaiAuth"`
}

func (s *appServer) readAccount(ctx context.Context) (accountInfo, error) {
	var info accountInfo
	err := s.call(ctx, "account/read", map[string]bool{"refreshToken": false}, &info)
	return info, err
}

func (s *appServer) checkAccount(ctx context.Context) error {
	info, err := s.readAccount(ctx)
	if err != nil {
		return err
	}
	if info.RequiresOpenAIAuth && info.Account == nil {
		return errors.New("Codex has no active account. Run codex login to connect an account")
	}
	return nil
}

type nativeThread struct {
	ID    string
	Model string
}

func (s *appServer) loadThread(ctx context.Context, r agentprovider.Request) (nativeThread, error) {
	config := map[string]any{"agents.enabled": false, "features.multi_agent": false, "features.multi_agent_v2": false}
	approval, sandbox := "on-request", "workspace-write"
	if len(r.Tools) > 0 {
		approval, sandbox = "never", "read-only"
		if err := s.restrictHomeTools(ctx, r.Workspace, config); err != nil {
			return nativeThread{}, err
		}
	}
	params := map[string]any{
		"cwd": r.Workspace, "approvalPolicy": approval, "sandbox": sandbox,
		"approvalsReviewer": "user", "config": config,
	}
	if r.Model != "" {
		params["model"] = r.Model
	}
	if r.Effort != "" {
		config["model_reasoning_effort"] = r.Effort
	}
	if r.Speed != "" {
		params["serviceTier"] = r.Speed
	}
	if r.Instructions != "" {
		params["developerInstructions"] = r.Instructions
	}

	method := "thread/start"
	if r.SessionID != "" {
		method = "thread/resume"
		params["threadId"] = r.SessionID
		params["excludeTurns"] = true
		// Codex reloads dynamic tools from its own thread history. This turn's
		// allowlist still governs which restored tools may be called.
	} else if len(r.Tools) > 0 {
		tools := make([]dynamicTool, 0, len(r.Tools))
		for _, tool := range r.Tools {
			tools = append(tools, dynamicTool{"function", tool.Name, tool.Description, tool.InputSchema})
		}
		params["dynamicTools"] = tools
	}
	var result struct {
		Thread         struct{ ID string }
		Model          string
		ApprovalPolicy json.RawMessage
		Sandbox        struct{ Type string }
	}
	if err := s.call(ctx, method, params, &result); err != nil {
		return nativeThread{}, err
	}
	if result.Thread.ID == "" || r.SessionID != "" && result.Thread.ID != r.SessionID {
		return nativeThread{}, errors.New("Codex returned an unexpected thread identifier")
	}
	if len(r.Tools) > 0 && (result.Sandbox.Type != "readOnly" || string(result.ApprovalPolicy) != `"never"`) {
		return nativeThread{}, errors.New("Codex Home requires the read-only sandbox with shell approvals disabled")
	}
	if len(r.Tools) == 0 && result.Sandbox.Type != "workspaceWrite" && result.Sandbox.Type != "readOnly" {
		return nativeThread{}, errors.New("Codex ship requires a workspace-write or read-only sandbox")
	}
	return nativeThread{result.Thread.ID, result.Model}, nil
}

func (s *appServer) restrictHomeTools(ctx context.Context, workspace string, config map[string]any) error {
	config["features.shell_tool"] = false
	config["features.plugins"] = false
	var result struct {
		Config struct {
			MCPServers map[string]struct{ Enabled *bool } `json:"mcp_servers"`
		}
	}
	if err := s.call(ctx, "config/read", map[string]string{"cwd": workspace}, &result); err != nil {
		return err
	}
	for name, server := range result.Config.MCPServers {
		if server.Enabled != nil && !*server.Enabled {
			continue
		}
		if strings.Contains(name, ".") {
			return fmt.Errorf("Codex Home cannot scope the configured MCP server %q", name)
		}
		config["mcp_servers."+name+".enabled"] = false
	}
	return nil
}

type dynamicTool struct {
	Type        string          `json:"type"`
	Name        string          `json:"name"`
	Description string          `json:"description"`
	InputSchema json.RawMessage `json:"inputSchema"`
}

func turnParams(r agentprovider.Request, thread nativeThread) (map[string]any, error) {
	params := map[string]any{
		"threadId": thread.ID,
		"input": []map[string]any{{
			"type": "text", "text": r.Prompt, "text_elements": []any{},
		}},
	}
	if r.Model != "" {
		params["model"] = r.Model
	}
	if r.Effort != "" {
		params["effort"] = r.Effort
	}
	if r.Speed != "" {
		params["serviceTierForTurn"] = r.Speed
	}
	if r.Mode != "" {
		model := r.Model
		if model == "" {
			model = thread.Model
		}
		if model == "" {
			return nil, errors.New("Codex collaboration mode requires a resolved model")
		}
		settings := map[string]any{"model": model}
		if r.Effort != "" {
			settings["reasoning_effort"] = r.Effort
		}
		if r.Instructions != "" && r.Mode == "default" {
			settings["developer_instructions"] = r.Instructions
		}
		params["collaborationMode"] = map[string]any{"mode": r.Mode, "settings": settings}
	}
	return params, nil
}
