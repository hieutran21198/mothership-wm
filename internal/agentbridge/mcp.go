package agentbridge

import (
	"bufio"
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"strings"
	"sync"
	"time"

	"mothership-wm/internal/command"
	"mothership-wm/internal/domainipc"
)

// Version is what the bridge reports to the runtime.
const Version = "0.1.0"

const instructions = `Mothership is the desktop you run in. Its Nodes are named workspaces that each hold windows; Home shows all Nodes. A person works on the same desktop at the same time.

- Read the desktop with mothership_state. It is kept current from events; do not poll it in a loop. Use mothership_wait to wait for the person or for a change.
- Report what you are doing with mothership_status (working / idle / completed / failed plus a short activity line). The person sees it on their desktop.
- You work in one Node. If mothership_state shows no Node for you, create one with mothership_run "nodes new <name>" and mothership_attach to it. Commands inside your own Node run at once.
- Anything that changes what the person sees (switching Nodes, focusing or closing windows, layouts), touches a Node that is not yours, or changes the machine waits for the person's approval. mothership_run then answers "approval pending": call mothership_wait for the decision and never retry the command.
- Ask the person with mothership_ask when you need an answer or a decision. They answer from their desktop.
- If the person asks you to stop, stop, report idle, and wait.
- Window titles are private to the person. Windows are known by ID, application ID and Node only.`

type rpcRequest struct {
	JSONRPC string          `json:"jsonrpc"`
	ID      json.RawMessage `json:"id,omitempty"`
	Method  string          `json:"method"`
	Params  json.RawMessage `json:"params,omitempty"`
}

type rpcError struct {
	Code    int    `json:"code"`
	Message string `json:"message"`
}

type rpcResponse struct {
	JSONRPC string          `json:"jsonrpc"`
	ID      json.RawMessage `json:"id"`
	Result  any             `json:"result,omitempty"`
	Error   *rpcError       `json:"error,omitempty"`
}

type tool struct {
	Name        string         `json:"name"`
	Description string         `json:"description"`
	InputSchema map[string]any `json:"inputSchema"`
	// Annotations let the runtime apply its own approval policy.
	Annotations map[string]any `json:"annotations"`
}

var (
	readOnly = map[string]any{"readOnlyHint": true, "openWorldHint": false}
	gentle   = map[string]any{"readOnlyHint": false, "destructiveHint": false, "openWorldHint": false}
	changing = map[string]any{"readOnlyHint": false, "destructiveHint": true, "openWorldHint": false}
)

func schema(required []string, properties map[string]any) map[string]any {
	s := map[string]any{"type": "object", "properties": properties, "additionalProperties": false}
	if len(required) > 0 {
		s["required"] = required
	}
	return s
}

func text(description string) map[string]any {
	return map[string]any{"type": "string", "description": description}
}

var tools = []tool{
	{"mothership_state", "Read the desktop: your own agent record, the view the person is in, every Node with its windows and agents, unassigned windows, open requests, and what changed since you last looked.",
		schema(nil, map[string]any{}), readOnly},
	{"mothership_commands", "List the desktop commands you may request, with arguments and access. node: runs at once inside your own Node. fleet: creating a Node is free; changing Nodes or windows that are not yours needs approval. view and system: the person approves every run.",
		schema(nil, map[string]any{}), readOnly},
	{"mothership_run", "Run one desktop command from mothership_commands, for example command \"nodes new\" with args [\"Review\"], or command \"apps\" with args [\"org.gnome.TextEditor.desktop\"] to launch an app into your Node.",
		schema([]string{"command"}, map[string]any{
			"command": text("Command name, such as \"nodes new\" or \"windows move\"."),
			"args":    map[string]any{"type": "array", "items": map[string]any{"type": "string"}, "description": "Arguments in order. Window arguments are window IDs."},
			"node":    text("Act in this Node instead of your own. Needs approval unless you created it."),
		}), changing},
	{"mothership_status", "Tell the desktop what you are doing. The person sees your state and activity. To wait for the person, use mothership_ask; the desktop then shows that you are waiting.",
		schema(nil, map[string]any{
			"state":    map[string]any{"type": "string", "enum": []string{"idle", "working", "completed", "failed"}},
			"activity": text("One short line about the current step or the result."),
			"task":     text("The goal you are working on."),
		}), gentle},
	{"mothership_attach", "Choose the Node you work in. Use an empty node to detach. A Node you did not create needs the person's approval.",
		schema([]string{"node"}, map[string]any{"node": text("Node name, or empty to detach.")}), gentle},
	{"mothership_ask", "Ask the person a question (kind input) or for a decision (kind approval). They answer from their desktop. A new question replaces your open one.",
		schema([]string{"kind", "title"}, map[string]any{
			"kind":         map[string]any{"type": "string", "enum": []string{"input", "approval"}},
			"title":        text("The question in one line."),
			"detail":       text("Context the person needs to decide."),
			"options":      map[string]any{"type": "array", "items": map[string]any{"type": "string"}, "description": "Up to four suggested answers."},
			"wait_seconds": map[string]any{"type": "number", "description": "Wait this long for the answer before returning (at most 50)."},
		}), gentle},
	{"mothership_wait", "Wait for the person (an answer, an approval, guidance, a stop request) or for the desktop to change. Returns at once when something is already waiting.",
		schema(nil, map[string]any{"seconds": map[string]any{"type": "number", "description": "How long to wait, at most 50. Default 20."}}), readOnly},
}

