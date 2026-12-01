package app

import (
	"crypto/rand"
	"encoding/hex"
	"errors"
	"fmt"
	"slices"
	"strings"
	"time"
	"unicode"
	"unicode/utf8"

	"mothership-wm/internal/domainipc"
)

var (
	ErrUnknownAgent   = errors.New("unknown agent")
	ErrAgentLimit     = errors.New("too many connected agents")
	ErrAgentRate      = errors.New("agent status changes too fast; slow down")
	ErrAgentGone      = errors.New("agent session ended")
	ErrNoOpenRequest  = errors.New("agent has no open request")
	ErrStaleRequest   = errors.New("that request is no longer open")
	ErrDirectiveLimit = errors.New("agent has too many undelivered messages")
)

// Variables so tests can shorten them.
var (
	agentTombstone   = 10 * time.Minute
	requestLifetime  = 10 * time.Minute
	activityInterval = 200 * time.Millisecond
)

const (
	maxDirectives      = 16
	maxAgentPublishes  = 12 // state changes per agent per second
	maxAgentNodes      = 4  // Nodes one agent may create without asking
	maxProcessAncestry = 24
)

// PendingCommand is a command an agent asked for that waits for approval.
// Attach is set instead when the request is to work in a Node.
type PendingCommand struct {
	Name          string
	Args          []string
	Node, Session string
	Attach        bool
}

type agentEntry struct {
	domainipc.Agent
	runtimePID     int
	token          string
	gen            uint64
	live, remove   bool
	reported       string
	reportedSource string
	created        map[string]bool
	directives     []domainipc.Directive
	wake           chan struct{}
	request        uint64
	end            func()
	lastPublish    time.Time
	windowStart    time.Time
	windowCount    int
	flush, expire  *time.Timer
}

type requestEntry struct {
	domainipc.AgentRequest
	command *PendingCommand
	expire  *time.Timer
	// running is set once the human approved the command; the request stays
	// open until the command has run, so its outcome and its end arrive together.
	running bool
}

// ResolvedRequest is the outcome the adapter acts on. Command is set only
// for an approved command, which the adapter runs before CompleteApproval.
type ResolvedRequest struct {
	ID      uint64
	Agent   string
	Command *PendingCommand
}

func cleanText(s string, limit int) string {
	if !utf8.ValidString(s) {
		s = strings.ToValidUTF8(s, "")
	}
	s = strings.Join(strings.FieldsFunc(s, func(r rune) bool {
		return unicode.IsSpace(r) || unicode.IsControl(r) || r == ' ' || r == ' '
	}), " ")
	if len(s) <= limit {
		return s
	}
	end := 0
	for i := range s {
		if i > limit-len("…") {
			break
		}
		end = i
	}
	return s[:end] + "…"
}

func runtimeSlug(runtime, name string) string {
	var b strings.Builder
	for _, r := range strings.ToLower(cmpOr(runtime, name)) {
		switch {
		case r >= 'a' && r <= 'z' || r >= '0' && r <= '9':
			b.WriteRune(r)
		case b.Len() > 0 && !strings.HasSuffix(b.String(), "-"):
			b.WriteByte('-')
		}
		if b.Len() >= 16 {
			break
		}
	}
	slug := strings.Trim(b.String(), "-")
	if slug == "" {
		return "agent"
	}
	return slug
}

func cmpOr(a, b string) string {
	if a != "" {
		return a
	}
	return b
}

