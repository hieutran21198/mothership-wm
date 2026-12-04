package app

import (
	"errors"
	"strconv"

	"mothership-wm/internal/command"
	"mothership-wm/internal/domainipc"
	"mothership-wm/services/desktopd/internal/domain"
)

// AgentDecision is what the desktop requires before an agent's command runs.
type AgentDecision uint8

const (
	AgentAllowed AgentDecision = iota
	AgentNeedsApproval
)

var (
	ErrHumanOnly = errors.New("only the person at the seat can run this command")
	ErrNoNode    = errors.New("attach to a Node first, or name one")
)

// CommandPolicy decides whether an agent may run a command now, and names
// the Node a Node-scoped command acts in. An agent acts freely only inside
// the Node it works in and the Nodes it created. Anything that changes the
// human's view, another Node or the machine waits for the human's approval.
func (s *Service) CommandPolicy(id string, gen uint64, spec command.Spec, args []string, node string) (string, AgentDecision, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	a, err := s.liveAgent(id, gen)
	if err != nil {
		return "", 0, err
	}
	if spec.Access == command.HumanOnly {
		return "", 0, ErrHumanOnly
	}
	// A command that names its Node acts there, whatever Node the call came from.
	if named := spec.NodeArgument(args); named != "" && spec.Access == command.NodeAccess {
		node = named
	}
	if node != "" && !domain.ValidName(node) {
		return "", 0, ErrUnknownDomain
	}
	target := cmpOr(node, a.Node)
	needsNode := spec.Scope == command.Node || spec.Access == command.NodeAccess
	if needsNode {
		if target == "" {
			return "", 0, ErrNoNode
		}
		if !s.names.Exists(target) || s.deleting == target {
			return "", 0, ErrUnknownDomain
		}
	} else {
		target = ""
	}
	allow := func(ok bool) (string, AgentDecision, error) {
		if ok {
			return target, AgentAllowed, nil
		}
		return target, AgentNeedsApproval, nil
	}
	switch spec.Access {
	case command.NodeAccess:
		return allow(a.owns(target))
	case command.FleetAccess:
		switch spec.Name {
		case "nodes new":
			return allow(len(a.created) < maxAgentNodes)
		case "nodes rename", "nodes delete":
			if !s.names.Exists(args[0]) {
				return "", 0, ErrUnknownDomain
			}
			return allow(a.created[args[0]])
		case "windows move", "windows home":
			raw, destination := args[0], ""
			if spec.Name == "windows move" {
				raw, destination = args[1], args[0]
				if !s.names.Exists(destination) {
					return "", 0, ErrUnknownDomain
				}
			}
			window, _ := strconv.ParseUint(raw, 10, 64)
			if !s.ready {
				return "", 0, ErrUnavailable
			}
			w := s.active.Get(window)
			if w.ID == 0 {
				return "", 0, domain.ErrUnknownWindow
			}
			return allow(a.owns(w.Domain) && (destination == "" || a.owns(destination)))
		}
	}
	// View and system commands, and any fleet change not listed above.
	return target, AgentNeedsApproval, nil
}

// AgentCommands lists the registry entries an agent may request. Approval
// marks the ones the human approves on every run; Node and fleet commands
// run freely only inside the agent's own Nodes.
func AgentCommands() []domainipc.CommandInfo {
	var out []domainipc.CommandInfo
	for _, spec := range command.Registry {
		if spec.Access == command.HumanOnly {
			continue
		}
		out = append(out, domainipc.CommandInfo{
			Name: spec.Name, Description: spec.Description, Args: spec.Args(), Access: spec.Access.String(),
			Approval: spec.Access == command.ViewAccess || spec.Access == command.SystemAccess || spec.Name == "nodes force-delete",
		})
	}
	return out
}