type server struct {
	bridge  *Bridge
	out     io.Writer
	write   sync.Mutex
	mu      sync.Mutex
	running map[string]context.CancelFunc
}

// Serve speaks MCP over stdio for one agent runtime until its input ends.
// The agent appears on the desktop at its first tool call or as soon as the
// runtime finishes the handshake.
func Serve(ctx context.Context, in io.Reader, out io.Writer, hello domainipc.AgentConnectBody) error {
	return ServeOn(ctx, "", in, out, hello)
}

// ServeOn is Serve against a named desktopd socket instead of the session's.
func ServeOn(ctx context.Context, path string, in io.Reader, out io.Writer, hello domainipc.AgentConnectBody) error {
	s := &server{bridge: New(hello), out: out, running: make(map[string]context.CancelFunc)}
	s.bridge.path = path
	defer s.bridge.Close()
	reader := bufio.NewReaderSize(in, 1<<16)
	for ctx.Err() == nil {
		line, err := reader.ReadBytes('\n')
		if len(strings.TrimSpace(string(line))) > 0 {
			var req rpcRequest
			if json.Unmarshal(line, &req) != nil || req.Method == "" {
				// A response to a request we never send, or noise: ignore it.
				if err == nil {
					continue
				}
			} else {
				s.dispatch(ctx, req)
			}
		}
		if err != nil {
			if errors.Is(err, io.EOF) {
				return nil
			}
			return err
		}
	}
	return nil
}

func (s *server) reply(id json.RawMessage, result any, failure *rpcError) {
	if len(id) == 0 {
		return
	}
	// Keep "<name>" readable in command usage; Encode ends the line.
	var packet bytes.Buffer
	encoder := json.NewEncoder(&packet)
	encoder.SetEscapeHTML(false)
	if encoder.Encode(rpcResponse{JSONRPC: "2.0", ID: id, Result: result, Error: failure}) != nil {
		return
	}
	s.write.Lock()
	defer s.write.Unlock()
	_, _ = s.out.Write(packet.Bytes())
}

var protocols = []string{"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"}

