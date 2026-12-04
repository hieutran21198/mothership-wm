package app

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"maps"
	"strconv"

	"mothership-wm/internal/command"
	"mothership-wm/internal/domainipc"
	"mothership-wm/services/desktopd/internal/agentprovider"
	"mothership-wm/services/desktopd/internal/domain"
)

var coordinatorDesktopTools = []agentprovider.Tool{
	{Name: "desktop_state", Description: "Read the current desktop view, Nodes and windows. Window IDs are valid only in the current desktop session.", InputSchema: json.RawMessage(`{"type":"object","properties":{},"additionalProperties":false}`)},
	{Name: "desktop_commands", Description: "List the Mothership commands Home can request and their ordered arguments. Every command requires the operator's approval in Comms.", InputSchema: json.RawMessage(`{"type":"object","properties":{},"additionalProperties":false}`)},
	{Name: "desktop_run", Description: "Request one Mothership command the operator asked for. It runs only after the operator approves the exact action in Comms. Use desktop_commands first. For apps use the installed desktop entry ID, such as brave-browser.desktop. The optional Node is usable with app and other Node-local commands. For window actions name the current window ID when the command accepts one.", InputSchema: json.RawMessage(`{"type":"object","properties":{"command":{"type":"string"},"args":{"type":"array","items":{"type":"string"}},"node":{"type":"string"}},"required":["command"],"additionalProperties":false}`)},
}

type coordinatorDesktopRequest struct {
	Command string   `json:"command"`
	Args    []string `json:"args,omitempty"`
	Node    string   `json:"node,omitempty"`
}

// UseCoordinatorDesktop supplies the same Panel relay used by external agents.
func (s *Service) UseCoordinatorDesktop(run func(domainipc.ShellRun) error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	s.coordinatorDesktop = run
}

