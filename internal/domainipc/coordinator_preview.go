package domainipc

// The review prototype uses the existing desktopd stream for invalidation.
// Preview content stays in the scoped query and off the general snapshot.
const (
	CoordinatorProvidersEnv   = "MOTHERSHIP_COORDINATOR_PROVIDERS"
	CoordinatorPreviewEnv     = "MOTHERSHIP_COORDINATOR_PREVIEW"
	CoordinatorPreviewGet     = "coordinator-preview.get"
	CoordinatorModelsGet      = "coordinator-preview.models"
	CoordinatorArtifactGet    = "coordinator-preview.artifact"
	CoordinatorPreviewCommand = "coordinator-preview.command"
	CoordinatorPreviewEvent   = "coordinator-preview.changed"
)

type PreviewRevision struct {
	Revision uint64 `json:"revision"`
}

type PreviewTarget struct {
	Node      string `json:"node"`
	CreatedAt int64  `json:"created_at"`
}

type PreviewQuery struct {
	Attempt      int    `json:"attempt,omitempty"`
	Goal         uint64 `json:"goal,omitempty"`
	GoalsOnly    bool   `json:"goals_only,omitempty"`
	Objective    uint64 `json:"objective,omitempty"`
	Node         string `json:"node,omitempty"`
	Conversation bool   `json:"conversation,omitempty"`
	Before       uint64 `json:"before,omitempty"`
}

type PreviewModelQuery struct {
	Provider string `json:"provider"`
}

type PreviewModel struct {
	ID            string   `json:"id"`
	Label         string   `json:"label"`
	Efforts       []string `json:"efforts,omitempty"`
	DefaultEffort string   `json:"default_effort,omitempty"`
	Default       bool     `json:"default,omitempty"`
}

type PreviewModels struct {
	Models []PreviewModel `json:"models"`
}

type PreviewProviderSettings struct {
	Model  string `json:"model,omitempty"`
	Effort string `json:"effort,omitempty"`
	Mode   string `json:"mode,omitempty"`
	Speed  string `json:"speed,omitempty"`
}

type PreviewProvider struct {
	ID        string `json:"id"`
	Label     string `json:"label"`
	Available bool   `json:"available"`
	Reason    string `json:"reason,omitempty"`
}

type PreviewProviderApproval struct {
	ID      uint64 `json:"id"`
	Summary string `json:"summary"`
	Node    string `json:"node,omitempty"`
}

type PreviewCommand struct {
	Completion    string `json:"completion,omitempty"`
	ResetSettings bool   `json:"reset_settings,omitempty"`
	Provider      string `json:"provider,omitempty"`
	Model         string `json:"model,omitempty"`
	Effort        string `json:"effort,omitempty"`
	Mode          string `json:"mode,omitempty"`
	Speed         string `json:"speed,omitempty"`
	Op            string `json:"op"`
	Key           string `json:"key,omitempty"`
	Text          string `json:"text,omitempty"`
	Node          string `json:"node,omitempty"`
	Objective     uint64 `json:"objective,omitempty"`
	Attempt       int    `json:"attempt,omitempty"`
	Request       uint64 `json:"request,omitempty"`
}

type PreviewReceipt struct {
	Objective uint64 `json:"objective"`
	Revision  uint64 `json:"revision"`
}

type PreviewAssignment struct {
	Artifacts []PreviewArtifact `json:"artifacts,omitempty"`
	Provider  string            `json:"provider,omitempty"`
	Target    PreviewTarget     `json:"target"`
	Session   string            `json:"session"`
	State     string            `json:"state"`
	Attempt   int               `json:"attempt"`
	Request   uint64            `json:"request,omitempty"`
	Question  string            `json:"question,omitempty"`
	Result    string            `json:"result,omitempty"`
	Guidance  string            `json:"guidance,omitempty"`
}

type PreviewArtifact struct {
	Path    string `json:"path"`
	Status  string `json:"status"`
	Excerpt string `json:"excerpt,omitempty"`
	Digest  string `json:"sha256,omitempty"`
}

type PreviewArtifactQuery struct {
	Objective uint64 `json:"objective"`
	Node      string `json:"node"`
	Attempt   int    `json:"attempt"`
	Path      string `json:"path"`
	Digest    string `json:"sha256"`
}

