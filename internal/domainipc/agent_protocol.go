package domainipc

// The agent contract lets an external agent runtime take part in the desktop
// through desktopd. An agent holds one session connection for its lifetime;
// the person at the seat answers through the shell's one-shot methods.

const (
	// Session: the first request on a connection that then stays open and
	// accepts the other session methods in order. Closing it disconnects.
	AgentConnectMethod = "agent.connect"
	AgentStatusMethod  = "agent.status"
	AgentAttachMethod  = "agent.attach"
	AgentAskMethod     = "agent.ask"
	CommandsListMethod = "commands.list"
	CommandsRunMethod  = "commands.run"

	// One request per connection, from the agent's bridge or runtime hooks.
	AgentWaitMethod   = "agent.wait"
	AgentReportMethod = "agent.report"

	// One request per connection, from the shell on the human's behalf.
	AgentsResolveMethod    = "agents.resolve"
	AgentsDirectMethod     = "agents.direct"
	AgentsAttachMethod     = "agents.attach"
	AgentsDisconnectMethod = "agents.disconnect"

	// The shell executes the commands it owns for desktopd on this connection.
	ShellServeMethod = "shell.serve"

	AgentUpdatedEvent   = "agent.updated"
	AgentRemovedEvent   = "agent.removed"
	RequestUpdatedEvent = "request.updated"
)

// Agent lifecycle. Mothership observes connected, waiting_approval and
// disconnected. The runtime or the agent reports the rest.
const (
	AgentConnected       = "connected"
	AgentIdle            = "idle"
	AgentWorking         = "working"
	AgentWaitingInput    = "waiting_input"
	AgentWaitingApproval = "waiting_approval"
	AgentCompleted       = "completed"
	AgentFailed          = "failed"
	AgentDisconnected    = "disconnected"
)

// Who established an agent's current state.
const (
	SourceMothership = "mothership" // observed by desktopd
	SourceRuntime    = "runtime"    // reported by the runtime's lifecycle hooks
	SourceAgent      = "agent"      // reported by the agent about itself
)

const (
	RequestInput    = "input"
	RequestApproval = "approval"

	RequestOpen      = "open"
	RequestApproved  = "approved"
	RequestDenied    = "denied"
	RequestAnswered  = "answered"
	RequestCancelled = "cancelled"
	RequestExpired   = "expired"

	DecisionApprove = "approve"
	DecisionDeny    = "deny"
	DecisionAnswer  = "answer"

	DirectiveAnswer    = "answer"
	DirectiveApproval  = "approval"
	DirectiveTell      = "tell"
	DirectiveInterrupt = "interrupt"
	DirectiveResume    = "resume"
	DirectiveAttach    = "attach"

	RunDone            = "done"
	RunApprovalPending = "approval_pending"
)

// Bounds keep every agent record inside one snapshot packet.
const (
	MaxAgents        = 8
	MaxAgentName     = 32
	MaxAgentActivity = 96
	MaxAgentTask     = 120
	MaxRequestTitle  = 96
	MaxRequestDetail = 240
	MaxRequestOption = 24
	MaxRequestChoice = 4
	MaxDirectiveText = 480
)

// ValidAgentID accepts the IDs desktopd assigns, such as codex-1.
func ValidAgentID(s string) bool {
	if len(s) == 0 || len(s) > 40 {
		return false
	}
	for _, b := range []byte(s) {
		if !(b >= 'a' && b <= 'z' || b >= '0' && b <= '9' || b == '-') {
			return false
		}
	}
	return true
}

// Agent is one external participant. Node is where it works; WindowID is
// the window observed to host its runtime, when it runs inside one.
type Agent struct {
	ID          string `json:"id"`
	Name        string `json:"name"`
	Runtime     string `json:"runtime,omitempty"`
	PID         int    `json:"pid,omitempty"`
	Node        string `json:"node,omitempty"`
	WindowID    uint64 `json:"window_id,omitempty"`
	State       string `json:"state"`
	Source      string `json:"source"`
	Activity    string `json:"activity,omitempty"`
	Task        string `json:"task,omitempty"`
	Since       int64  `json:"since"`
	Interrupted bool   `json:"interrupted,omitempty"`
}

// AgentRequest asks the human for an answer or for approval of one command.
type AgentRequest struct {
	ID      uint64   `json:"request"`
	Agent   string   `json:"agent"`
	Kind    string   `json:"kind"`
	Title   string   `json:"title"`
	Detail  string   `json:"detail,omitempty"`
	Command string   `json:"command,omitempty"`
	Options []string `json:"options,omitempty"`
	State   string   `json:"state"`
	Created int64    `json:"created_at"`
}

