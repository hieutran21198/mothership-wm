package main

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"os/signal"
	"strings"
	"syscall"

	"mothership-wm/internal/agentbridge"
	"mothership-wm/internal/domainipc"
)

const agentUsage = `usage:
  mothership mcp [--name NAME] [--runtime RUNTIME]   MCP server for an agent runtime (stdio)
  mothership agent list                              agents and their open requests
  mothership agent report STATE [ACTIVITY]           for a runtime hook; the agent is found by process tree
  mothership agent approve|deny AGENT [NOTE]         decide an agent's open request
  mothership agent answer AGENT TEXT                 answer an agent's question
  mothership agent tell AGENT TEXT                   send a goal or guidance
  mothership agent stop|resume AGENT                 ask an agent to stop, or let it continue
  mothership agent attach AGENT NODE                 give an agent a Node to work in
  mothership agent detach|disconnect AGENT           release its Node, or end its session`

// agentCommand runs the agent-facing subcommands. They are clients of
// desktopd in the Mothership session they are started in.
func agentCommand(args []string, in io.Reader, out, stderr io.Writer) int {
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()
	if args[0] == "mcp" {
		hello := domainipc.AgentConnectBody{Name: os.Getenv("MOTHERSHIP_AGENT_NAME"), Runtime: os.Getenv("MOTHERSHIP_AGENT_RUNTIME")}
		for i := 1; i < len(args); i++ {
			switch {
			case args[i] == "--name" && i+1 < len(args):
				i++
				hello.Name = args[i]
			case args[i] == "--runtime" && i+1 < len(args):
				i++
				hello.Runtime = args[i]
			default:
				fmt.Fprintln(stderr, agentUsage)
				return 2
			}
		}
		if err := agentbridge.Serve(ctx, in, out, hello); err != nil {
			fmt.Fprintln(stderr, "mothership mcp:", err)
			return 1
		}
		return 0
	}
	if len(args) < 2 {
		fmt.Fprintln(stderr, agentUsage)
		return 2
	}
	verb, rest := args[1], args[2:]
	path, err := agentbridge.SocketPath()
	if err != nil {
		if verb == "report" {
			return 0 // A runtime hook outside Mothership has nothing to report to.
		}
		fmt.Fprintln(stderr, "mothership agent:", err)
		return 1
	}
	call := func(method string, body any) (json.RawMessage, error) {
		return agentbridge.Call(ctx, path, method, body, 3*domainipc.Timeout)
	}
	text := func(from int) string { return strings.Join(rest[min(from, len(rest)):], " ") }
	need := func(n int) bool { return len(rest) >= n }
	switch {
	case verb == "list" && len(rest) == 0:
		body, err := call(domainipc.SnapshotMethod, domainipc.Empty{})
		if err == nil {
			var s domainipc.Snapshot
			if s, err = domainipc.Decode[domainipc.Snapshot](body); err == nil {
				printAgents(out, s)
			}
		}
		return finishAgent(stderr, err)
	case verb == "report" && need(1):
		body := domainipc.AgentStatusBody{State: rest[0], Activity: text(1)}
		// Codex passes its notify payload as a final JSON argument.
		if last := rest[len(rest)-1]; len(rest) > 1 && strings.HasPrefix(last, "{") {
			var payload map[string]any
			if json.Unmarshal([]byte(last), &payload) == nil {
				body.Activity = strings.Join(rest[1:len(rest)-1], " ")
				if message, ok := payload["last-assistant-message"].(string); ok && body.Activity == "" {
					body.Activity = message
				}
			}
		}
		_, err := call(domainipc.AgentReportMethod, body)
		var failure *agentbridge.Failure
		if errors.As(err, &failure) && failure.Code == "unknown_agent" {
			return 0 // This runtime has no Mothership session; stay quiet.
		}
		return finishAgent(stderr, err)
	case (verb == "approve" || verb == "deny") && need(1):
		_, err := call(domainipc.AgentsResolveMethod, domainipc.AgentsResolveBody{Agent: rest[0], Decision: verb, Text: text(1)})
		return finishAgent(stderr, err)
	case verb == "answer" && need(2):
		_, err := call(domainipc.AgentsResolveMethod, domainipc.AgentsResolveBody{Agent: rest[0], Decision: domainipc.DecisionAnswer, Text: text(1)})
		return finishAgent(stderr, err)
	case verb == "tell" && need(2), (verb == "stop" || verb == "resume") && len(rest) == 1:
		kind := verb
		if verb == "stop" {
			kind = domainipc.DirectiveInterrupt // The wire name predates the verb.
		}
		_, err := call(domainipc.AgentsDirectMethod, domainipc.AgentsDirectBody{Agent: rest[0], Kind: kind, Text: text(1)})
		return finishAgent(stderr, err)
	case verb == "attach" && len(rest) == 2, verb == "detach" && len(rest) == 1:
		_, err := call(domainipc.AgentsAttachMethod, domainipc.AgentsAttachBody{Agent: rest[0], Node: text(1)})
		return finishAgent(stderr, err)
	case verb == "disconnect" && len(rest) == 1:
		_, err := call(domainipc.AgentsDisconnectMethod, domainipc.AgentRef{Agent: rest[0]})
		return finishAgent(stderr, err)
	}
	fmt.Fprintln(stderr, agentUsage)
	return 2
}

func finishAgent(stderr io.Writer, err error) int {
	if err != nil {
		fmt.Fprintln(stderr, "mothership agent:", err)
		return 1
	}
	return 0
}

func printAgents(out io.Writer, s domainipc.Snapshot) {
	if len(s.Agents) == 0 {
		fmt.Fprintln(out, "No agents are connected.")
		return
	}
	for _, a := range s.Agents {
		node := a.Node
		if node == "" {
			node = "-"
		}
		line := fmt.Sprintf("%s\t%s\t%s\t%s (%s)", a.ID, a.Name, node, a.State, a.Source)
		if a.Interrupted {
			line += "\tstop requested"
		}
		if a.Activity != "" {
			line += "\t" + a.Activity
		}
		fmt.Fprintln(out, line)
	}
	for _, r := range s.Requests {
		fmt.Fprintf(out, "request %d\t%s\t%s\t%s\n", r.ID, r.Agent, r.Kind, r.Title)
	}
}