type PreviewArtifactLocation struct {
	Workspace string `json:"workspace"`
	Path      string `json:"path"`
	Digest    string `json:"sha256"`
}

type PreviewObjective struct {
	Goal        uint64              `json:"goal,omitempty"`
	ID          uint64              `json:"id"`
	Text        string              `json:"text"`
	Script      string              `json:"script"`
	State       string              `json:"state"`
	Assignments []PreviewAssignment `json:"assignments"`
}

// PreviewGoal groups the ship tasks that serve one operator request. Revision
// identifies the exact state the operator reviewed. Cause identifies the
// journal event behind the latest handoff.
type PreviewGoal struct {
	ID         uint64 `json:"id"`
	Revision   uint64 `json:"revision"`
	Text       string `json:"text"`
	Completion string `json:"completion"`
	State      string `json:"state"`
	Evidence   string `json:"evidence,omitempty"`
	Cause      uint64 `json:"cause,omitempty"`
	From       string `json:"from,omitempty"`
	To         string `json:"to,omitempty"`
	FromHome   bool   `json:"from_home,omitempty"`
	ToHome     bool   `json:"to_home,omitempty"`
}

type PreviewEvent struct {
	ToolVersion int                      `json:"tool_version,omitempty"`
	Artifacts   []PreviewArtifact        `json:"artifacts,omitempty"`
	Goal        uint64                   `json:"goal,omitempty"`
	GoalText    string                   `json:"goal_text,omitempty"`
	Completion  string                   `json:"completion,omitempty"`
	Cause       uint64                   `json:"cause,omitempty"`
	Check       string                   `json:"check,omitempty"`
	Run         uint64                   `json:"run,omitempty"`
	Provider    string                   `json:"provider,omitempty"`
	Settings    *PreviewProviderSettings `json:"settings,omitempty"`
	Session     string                   `json:"session,omitempty"`
	Workspace   string                   `json:"workspace,omitempty"`
	Sequence    uint64                   `json:"sequence"`
	Objective   uint64                   `json:"objective"`
	Kind        string                   `json:"kind"`
	At          int64                    `json:"at"`
	Source      string                   `json:"source"`
	Node        string                   `json:"node,omitempty"`
	Attempt     int                      `json:"attempt,omitempty"`
	Text        string                   `json:"text,omitempty"`
	Script      string                   `json:"script,omitempty"`
	Targets     []PreviewTarget          `json:"targets,omitempty"`
	Key         string                   `json:"key,omitempty"`
	Prompt      string                   `json:"prompt,omitempty"`
	Reply       string                   `json:"reply,omitempty"`
}

type PreviewMessage struct {
	Sequence  uint64 `json:"sequence"`
	At        int64  `json:"at"`
	Role      string `json:"role"`
	Text      string `json:"text"`
	Kind      string `json:"kind,omitempty"`
	Objective uint64 `json:"objective,omitempty"`
	Node      string `json:"node,omitempty"`
	Attempt   int    `json:"attempt,omitempty"`
	Request   uint64 `json:"request,omitempty"`
}

type PreviewView struct {
	Goals      []PreviewGoal            `json:"goals,omitempty"`
	Goal       *PreviewGoal             `json:"goal,omitempty"`
	NextGoal   uint64                   `json:"next_goal,omitempty"`
	NextMember uint64                   `json:"next_member,omitempty"`
	Provider   string                   `json:"provider,omitempty"`
	Providers  []PreviewProvider        `json:"providers,omitempty"`
	Settings   PreviewProviderSettings  `json:"settings,omitempty"`
	Busy       bool                     `json:"busy,omitempty"`
	Pending    *PreviewProviderApproval `json:"pending,omitempty"`
	Streaming  string                   `json:"streaming,omitempty"`
	Revision   uint64                   `json:"revision"`
	Session    string                   `json:"session"`
	Nodes      []string                 `json:"nodes"`
	Objectives []PreviewObjective       `json:"objectives,omitempty"`
	Objective  *PreviewObjective        `json:"objective,omitempty"`
	Events     []PreviewEvent           `json:"events,omitempty"`
	Messages   []PreviewMessage         `json:"messages,omitempty"`
	HasEarlier bool                     `json:"has_earlier,omitempty"`
}