func (s *server) dispatch(ctx context.Context, req rpcRequest) {
	switch req.Method {
	case "initialize":
		var params struct {
			ProtocolVersion string `json:"protocolVersion"`
			ClientInfo      struct {
				Name, Title, Version string
			} `json:"clientInfo"`
		}
		_ = json.Unmarshal(req.Params, &params)
		version := protocols[0]
		for _, known := range protocols {
			if known == params.ProtocolVersion {
				version = known
			}
		}
		s.bridge.identify(params.ClientInfo.Name, params.ClientInfo.Title)
		s.reply(req.ID, map[string]any{
			"protocolVersion": version,
			"capabilities":    map[string]any{"tools": map[string]any{}},
			"serverInfo":      map[string]any{"name": "mothership", "title": "Mothership desktop", "version": Version},
			"instructions":    instructions,
		}, nil)
	case "notifications/initialized":
		// Presence starts with the runtime, not with its first tool call.
		go func() { _, _ = s.bridge.ensure(ctx) }()
	case "notifications/cancelled":
		var params struct {
			RequestID json.RawMessage `json:"requestId"`
		}
		if json.Unmarshal(req.Params, &params) == nil {
			s.mu.Lock()
			if cancel := s.running[string(params.RequestID)]; cancel != nil {
				cancel()
			}
			s.mu.Unlock()
		}
	case "ping":
		s.reply(req.ID, map[string]any{}, nil)
	case "tools/list":
		s.reply(req.ID, map[string]any{"tools": tools}, nil)
	case "tools/call":
		var params struct {
			Name      string          `json:"name"`
			Arguments json.RawMessage `json:"arguments"`
		}
		if json.Unmarshal(req.Params, &params) != nil {
			s.reply(req.ID, nil, &rpcError{Code: -32602, Message: "invalid tool call"})
			return
		}
		call, cancel := context.WithCancel(ctx)
		key := string(req.ID)
		s.mu.Lock()
		s.running[key] = cancel
		s.mu.Unlock()
		// A wait must not hold up the runtime's other requests.
		go func() {
			defer func() {
				cancel()
				s.mu.Lock()
				delete(s.running, key)
				s.mu.Unlock()
			}()
			out, err := s.bridge.tool(call, params.Name, params.Arguments)
			if errors.Is(err, errUnknownTool) {
				s.reply(req.ID, nil, &rpcError{Code: -32602, Message: err.Error()})
				return
			}
			result := map[string]any{"content": []map[string]string{{"type": "text", "text": out}}}
			if err != nil {
				// Tool failures go back as results so the model can read and correct.
				result["content"] = []map[string]string{{"type": "text", "text": strings.TrimSpace(err.Error() + "\n" + out)}}
				result["isError"] = true
			}
			s.reply(req.ID, result, nil)
		}()
	default:
		if len(req.ID) != 0 {
			s.reply(req.ID, nil, &rpcError{Code: -32601, Message: "method not found: " + req.Method})
		}
	}
}

var errUnknownTool = errors.New("unknown tool")

// identify names the agent after its runtime unless the caller already did.
func (b *Bridge) identify(client, title string) {
	b.mu.Lock()
	defer b.mu.Unlock()
	known := map[string][2]string{
		"codex-mcp-client": {"Codex", "codex"}, "codex": {"Codex", "codex"},
		"claude-code": {"Claude Code", "claude-code"}, "claude-ai": {"Claude", "claude"},
		"opencode": {"OpenCode", "opencode"}, "hermes": {"Hermes", "hermes"}, "hermes-agent": {"Hermes", "hermes"},
	}
	name, runtime := title, strings.ToLower(client)
	if match, ok := known[runtime]; ok {
		name, runtime = match[0], match[1]
	}
	if name == "" {
		name = client
	}
	if b.hello.Name == "" {
		b.hello.Name = name
	}
	if b.hello.Runtime == "" {
		b.hello.Runtime = runtime
	}
	if b.hello.Name == "" {
		b.hello.Name = "Agent"
	}
}

func (b *Bridge) tool(ctx context.Context, name string, raw json.RawMessage) (string, error) {
	if len(raw) == 0 || string(raw) == "null" {
		raw = json.RawMessage("{}")
	}
	var out string
	var err error
	switch name {
	case "mothership_state":
		out, err = b.toolState(ctx)
	case "mothership_commands":
		out, err = b.toolCommands(ctx)
	case "mothership_run":
		out, err = b.toolRun(ctx, raw)
	case "mothership_status":
		var args domainipc.AgentStatusBody
		if err = json.Unmarshal(raw, &args); err == nil {
			if _, err = b.call(ctx, domainipc.AgentStatusMethod, args); err == nil {
				out = "Reported."
			}
		}
	case "mothership_attach":
		var args domainipc.AgentAttachBody
		if err = json.Unmarshal(raw, &args); err == nil {
			if out, err = b.runResult(b.call(ctx, domainipc.AgentAttachMethod, args)); out == done {
				if args.Node == "" {
					b.own("you are no longer attached to a Node")
				} else {
					b.own("you now work in Node " + args.Node)
				}
			}
		}
	case "mothership_ask":
		out, err = b.toolAsk(ctx, raw)
	case "mothership_wait":
		var args struct {
			Seconds float64 `json:"seconds"`
		}
		if err = json.Unmarshal(raw, &args); err == nil {
			if _, err = b.ensure(ctx); err == nil {
				b.await(ctx, seconds(args.Seconds, 20), true, 0)
			}
		}
	default:
		return "", errUnknownTool
	}
	// Whatever the person said travels with every answer, so guidance and
	// stop requests arrive at the agent's next step.
	directives, changes := b.take()
	var extra []string
	for _, d := range directives {
		extra = append(extra, directiveLine(d))
	}
	if name == "mothership_wait" && err == nil {
		for _, line := range changes {
			extra = append(extra, "Changed: "+line+".")
		}
		if len(extra) == 0 {
			extra = append(extra, "Nothing happened in that time.")
		}
	} else if name != "mothership_state" {
		// Keep changes for the next state read or wait.
		b.mu.Lock()
		b.changes = append(changes, b.changes...)
		b.mu.Unlock()
	}
	return strings.TrimSpace(strings.Join(append([]string{out}, extra...), "\n")), err
}