// Directive is something the human, or Mothership for the human, tells an agent.
type Directive struct {
	Kind     string `json:"kind"`
	Request  uint64 `json:"request,omitempty"`
	Approved bool   `json:"approved,omitempty"`
	Text     string `json:"text,omitempty"`
	Error    string `json:"error,omitempty"`
	Node     string `json:"node,omitempty"`
}

type AgentConnectBody struct {
	Name    string `json:"name"`
	Runtime string `json:"runtime,omitempty"`
	Task    string `json:"task,omitempty"`
}

// AgentWelcome answers agent.connect. Token authorizes agent.wait.
type AgentWelcome struct {
	Agent   Agent  `json:"agent"`
	Token   string `json:"token"`
	Session string `json:"session,omitempty"`
}

// AgentStatusBody reports state. An empty field keeps the current value.
type AgentStatusBody struct {
	State    string `json:"state,omitempty"`
	Activity string `json:"activity,omitempty"`
	Task     string `json:"task,omitempty"`
}

// AgentAttachBody names the Node to work in; empty detaches.
type AgentAttachBody struct {
	Node string `json:"node"`
}

type AgentAskBody struct {
	Kind    string   `json:"kind"`
	Title   string   `json:"title"`
	Detail  string   `json:"detail,omitempty"`
	Options []string `json:"options,omitempty"`
}

type RequestRef struct {
	Request uint64 `json:"request"`
}

type AgentWaitBody struct {
	Agent     string `json:"agent"`
	Token     string `json:"token"`
	TimeoutMS int    `json:"timeout_ms,omitempty"`
}

type AgentDirectives struct {
	Directives []Directive `json:"directives"`
}

type CommandsListBody struct {
	Offset int `json:"offset,omitempty"`
}

// CommandArg is one typed argument. Choices is set for a closed list.
type CommandArg struct {
	Name     string   `json:"name"`
	Type     string   `json:"type"`
	Optional bool     `json:"optional,omitempty"`
	Choices  []string `json:"choices,omitempty"`
}

// CommandInfo describes one command the caller may request. Approval says
// the human must approve each run.
type CommandInfo struct {
	Name        string       `json:"name"`
	Description string       `json:"description"`
	Args        []CommandArg `json:"args,omitempty"`
	Access      string       `json:"access"`
	Approval    bool         `json:"approval,omitempty"`
}

type CommandsList struct {
	Commands []CommandInfo `json:"commands"`
	Next     int           `json:"next,omitempty"`
}

// CommandsRunBody runs one registry command. Node targets a Node other
// than the agent's own. Session, when set, must be the current WM session
// so a window ID from an earlier session is rejected.
type CommandsRunBody struct {
	Name    string   `json:"name"`
	Args    []string `json:"args,omitempty"`
	Node    string   `json:"node,omitempty"`
	Session string   `json:"session,omitempty"`
}

type CommandsRunResult struct {
	Status  string `json:"status"`
	Request uint64 `json:"request,omitempty"`
}

type AgentsResolveBody struct {
	Agent    string `json:"agent"`
	Decision string `json:"decision"`
	Text     string `json:"text,omitempty"`
	Request  uint64 `json:"request,omitempty"`
}

type AgentsDirectBody struct {
	Agent string `json:"agent"`
	Kind  string `json:"kind"`
	Text  string `json:"text,omitempty"`
}

type AgentsAttachBody struct {
	Agent string `json:"agent"`
	Node  string `json:"node"`
}

type AgentRef struct {
	Agent string `json:"agent"`
}

// ShellRun asks the shell to execute one command it owns. ShellResult
// answers it with the same Run; an empty Error is success.
type ShellRun struct {
	Run   uint64     `json:"run"`
	Name  string     `json:"name"`
	Args  []string   `json:"args,omitempty"`
	Node  string     `json:"node,omitempty"`
	Agent string     `json:"agent,omitempty"`
	View  *ShellView `json:"view,omitempty"`
}

// ShellView pins the desktop context of an approved Home command.
type ShellView struct {
	Session string           `json:"session"`
	Node    string           `json:"node,omitempty"`
	InNode  bool             `json:"in_node,omitempty"`
	Targets map[string]int64 `json:"targets,omitempty"`
}

type ShellResult struct {
	Run   uint64 `json:"run"`
	Error string `json:"error,omitempty"`
}