// ConnectAgent registers one agent session. ancestors lists the peer's
// process and its parents, nearest first; the first one that owns a mapped
// window places the agent in that window's Node. end closes the session.
func (s *Service) ConnectAgent(name, runtime, task string, ancestors []int, end func()) (domainipc.AgentWelcome, uint64, error) {
	name, task = cleanText(name, domainipc.MaxAgentName), cleanText(task, domainipc.MaxAgentTask)
	if name == "" {
		return domainipc.AgentWelcome{}, 0, errors.New("an agent needs a name")
	}
	pid, runtimePID := 0, 0
	if len(ancestors) > 0 {
		pid = ancestors[0]
	}
	if len(ancestors) > 1 {
		runtimePID = ancestors[1]
	}
	raw := make([]byte, 16)
	if _, err := rand.Read(raw); err != nil {
		return domainipc.AgentWelcome{}, 0, err
	}

	s.mu.Lock()
	defer s.mu.Unlock()
	live := 0
	var entry *agentEntry
	for _, a := range s.agents {
		if a.live {
			live++
		} else if runtimePID > 1 && a.runtimePID == runtimePID && a.Name == name {
			entry = a // The same runtime reconnected, for example after a bridge restart.
		}
	}
	if live >= domainipc.MaxAgents {
		return domainipc.AgentWelcome{}, 0, ErrAgentLimit
	}
	if entry == nil {
		if len(s.agents) >= domainipc.MaxAgents {
			s.evictTombstone()
		}
		slug := runtimeSlug(runtime, name)
		if s.agentSeq == nil {
			s.agentSeq = make(map[string]int)
			s.agents = make(map[string]*agentEntry)
		}
		s.agentSeq[slug]++
		entry = &agentEntry{created: make(map[string]bool)}
		entry.ID = fmt.Sprintf("%s-%d", slug, s.agentSeq[slug])
		s.agents[entry.ID] = entry
		s.agentOrder = append(s.agentOrder, entry.ID)
	}
	if entry.expire != nil {
		entry.expire.Stop()
		entry.expire = nil
	}
	s.agentGen++
	entry.Name, entry.Runtime, entry.Task = name, cleanText(runtime, domainipc.MaxAgentName), task
	entry.PID, entry.runtimePID, entry.token, entry.gen = pid, runtimePID, hex.EncodeToString(raw), s.agentGen
	entry.live, entry.remove, entry.end = true, false, end
	entry.reported, entry.reportedSource = "", ""
	entry.Activity, entry.Interrupted = "", false
	entry.State, entry.Source, entry.Since = domainipc.AgentConnected, domainipc.SourceMothership, s.unixNow()
	entry.wake = make(chan struct{})
	entry.WindowID = 0
	if node, window, ok := s.processOrigin(ancestors); ok {
		entry.WindowID = window
		if node != "" && entry.Node == "" {
			entry.Node = node
		}
	}
	if entry.Node != "" && !s.names.Exists(entry.Node) {
		entry.Node = ""
	}
	s.publishAgent(entry)
	welcome := domainipc.AgentWelcome{Agent: entry.Agent, Token: entry.token}
	if s.ready {
		welcome.Session = s.active.ID
	}
	return welcome, entry.gen, nil
}

// processOrigin finds the nearest process that owns mapped windows. The
// Node is named when those windows agree; the window when there is one.
func (s *Service) processOrigin(ancestors []int) (node string, window uint64, ok bool) {
	if !s.ready {
		return "", 0, false
	}
	windows := s.active.Windows()
	for _, pid := range ancestors {
		if pid <= 1 {
			break
		}
		count, agree := 0, true
		for _, w := range windows {
			if !w.Mapped || w.PID != pid {
				continue
			}
			if count == 0 {
				node, window = w.Domain, w.ID
			} else if w.Domain != node {
				agree = false
			}
			count++
		}
		if count == 0 {
			continue
		}
		if !agree {
			return "", 0, true
		}
		if count > 1 {
			window = 0
		}
		return node, window, true
	}
	return "", 0, false
}

func (s *Service) evictTombstone() {
	for _, id := range s.agentOrder {
		if a := s.agents[id]; a != nil && !a.live {
			s.dropAgent(a)
			return
		}
	}
}

// dropAgent removes a record that has no live session.
func (s *Service) dropAgent(a *agentEntry) {
	for _, t := range []*time.Timer{a.expire, a.flush} {
		if t != nil {
			t.Stop()
		}
	}
	delete(s.agents, a.ID)
	s.agentOrder = slices.DeleteFunc(s.agentOrder, func(id string) bool { return id == a.ID })
	s.publish(Update{Kind: AgentRemoved, Agent: domainipc.Agent{ID: a.ID}})
}

func (s *Service) publishAgent(a *agentEntry) {
	a.lastPublish = time.Now()
	if a.flush != nil {
		a.flush.Stop()
		a.flush = nil
	}
	s.publish(Update{Kind: AgentUpdated, Agent: a.Agent})
}

// liveAgent returns the entry for a session that is still connected. A zero
// generation matches any; a session passes its own so that a late call from
// a replaced connection changes nothing.
func (s *Service) liveAgent(id string, gen uint64) (*agentEntry, error) {
	a := s.agents[id]
	if a == nil {
		return nil, ErrUnknownAgent
	}
	if !a.live || (gen != 0 && a.gen != gen) {
		return nil, ErrAgentGone
	}
	return a, nil
}

