package codex

import (
	"context"
	"encoding/json"
	"fmt"
	"slices"
	"strings"

	"mothership-wm/services/desktopd/internal/agentprovider"
)

const maxTurnRequests = 32

type serverReply struct {
	frame  rpcMessage
	result any
	err    *rpcError
}

func (t *turnStream) handleRequest(ctx context.Context, frame rpcMessage) error {
	id := string(frame.ID)
	if t.requests[id] {
		return nil
	}
	if len(t.requests) == maxTurnRequests {
		return t.server.reply(ctx, frame, nil, &rpcError{Code: -32600, Message: "Mothership reached the per-turn request limit"})
	}
	// The private connection only handles one turn. Repeated frames for the
	// same request never repeat a native tool call or human decision.
	t.requests[id] = true
	switch frame.Method {
	case "item/commandExecution/requestApproval", "item/fileChange/requestApproval":
		summary, err := t.approvalSummary(frame)
		if err != nil {
			return t.server.reply(ctx, frame, nil, &rpcError{Code: -32602, Message: err.Error()})
		}
		go t.respond(ctx, frame, summary)
		return nil
	case "item/tool/call":
		go t.respond(ctx, frame, "")
		return nil
	case "item/permissions/requestApproval":
		return t.server.reply(ctx, frame, map[string]any{"permissions": map[string]any{}, "scope": "turn"}, nil)
	case "item/tool/requestUserInput":
		return t.server.reply(ctx, frame, map[string]any{"answers": map[string]any{}}, nil)
	default:
		return t.server.reply(ctx, frame, nil, &rpcError{Code: -32601, Message: "Codex request is unsupported in Mothership"})
	}
}

func (t *turnStream) respond(ctx context.Context, frame rpcMessage, summary string) {
	reply := serverReply{frame: frame}
	switch frame.Method {
	case "item/commandExecution/requestApproval", "item/fileChange/requestApproval":
		reply.result = map[string]string{"decision": t.decide(ctx, string(frame.ID), summary)}
	case "item/tool/call":
		text, err := t.invokeTool(ctx, frame.Params)
		if err != nil {
			text = err.Error()
		}
		reply.result = map[string]any{
			"contentItems": []map[string]string{{"type": "inputText", "text": text}},
			"success":      err == nil,
		}
	}
	select {
	case t.replies <- reply:
	case <-ctx.Done():
	}
}

func (t *turnStream) approvalSummary(frame rpcMessage) (string, error) {
	var params struct {
		Command, Cwd, GrantRoot, Reason, ItemID string
		NetworkApprovalContext                  *struct{ Host, Protocol string }
	}
	if err := json.Unmarshal(frame.Params, &params); err != nil {
		return "", fmt.Errorf("invalid Codex approval request: %w", err)
	}
	parts := []string{params.Command, params.Cwd, params.Reason}
	if frame.Method == "item/fileChange/requestApproval" {
		paths := t.filePaths[params.ItemID]
		if params.GrantRoot != "" || len(paths) == 0 {
			return "", nil
		}
		parts = append([]string{"Allow file changes"}, paths...)
		parts = append(parts, params.Reason)
	} else if network := params.NetworkApprovalContext; network != nil && network.Host != "" {
		parts = append(parts, "Network destination "+network.Protocol+": "+network.Host)
	} else if strings.TrimSpace(params.Command) == "" {
		return "", nil
	}
	return strings.Join(slices.DeleteFunc(parts, func(s string) bool { return s == "" }), "\n"), nil
}

func (t *turnStream) decide(ctx context.Context, id, summary string) string {
	if summary == "" || t.request.Approve == nil || len(t.request.Tools) > 0 {
		return "decline"
	}
	allow, err := t.request.Approve(ctx, agentprovider.Approval{
		ID: id, Summary: summary,
	})
	if err != nil || !allow {
		return "decline"
	}
	return "accept"
}

func (t *turnStream) invokeTool(ctx context.Context, raw json.RawMessage) (string, error) {
	var params struct {
		Tool, Namespace string
		Arguments       json.RawMessage
	}
	if err := json.Unmarshal(raw, &params); err != nil {
		return "", fmt.Errorf("invalid Codex tool request: %w", err)
	}
	if t.request.Mode == "plan" {
		switch params.Tool {
		case "get_work", "list_ships", "desktop_state", "desktop_commands":
		default:
			return "", fmt.Errorf("Mothership tool %q is unavailable in Codex plan mode", params.Tool)
		}
	}
	if params.Namespace != "" || t.request.CallTool == nil || !slices.ContainsFunc(t.request.Tools, func(tool agentprovider.Tool) bool {
		return tool.Name == params.Tool
	}) {
		return "", fmt.Errorf("Mothership tool %q is unavailable for this turn", params.Tool)
	}
	return t.request.CallTool(ctx, params.Tool, params.Arguments)
}
