// Package agentprovider defines the desktopd boundary to native agent runtimes.
package agentprovider

import (
	"context"
	"encoding/json"
)

// Provider runs one turn. A successful run publishes Completed; a confirmed
// interruption publishes Interrupted. Event delivery is ordered per turn.
type Provider interface {
	Run(context.Context, Request, func(Event) error) error
}

type Request struct {
	Workspace, SessionID, Prompt, Model, Effort, Mode, Speed, Instructions string
	Tools                                                                  []Tool
	CallTool                                                               func(context.Context, string, json.RawMessage) (string, error)
	Approve                                                                func(context.Context, Approval) (bool, error)
}

type Tool struct {
	Name, Description string
	InputSchema       json.RawMessage
}

type Approval struct {
	ID, Summary string
}

type Kind string

const (
	Session     Kind = "session"
	Started     Kind = "started"
	Delta       Kind = "delta"
	Activity    Kind = "activity"
	Completed   Kind = "completed"
	Interrupted Kind = "interrupted"
)

type Event struct {
	Kind                    Kind
	SessionID, TurnID, Text string
}

// Model describes a choice advertised by the provider without a model turn.
type Model struct {
	ID, Label, DefaultEffort string
	Efforts                  []string
	Default                  bool
}