// DisconnectAgent ends a session. Its open request is cancelled and the
// record stays for a while as disconnected, unless the human removed it.
func (s *Service) DisconnectAgent(id string, gen uint64) {
	s.mu.Lock()
	defer s.mu.Unlock()
	a, err := s.liveAgent(id, gen)
	if err != nil {
		return
	}
	a.live, a.end = false, nil
	s.closeRequest(a, domainipc.RequestCancelled)
	a.directives = nil
	close(a.wake)
	if a.remove {
		s.dropAgent(a)
		return
	}
	a.State, a.Source, a.Since = domainipc.AgentDisconnected, domainipc.SourceMothership, s.unixNow()
	a.PID, a.Interrupted = 0, false
	s.publishAgent(a)
	a.expire = time.AfterFunc(agentTombstone, func() {
		s.mu.Lock()
		defer s.mu.Unlock()
		if s.agents[id] == a && !a.live {
			s.dropAgent(a)
		}
	})
}

// RemoveAgent is the human's disconnect: the session is closed and the
// record leaves the desktop at once.
func (s *Service) RemoveAgent(id string) error {
	s.mu.Lock()
	a := s.agents[id]
	if a == nil {
		s.mu.Unlock()
		return ErrUnknownAgent
	}
	if !a.live {
		s.dropAgent(a)
		s.mu.Unlock()
		return nil
	}
	a.remove = true
	end := a.end
	s.mu.Unlock()
	if end != nil {
		end() // The session loop then calls DisconnectAgent.
	}
	return nil
}

func reportableState(state string) bool {
	switch state {
	case "", domainipc.AgentIdle, domainipc.AgentWorking, domainipc.AgentWaitingInput,
		domainipc.AgentCompleted, domainipc.AgentFailed:
		return true
	}
	return false
}