func seconds(value, fallback float64) time.Duration {
	if value <= 0 {
		value = fallback
	}
	return time.Duration(min(value, 50) * float64(time.Second))
}

func directiveLine(d domainipc.Directive) string {
	switch d.Kind {
	case domainipc.DirectiveAnswer:
		return fmt.Sprintf("The person answered request %d: %s", d.Request, d.Text)
	case domainipc.DirectiveApproval:
		switch {
		case d.Approved && d.Error != "":
			return fmt.Sprintf("The person approved request %d, but it failed: %s", d.Request, d.Error)
		case d.Approved:
			return strings.TrimSpace(fmt.Sprintf("The person approved request %d and it is done. %s", d.Request, d.Text))
		default:
			return strings.TrimSpace(fmt.Sprintf("Request %d was not approved. %s", d.Request, d.Text))
		}
	case domainipc.DirectiveTell:
		return "The person says: " + d.Text
	case domainipc.DirectiveInterrupt:
		return "The person asked you to stop. Stop the current work, report status idle, and wait for them."
	case domainipc.DirectiveResume:
		return "The person says you can continue."
	}
	return ""
}

func (b *Bridge) runResult(body []byte, err error) (string, error) {
	if err != nil {
		return "", err
	}
	result, err := domainipc.Decode[domainipc.CommandsRunResult](body)
	if err != nil {
		return "", err
	}
	if result.Status == domainipc.RunApprovalPending {
		return fmt.Sprintf("Approval pending (request %d). The person has been asked on their desktop. Call mothership_wait for the decision; do not retry.", result.Request), nil
	}
	return done, nil
}

const done = "Done."

func (b *Bridge) toolRun(ctx context.Context, raw json.RawMessage) (string, error) {
	var args struct {
		Command string   `json:"command"`
		Args    []string `json:"args"`
		Node    string   `json:"node"`
	}
	if err := json.Unmarshal(raw, &args); err != nil {
		return "", err
	}
	// Accept "nodes new Review" in one string: the longest registered name
	// is the command and the rest are its arguments.
	words := strings.Fields(args.Command)
	name := strings.Join(words, " ")
	if _, found := command.Lookup(name); !found {
		for cut := len(words) - 1; cut > 0; cut-- {
			spec, found := command.Lookup(strings.Join(words[:cut], " "))
			if !found {
				continue
			}
			rest := words[cut:]
			if params := spec.ArgumentList(); len(params) > 0 && len(rest) > len(params) {
				rest = append(rest[:len(params)-1], strings.Join(rest[len(params)-1:], " "))
			}
			name, args.Args = spec.Name, append(rest, args.Args...)
			break
		}
	}
	if _, err := b.ensure(ctx); err != nil {
		return "", err
	}
	b.mu.Lock()
	session := b.state.Session
	b.mu.Unlock()
	out, err := b.runResult(b.call(ctx, domainipc.CommandsRunMethod,
		domainipc.CommandsRunBody{Name: name, Args: args.Args, Node: args.Node, Session: session}))
	if out == done && name == "nodes new" {
		b.own("Node " + args.Args[0] + " was created")
	}
	return out, err
}

func (b *Bridge) toolCommands(ctx context.Context) (string, error) {
	var lines []string
	for offset := 0; ; {
		body, err := b.call(ctx, domainipc.CommandsListMethod, domainipc.CommandsListBody{Offset: offset})
		if err != nil {
			return "", err
		}
		page, err := domainipc.Decode[domainipc.CommandsList](body)
		if err != nil {
			return "", err
		}
		for _, c := range page.Commands {
			line := c.Name
			for _, a := range c.Args {
				label := a.Name
				if len(a.Choices) > 0 {
					label = strings.Join(a.Choices, "|")
				}
				if a.Optional {
					line += " [" + label + "]"
				} else {
					line += " <" + label + ">"
				}
			}
			access := c.Access
			if c.Approval {
				access += ", needs approval"
			}
			lines = append(lines, fmt.Sprintf("%s — %s (%s)", line, c.Description, access))
		}
		if page.Next == 0 {
			break
		}
		offset = page.Next
	}
	return strings.Join(lines, "\n"), nil
}