func (s *Service) homeDesktopTool(ctx context.Context, run *providerRun, name string, args json.RawMessage) (string, error) {
	if name == "desktop_run" {
		request, err := domainipc.Decode[coordinatorDesktopRequest](args)
		if err != nil {
			return "", errors.New("give one Mothership command and its ordered arguments")
		}
		return s.runHomeDesktopCommand(ctx, run, request)
	}
	if _, err := domainipc.Decode[domainipc.Empty](args); err != nil {
		return "", errors.New("this desktop tool takes no arguments")
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if err := s.checkHomeDesktopTurn(ctx, run); err != nil {
		return "", err
	}
	if name == "desktop_commands" {
		commands := AgentCommands()
		for i := range commands {
			commands[i].Approval = true
			for j := range commands[i].Args {
				if commands[i].Args[j].Type == "window" {
					commands[i].Args[j].Optional = false
				}
			}
		}
		return desktopToolJSON(commands)
	}
	return desktopToolJSON(s.homeDesktopState())
}

func desktopToolJSON(value any) (string, error) {
	payload, err := json.Marshal(value)
	return string(payload), err
}

func (s *Service) checkHomeDesktopTurn(ctx context.Context, run *providerRun) error {
	if err := ctx.Err(); err != nil {
		return err
	}
	if run.desktop == nil || !run.operatorInput || run.stopping || run.terminal != "" || s.coordinatorPreview.native.runs[0] != run {
		return errors.New("desktop tools are available only in the active operator turn in Home")
	}
	return nil
}

type homeDesktopWindow struct {
	ID     uint64 `json:"id"`
	App    string `json:"app,omitempty"`
	Node   string `json:"node,omitempty"`
	Mapped bool   `json:"mapped"`
}

func (s *Service) homeDesktopState() any {
	state := struct {
		Ready   bool                `json:"ready"`
		View    string              `json:"view"`
		Layout  string              `json:"layout,omitempty"`
		Nodes   []string            `json:"nodes"`
		Windows []homeDesktopWindow `json:"windows"`
	}{Ready: s.ready, View: "unknown", Nodes: s.names.Names(), Windows: []homeDesktopWindow{}}
	selection := s.currentSelection()
	if selection.Kind == SelectionAcknowledged {
		state.View, state.Layout = desktopViewLabel(selection), selection.Mode
	}
	if s.ready {
		for _, w := range s.active.Windows() {
			state.Windows = append(state.Windows, homeDesktopWindow{w.ID, providerPacketText(w.AppID, 160), w.Domain, w.Mapped})
		}
	}
	return state
}

func desktopViewLabel(selection Selection) string {
	switch {
	case selection.DefaultNode:
		return "Default Node"
	case selection.Home:
		return "Home"
	default:
		return "Node " + selection.Domain
	}
}

func (s *Service) runHomeDesktopCommand(ctx context.Context, run *providerRun, input coordinatorDesktopRequest) (string, error) {
	if run.settings.Mode == "plan" {
		return "", errors.New("desktop commands are unavailable in plan mode")
	}
	s.mu.Lock()
	if err := s.checkHomeDesktopTurn(ctx, run); err != nil {
		s.mu.Unlock()
		return "", err
	}
	request, summary, err := s.prepareHomeDesktopCommand(input)
	s.mu.Unlock()
	if err != nil {
		return "", err
	}
	allowed, err := s.approveProvider(ctx, run, agentprovider.Approval{Summary: summary})
	if err != nil {
		return "", err
	}
	if !allowed {
		return "The action was not approved.", nil
	}

	s.mu.Lock()
	if err := s.checkHomeDesktopTurn(ctx, run); err != nil {
		s.mu.Unlock()
		return "", err
	}
	current, _, err := s.prepareHomeDesktopCommand(input)
	s.mu.Unlock()
	if err != nil || current.View.Session != request.View.Session || current.View.Node != request.View.Node ||
		current.View.InNode != request.View.InNode || !maps.Equal(current.View.Targets, request.View.Targets) {
		return "", errors.New("the desktop context changed while approval was pending; read the current desktop")
	}
	if err := ctx.Err(); err != nil {
		return "", err
	}
	if err := run.desktop(request); err != nil {
		return "", err
	}
	switch request.Name {
	case "apps", "terminal", "files", "nodes launch":
		return "Mothership accepted the launch request. Use desktop_state to confirm a new window.", nil
	}
	return "Mothership completed the command.", nil
}

// prepareHomeDesktopCommand is called with the service lock held. The Panel
// checks the captured view again on its GTK thread before running the command.
func (s *Service) prepareHomeDesktopCommand(input coordinatorDesktopRequest) (domainipc.ShellRun, string, error) {
	var result domainipc.ShellRun
	spec, found := command.Lookup(input.Command)
	if !found || spec.Access == command.HumanOnly {
		return result, "", errors.New("choose a command returned by desktop_commands")
	}
	selection := s.currentSelection()
	if !s.ready || selection.Kind != SelectionAcknowledged {
		return result, "", errors.New("the desktop view is unavailable")
	}
	view := &domainipc.ShellView{Session: s.active.ID, Node: selection.Domain, InNode: !selection.onHome(), Targets: make(map[string]int64)}
	cmdContext := command.Context{Node: view.Node, InNode: view.InNode, WindowActions: true}
	if input.Node != "" {
		if spec.Access != command.NodeAccess || !domain.ValidName(input.Node) {
			return result, "", errors.New("choose a named Node only for a Node-local command")
		}
		cmdContext.Node, cmdContext.InNode = input.Node, true
	}
	if !spec.Available(cmdContext) {
		return result, "", errors.New("the command is unavailable in that view")
	}
	if err := spec.Validate(input.Args, cmdContext); err != nil {
		return result, "", err
	}
	addNode := func(name string) error {
		if name == "" {
			return nil
		}
		if !s.names.Exists(name) || s.deleting == name {
			return ErrUnknownDomain
		}
		view.Targets[name] = s.names.Node(name).CreatedAt
		return nil
	}
	if err := addNode(view.Node); err != nil {
		return result, "", err
	}
	if err := addNode(input.Node); err != nil {
		return result, "", err
	}
	var windowApp string
	for i, arg := range spec.Args() {
		switch arg.Type {
		case "app":
			if len(input.Args[i]) > 240 {
				return result, "", errors.New("choose an installed desktop entry up to 240 bytes")
			}
		case "node":
			if err := addNode(input.Args[i]); err != nil {
				return result, "", err
			}
		case "window":
			if i >= len(input.Args) {
				return result, "", errors.New("name the exact live window ID")
			}
			id, _ := strconv.ParseUint(input.Args[i], 10, 64)
			w := s.active.Get(id)
			if w.ID == 0 {
				return result, "", domain.ErrUnknownWindow
			}
			windowApp = providerPacketText(w.AppID, 100)
		}
	}
	where := desktopViewLabel(selection)
	if input.Node != "" {
		where = "Node " + input.Node
	}
	summary := fmt.Sprintf("Run %s in %s", spec.Name, where)
	if len(input.Args) != 0 {
		summary += fmt.Sprintf(" with %q", input.Args)
	}
	if windowApp != "" {
		summary += fmt.Sprintf(" (window app %q)", windowApp)
	}
	return domainipc.ShellRun{Name: spec.Name, Args: input.Args, Node: input.Node, View: view}, summary, nil
}