// AgentStatus records what the agent (or its runtime's hooks) reports. An
// open request keeps the observed waiting state until the human settles it.
func (s *Service) AgentStatus(id string, gen uint64, state, activity, task, source string) error {
	if !reportableState(state) {
		return errors.New("report idle, working, waiting_input, completed or failed")
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	a, err := s.liveAgent(id, gen)
	if err != nil {
		return err
	}
	before := a.Agent
	if state != "" {
		a.reported, a.reportedSource = state, source
		if a.request == 0 {
			a.State, a.Source = state, source
		}
		if state != domainipc.AgentWorking && state != domainipc.AgentWaitingInput {
			a.Interrupted = false
		}
		// A new report describes new work unless it says otherwise.
		a.Activity = ""
	}
	if activity != "" || state != "" {
		a.Activity = cleanText(activity, domainipc.MaxAgentActivity)
	}
	if task != "" {
		a.Task = cleanText(task, domainipc.MaxAgentTask)
	}
	if a.State != before.State {
		a.Since = s.unixNow()
	}
	if a.Agent == before {
		return nil
	}
	now := time.Now()
	changed := a.Agent
	changed.Activity = before.Activity
	if changed == before {
		// Only the activity line moved: publish the latest at a calm rate.
		if wait := activityInterval - now.Sub(a.lastPublish); wait > 0 {
			if a.flush == nil {
				a.flush = time.AfterFunc(wait, func() {
					s.mu.Lock()
					defer s.mu.Unlock()
					if s.agents[id] == a && a.live && a.flush != nil {
						a.flush = nil
						s.publishAgent(a)
					}
				})
			}
			return nil
		}
		s.publishAgent(a)
		return nil
	}
	if now.Sub(a.windowStart) > time.Second {
		a.windowStart, a.windowCount = now, 0
	}
	if a.windowCount++; a.windowCount > maxAgentPublishes {
		a.Agent = before
		return ErrAgentRate
	}
	s.publishAgent(a)
	return nil
}

// AgentForProcess names the live agent whose bridge or runtime is the
// process itself or its nearest ancestor. Runtime hooks and the guard for
// human-only methods both identify an agent this way.
func (s *Service) AgentForProcess(ancestors []int) string {
	s.mu.Lock()
	defer s.mu.Unlock()
	for _, pid := range ancestors {
		if pid <= 1 {
			break
		}
		for _, id := range s.agentOrder {
			if a := s.agents[id]; a.live && (a.PID == pid || a.runtimePID == pid) {
				return id
			}
		}
	}
	return ""
}

// HasLiveAgents lets callers skip process lookups on a desktop without agents.
func (s *Service) HasLiveAgents() bool {
	s.mu.Lock()
	defer s.mu.Unlock()
	for _, a := range s.agents {
		if a.live {
			return true
		}
	}
	return false
}

func (a *agentEntry) owns(node string) bool {
	return node != "" && (a.Node == node || a.created[node])
}

// AttachAgent sets the Node an agent works in; empty detaches. It applies
// no policy: the human, or an allowed or approved request, decided.
func (s *Service) AttachAgent(id, node string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.attachAgent(id, node)
}

func (s *Service) attachAgent(id, node string) error {
	a, err := s.liveAgent(id, 0)
	if err != nil {
		return err
	}
	if node != "" && (!s.names.Exists(node) || s.deleting == node) {
		return ErrUnknownDomain
	}
	if a.Node != node {
		a.Node = node
		s.publishAgent(a)
	}
	return nil
}

// AgentAttach is the agent's own request to work in a Node. It attaches at
// once to a Node the agent created or already lives in. Any other Node needs
// the human's approval; the returned request ID is then nonzero.
func (s *Service) AgentAttach(id string, gen uint64, node string) (uint64, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	a, err := s.liveAgent(id, gen)
	if err != nil {
		return 0, err
	}
	if node != "" && (!s.names.Exists(node) || s.deleting == node) {
		return 0, ErrUnknownDomain
	}
	origin := ""
	if a.WindowID != 0 && s.ready {
		origin = s.active.Get(a.WindowID).Domain
	}
	if node == "" || a.owns(node) || node == origin {
		return 0, s.attachAgent(id, node)
	}
	return s.openRequest(a, domainipc.AgentRequest{Kind: domainipc.RequestApproval,
		Title: "Work in Node " + node, Detail: a.Name + " asks to attach to this Node and act inside it."},
		&PendingCommand{Attach: true, Node: node}), nil
}

// OpenRequest asks the human on the agent's behalf. A newer request
// replaces the agent's open one.
func (s *Service) OpenRequest(id string, gen uint64, r domainipc.AgentRequest, command *PendingCommand) (uint64, error) {
	if r.Kind != domainipc.RequestInput && r.Kind != domainipc.RequestApproval {
		return 0, errors.New("ask for input or approval")
	}
	if len(r.Options) > domainipc.MaxRequestChoice {
		return 0, fmt.Errorf("offer at most %d options", domainipc.MaxRequestChoice)
	}
	r.Title, r.Detail = cleanText(r.Title, domainipc.MaxRequestTitle), cleanText(r.Detail, domainipc.MaxRequestDetail)
	if r.Title == "" {
		return 0, errors.New("a request needs a title")
	}
	options := make([]string, 0, len(r.Options))
	for _, o := range r.Options {
		if o = cleanText(o, domainipc.MaxRequestOption); o != "" {
			options = append(options, o)
		}
	}
	r.Options = options
	s.mu.Lock()
	defer s.mu.Unlock()
	a, err := s.liveAgent(id, gen)
	if err != nil {
		return 0, err
	}
	return s.openRequest(a, r, command), nil
}

func (s *Service) openRequest(a *agentEntry, r domainipc.AgentRequest, command *PendingCommand) uint64 {
	s.closeRequest(a, domainipc.RequestCancelled)
	s.requestSeq++
	r.ID, r.Agent, r.State, r.Created = s.requestSeq, a.ID, domainipc.RequestOpen, s.unixNow()
	entry := &requestEntry{AgentRequest: r, command: command}
	id := r.ID
	entry.expire = time.AfterFunc(requestLifetime, func() {
		s.mu.Lock()
		defer s.mu.Unlock()
		if s.requests[id] == entry {
			if agent := s.agents[entry.Agent]; agent != nil && agent.request == id {
				s.closeRequest(agent, domainipc.RequestExpired)
				s.direct(agent, domainipc.Directive{Kind: answerKind(entry), Request: id, Text: "The request expired without an answer."})
			}
		}
	})
	if s.requests == nil {
		s.requests = make(map[uint64]*requestEntry)
	}
	s.requests[id] = entry
	a.request = id
	a.State, a.Source, a.Since = domainipc.AgentWaitingInput, domainipc.SourceMothership, s.unixNow()
	if r.Kind == domainipc.RequestApproval {
		a.State = domainipc.AgentWaitingApproval
	}
	s.publish(Update{Kind: RequestUpdated, Request: entry.AgentRequest})
	s.publishAgent(a)
	return id
}

func answerKind(r *requestEntry) string {
	if r.Kind == domainipc.RequestApproval {
		return domainipc.DirectiveApproval
	}
	return domainipc.DirectiveAnswer
}

// closeRequest settles the agent's open request, if any, and returns the
// agent to the state it last reported.
func (s *Service) closeRequest(a *agentEntry, state string) *requestEntry {
	r := s.requests[a.request]
	a.request = 0
	if r == nil {
		return nil
	}
	r.expire.Stop()
	delete(s.requests, r.ID)
	r.State = state
	s.publish(Update{Kind: RequestUpdated, Request: r.AgentRequest})
	if a.live {
		a.State, a.Source = cmpOr(a.reported, domainipc.AgentConnected), cmpOr(a.reportedSource, domainipc.SourceMothership)
		if a.State == domainipc.AgentWaitingInput {
			// The agent was waiting for this answer.
			a.State, a.Source = domainipc.AgentWorking, domainipc.SourceMothership
		}
		a.Since = s.unixNow()
		s.publishAgent(a)
	}
	return r
}

// ResolveRequest records the human's decision. A denied or answered request
// reaches the agent at once. An approved command is returned for the adapter
// to run; CompleteApproval then tells the agent how it went.
func (s *Service) ResolveRequest(agent string, request uint64, decision, text string) (ResolvedRequest, error) {
	text = cleanText(text, domainipc.MaxDirectiveText)
	s.mu.Lock()
	defer s.mu.Unlock()
	a, err := s.liveAgent(agent, 0)
	if err != nil {
		return ResolvedRequest{}, err
	}
	r := s.requests[a.request]
	if r == nil {
		return ResolvedRequest{}, ErrNoOpenRequest
	}
	if request != 0 && request != r.ID {
		return ResolvedRequest{}, ErrStaleRequest
	}
	if r.running {
		return ResolvedRequest{}, errors.New("that request is already approved and running")
	}
	switch {
	case r.Kind == domainipc.RequestInput && decision == domainipc.DecisionAnswer:
		if text == "" {
			return ResolvedRequest{}, errors.New("write an answer")
		}
		s.closeRequest(a, domainipc.RequestAnswered)
		s.direct(a, domainipc.Directive{Kind: domainipc.DirectiveAnswer, Request: r.ID, Text: text})
	case r.Kind == domainipc.RequestApproval && decision == domainipc.DecisionDeny:
		s.closeRequest(a, domainipc.RequestDenied)
		s.direct(a, domainipc.Directive{Kind: domainipc.DirectiveApproval, Request: r.ID, Text: text})
	case r.Kind == domainipc.RequestApproval && decision == domainipc.DecisionApprove:
		if r.command != nil {
			r.running = true
			r.expire.Stop()
			return ResolvedRequest{ID: r.ID, Agent: a.ID, Command: r.command}, nil
		}
		s.closeRequest(a, domainipc.RequestApproved)
		s.direct(a, domainipc.Directive{Kind: domainipc.DirectiveApproval, Request: r.ID, Approved: true, Text: text})
	case r.Kind == domainipc.RequestInput:
		return ResolvedRequest{}, errors.New("this request needs an answer; use agents answer")
	default:
		return ResolvedRequest{}, errors.New("this request needs approve or deny")
	}
	return ResolvedRequest{ID: r.ID, Agent: a.ID}, nil
}

// CompleteApproval reports the outcome of an approved command to its agent.
func (s *Service) CompleteApproval(resolved ResolvedRequest, result error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	a, err := s.liveAgent(resolved.Agent, 0)
	if err != nil || a.request != resolved.ID {
		return
	}
	s.closeRequest(a, domainipc.RequestApproved)
	d := domainipc.Directive{Kind: domainipc.DirectiveApproval, Request: resolved.ID, Approved: true}
	if result != nil {
		d.Error = cleanText(result.Error(), domainipc.MaxDirectiveText)
	}
	s.direct(a, d)
}

// Direct queues a message from the human: tell, interrupt or resume.
func (s *Service) Direct(agent, kind, text string) error {
	text = cleanText(text, domainipc.MaxDirectiveText)
	s.mu.Lock()
	defer s.mu.Unlock()
	a, err := s.liveAgent(agent, 0)
	if err != nil {
		return err
	}
	switch kind {
	case domainipc.DirectiveTell:
		if text == "" {
			return errors.New("write what to tell the agent")
		}
	case domainipc.DirectiveInterrupt, domainipc.DirectiveResume:
		interrupted := kind == domainipc.DirectiveInterrupt
		if a.Interrupted != interrupted {
			a.Interrupted = interrupted
			defer s.publishAgent(a)
		}
	default:
		return errors.New("use tell, interrupt or resume")
	}
	if len(a.directives) >= maxDirectives {
		return ErrDirectiveLimit
	}
	s.direct(a, domainipc.Directive{Kind: kind, Text: text})
	return nil
}

// direct queues without a bound: it carries answers the agent is owed.
func (s *Service) direct(a *agentEntry, d domainipc.Directive) {
	if !a.live {
		return
	}
	a.directives = append(a.directives, d)
	close(a.wake)
	a.wake = make(chan struct{})
}

// TakeDirectives returns and clears what the human told the agent. When
// there is nothing yet, wait on the channel and take again; it closes when
// something arrives or the session ends.
func (s *Service) TakeDirectives(id, token string) ([]domainipc.Directive, <-chan struct{}, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	a, err := s.liveAgent(id, 0)
	if err != nil {
		return nil, nil, err
	}
	if token == "" || token != a.token {
		return nil, nil, ErrUnknownAgent
	}
	out := a.directives
	a.directives = nil
	return out, a.wake, nil
}

// CreateNodeFor creates a Node for an agent, which may then manage it
// without asking. An existing Node gives the agent nothing.
func (s *Service) CreateNodeFor(id string, gen uint64, name string) error {
	s.mu.Lock()
	a, err := s.liveAgent(id, gen)
	existed := s.names.Exists(name)
	s.mu.Unlock()
	if err != nil {
		return err
	}
	if existed {
		return errors.New("that Node name already exists")
	}
	if err := s.CreateNode(name, ""); err != nil {
		return err
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.agents[id] == a && a.live {
		a.created[name] = true
	}
	return nil
}

// managedBy names a live agent working in the Node, which blocks its deletion.
func (s *Service) managedBy(node string) string {
	for _, id := range s.agentOrder {
		if a := s.agents[id]; a.live && a.Node == node {
			return fmt.Sprintf("%s (%s)", a.Name, a.ID)
		}
	}
	return ""
}

func (s *Service) renameAgentNode(from, to string) {
	for _, a := range s.agents {
		if a.Node == from {
			a.Node = to
		}
		if a.created[from] {
			delete(a.created, from)
			a.created[to] = true
		}
	}
	for _, r := range s.requests {
		if r.command != nil && r.command.Node == from {
			r.command.Node = to
		}
	}
}

func (s *Service) forgetAgentNode(node string) {
	for _, a := range s.agents {
		delete(a.created, node)
		if a.Node == node {
			a.Node = "" // Only a disconnected agent can still name a deleted Node.
		}
	}
}

func (s *Service) clearAgentWindows(window uint64) {
	for _, a := range s.agents {
		if window == 0 || a.WindowID == window {
			a.WindowID = 0
		}
	}
}

func (s *Service) agentSnapshot() ([]domainipc.Agent, []domainipc.AgentRequest) {
	agents := make([]domainipc.Agent, 0, len(s.agentOrder))
	var requests []domainipc.AgentRequest
	for _, id := range s.agentOrder {
		a := s.agents[id]
		agents = append(agents, a.Agent)
		if r := s.requests[a.request]; r != nil {
			requests = append(requests, r.AgentRequest)
		}
	}
	return agents, requests
}

// RequeueDirectives puts back what a wait could not deliver.
func (s *Service) RequeueDirectives(id string, undelivered []domainipc.Directive) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if a, err := s.liveAgent(id, 0); err == nil && len(undelivered) > 0 {
		a.directives = append(undelivered, a.directives...)
		close(a.wake)
		a.wake = make(chan struct{})
	}
}