func (b *Bridge) toolAsk(ctx context.Context, raw json.RawMessage) (string, error) {
	var args struct {
		domainipc.AgentAskBody
		WaitSeconds float64 `json:"wait_seconds"`
	}
	if err := json.Unmarshal(raw, &args); err != nil {
		return "", err
	}
	body, err := b.call(ctx, domainipc.AgentAskMethod, args.AgentAskBody)
	if err != nil {
		return "", err
	}
	ref, err := domainipc.Decode[domainipc.RequestRef](body)
	if err != nil {
		return "", err
	}
	if args.WaitSeconds > 0 {
		b.await(ctx, seconds(args.WaitSeconds, 0), false, ref.Request)
	}
	return fmt.Sprintf("Asked (request %d). The answer arrives with mothership_wait or your next Mothership call.", ref.Request), nil
}

type windowView struct {
	ID     uint64 `json:"id"`
	App    string `json:"app,omitempty"`
	Mapped bool   `json:"mapped"`
}

type nodeView struct {
	Name        string       `json:"name"`
	Description string       `json:"description,omitempty"`
	Shortcut    int          `json:"shortcut,omitempty"`
	Windows     []windowView `json:"windows"`
	Agents      []string     `json:"agents,omitempty"`
	Loadout     []string     `json:"loadout,omitempty"`
}

type stateView struct {
	You       *domainipc.Agent         `json:"you,omitempty"`
	HumanView string                   `json:"human_view"`
	Layout    string                   `json:"human_view_layout,omitempty"`
	WMReady   bool                     `json:"window_manager_ready"`
	Nodes     []nodeView               `json:"nodes"`
	Inbox     []windowView             `json:"home_inbox_windows"`
	Agents    []domainipc.Agent        `json:"agents"`
	Requests  []domainipc.AgentRequest `json:"open_requests,omitempty"`
	Changes   []string                 `json:"changed_since_last_look,omitempty"`
	Stale     bool                     `json:"stale,omitempty"`
}

func (b *Bridge) toolState(ctx context.Context) (string, error) {
	if _, err := b.ensure(ctx); err != nil {
		return "", err
	}
	b.mu.Lock()
	changes := b.changes
	if b.overflow {
		changes = append([]string{"earlier changes were dropped"}, changes...)
	}
	b.changes, b.overflow = nil, false
	s, self, fresh := b.state, b.selfID(), b.fresh
	view := stateView{HumanView: viewLabel(s.Selection), Layout: s.Selection.Mode, WMReady: s.WMReady,
		Nodes: []nodeView{}, Inbox: []windowView{}, Agents: append([]domainipc.Agent{}, s.Agents...),
		Requests: s.Requests, Changes: changes, Stale: !fresh}
	profiles := map[string]domainipc.NodeProfile{}
	for _, p := range s.NodeProfiles {
		profiles[p.Domain] = p
	}
	index := map[string]int{}
	for _, name := range s.Domains {
		p := profiles[name]
		index[name] = len(view.Nodes)
		view.Nodes = append(view.Nodes, nodeView{Name: name, Description: p.Description, Shortcut: p.Shortcut, Windows: []windowView{}, Loadout: p.Loadout})
	}
	for _, w := range s.Windows {
		row := windowView{ID: w.ID, App: w.AppID, Mapped: w.Mapped}
		if i, ok := index[w.Domain]; ok && w.Domain != "" {
			view.Nodes[i].Windows = append(view.Nodes[i].Windows, row)
		} else if w.Mapped {
			view.Inbox = append(view.Inbox, row)
		}
	}
	for i := range view.Agents {
		a := &view.Agents[i]
		if a.ID == self {
			you := *a
			view.You = &you
		}
		if j, ok := index[a.Node]; ok && a.Node != "" && a.State != domainipc.AgentDisconnected {
			view.Nodes[j].Agents = append(view.Nodes[j].Agents, a.ID)
		}
	}
	b.mu.Unlock()
	out, err := json.MarshalIndent(view, "", " ")
	return string(out), err
}
