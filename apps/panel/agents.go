package main

import (
	"slices"
	"sort"
	"strings"

	"mothership-wm/internal/domainipc"
)

// agentNotice is one thing an agent change tells the human. A request is
// addressed to the human and may show in any view.
type agentNotice struct {
	source, app, title, body string
	request                  bool
	approval                 *domainipc.AgentRequest
}

func agentStateLabel(a domainipc.Agent) string {
	label := map[string]string{
		domainipc.AgentConnected: "Connected", domainipc.AgentIdle: "Idle", domainipc.AgentWorking: "Working",
		domainipc.AgentWaitingInput: "Needs input", domainipc.AgentWaitingApproval: "Needs approval",
		domainipc.AgentCompleted: "Completed", domainipc.AgentFailed: "Failed", domainipc.AgentDisconnected: "Disconnected",
	}[a.State]
	if label == "" {
		label = a.State
	}
	if a.Interrupted {
		label += " · stop requested"
	}
	return label
}

func agentSource(a domainipc.Agent) string {
	if a.Node == "" {
		return noticeHome
	}
	return a.Node
}

func findAgent(s domainipc.Snapshot, id string) (domainipc.Agent, bool) {
	for _, a := range s.Agents {
		if a.ID == id {
			return a, true
		}
	}
	return domainipc.Agent{}, false
}

// agentNotices names what one subscription event should tell the human.
// Progress while working stays quiet: only arrival, a need for the human and
// an outcome are told. A fresh snapshot tells nothing.
func agentNotices(before, after domainipc.Snapshot, e domainipc.Event) []agentNotice {
	switch e.Event {
	case domainipc.AgentUpdatedEvent:
		v, err := domainipc.Decode[domainipc.Agent](e.Body)
		if err != nil {
			return nil
		}
		old, known := findAgent(before, v.ID)
		n := agentNotice{source: agentSource(v), app: v.Name, body: v.Activity}
		switch {
		case !known && v.State != domainipc.AgentDisconnected:
			n.title, n.body = "Connected", v.Task
			if n.body == "" && v.Node != "" {
				n.body = "Working in Node " + v.Node + "."
			}
		case !known || old.State == v.State:
			return nil
		case v.State == domainipc.AgentWaitingInput && v.Source != domainipc.SourceMothership:
			// The runtime waits for the human in its own window.
			n.title = "Needs your input"
		case v.State == domainipc.AgentCompleted:
			n.title = "Completed"
			if n.body == "" {
				n.body = v.Task
			}
		case v.State == domainipc.AgentFailed:
			n.title = "Failed"
		case v.State == domainipc.AgentDisconnected:
			n.title, n.body = "Disconnected", ""
		default:
			return nil
		}
		return []agentNotice{n}
	case domainipc.RequestUpdatedEvent:
		v, err := domainipc.Decode[domainipc.AgentRequest](e.Body)
		if err != nil || v.State != domainipc.RequestOpen {
			return nil
		}
		a, known := findAgent(after, v.Agent)
		if !known {
			return nil
		}
		parts := []string{}
		if v.Detail != "" {
			parts = append(parts, v.Detail)
		}
		if len(v.Options) > 0 {
			parts = append(parts, "Options: "+strings.Join(v.Options, ", ")+".")
		}
		if v.Kind == domainipc.RequestApproval {
			return []agentNotice{approvalNotice(a, v)}
		}
		parts = append(parts, "/agents answer "+a.ID+" …")
		return []agentNotice{{source: agentSource(a), app: a.Name, title: v.Title, body: strings.Join(parts, " "), request: true}}
	}
	return nil
}

func approvalNotice(a domainipc.Agent, request domainipc.AgentRequest) agentNotice {
	title := request.Title
	if target, ok := strings.CutPrefix(request.Command, "nodes connect "); ok {
		title = "Connect to " + target
	} else if request.Command == "home" {
		title = "Return to Home"
	}
	return agentNotice{source: agentSource(a), app: a.Name, title: title, body: request.Detail, request: true, approval: &request}
}

// agentAttentionNodes lists the named Nodes where an agent waits for the human.
func agentAttentionNodes(s domainipc.Snapshot) []string {
	var names []string
	for _, a := range s.Agents {
		waiting := a.State == domainipc.AgentWaitingInput || a.State == domainipc.AgentWaitingApproval
		if waiting && a.Node != "" && !slices.Contains(names, a.Node) {
			names = append(names, a.Node)
		}
	}
	sort.Strings(names)
	return names
}

// agentRow is one Slash suggestion for an agent argument.
type agentRow struct{ id, note string }

// agentRows lists the agents a Slash command can name, with a line that
// says where each one is and what it is doing. Approve, deny and answer
// offer only the agents that wait for that reply.
func agentRows(s domainipc.Snapshot, command string) []agentRow {
	open := make(map[string]domainipc.AgentRequest, len(s.Requests))
	for _, r := range s.Requests {
		open[r.Agent] = r
	}
	var rows []agentRow
	for _, a := range s.Agents {
		request, waiting := open[a.ID]
		live := a.State != domainipc.AgentDisconnected
		switch command {
		case "agents approve", "agents deny":
			if !waiting || request.Kind != domainipc.RequestApproval {
				continue
			}
		case "agents answer":
			if !waiting || request.Kind != domainipc.RequestInput {
				continue
			}
		case "agents":
			if a.WindowID == 0 {
				continue
			}
		case "agents disconnect":
		case "agents detach":
			if !live || a.Node == "" {
				continue
			}
		default:
			if !live {
				continue
			}
		}
		where := "Home"
		if a.Node != "" {
			where = a.Node
		}
		note := where + " · " + agentStateLabel(a)
		switch {
		case waiting:
			note += " · " + request.Title
		case a.Activity != "":
			note += " · " + a.Activity
		case a.Task != "":
			note += " · " + a.Task
		}
		rows = append(rows, agentRow{id: a.ID, note: a.Name + " · " + note})
	}
	return rows
}
