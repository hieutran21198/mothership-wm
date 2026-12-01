package app

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"time"
	"unicode"
	"unicode/utf8"

	"mothership-wm/internal/domainipc"
)

const (
	previewMaxObjectives = 10
	previewMaxEvents     = 400
	previewMaxJournal    = 512 * 1024
	previewMaxText       = 200

	previewHomeSession = "mock:home-coordinator"
	previewPlan        = "Plan ready"
	previewRunning     = "Running"
	previewWaiting     = "Needs approval"
	previewReview      = "Review result"
	previewAttention   = "Needs attention"
	previewCompleted   = "Completed"
	previewCancelled   = "Cancelled"
)

type coordinatorPreview struct {
	path       string
	events     []domainipc.PreviewEvent
	objectives []domainipc.PreviewObjective
	goals      []domainipc.PreviewGoal
	schedule   func(time.Duration, func())
	native     *coordinatorProviders
	transient  uint64
}

var ErrCoordinatorPreviewDisabled = errors.New("the coordinator preview is disabled")

func (s *Service) UseCoordinatorPreview(path string) error {
	return s.openCoordinator(path, nil)
}

func (s *Service) openCoordinator(path string, native *coordinatorProviders) error {
	if !filepath.IsAbs(path) {
		return errors.New("coordinator preview journal path must be absolute")
	}
	p := &coordinatorPreview{path: path, native: native, schedule: func(after time.Duration, run func()) {
		time.AfterFunc(after, run)
	}}
	info, err := os.Lstat(path)
	switch {
	case errors.Is(err, os.ErrNotExist):
		if err := writePreviewJournal(path, []domainipc.PreviewEvent{}, p.journalLimit()); err != nil {
			return fmt.Errorf("create coordinator preview journal: %w", err)
		}
	case err != nil:
		return err
	default:
		if !info.Mode().IsRegular() {
			return errors.New("coordinator preview journal must be a regular file")
		}
		if info.Size() > p.journalLimit() {
			return errors.New("coordinator preview journal exceeds the size limit")
		}
		data, err := os.ReadFile(path)
		if err != nil {
			return err
		}
		var events []domainipc.PreviewEvent
		if err := json.Unmarshal(data, &events); err != nil {
			return err
		}
		if len(events) > p.eventLimit() {
			return errors.New("coordinator preview journal exceeds the event limit")
		}
		for _, e := range events {
			if e.Sequence == 1 && strings.HasPrefix(e.Kind, "native.") != (native != nil) {
				return errors.New("use a separate journal for simulated and provider sessions")
			}
			if err := p.apply(e); err != nil {
				return err
			}
		}
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	s.coordinatorPreview = p
	if native != nil {
		if err := s.recoverProviderRuns(); err != nil {
			s.coordinatorPreview = nil
			return err
		}
		return nil
	}
	// A mock transport exists only in this daemon. Keep the conversation and
	// pending evidence, and require a new explicit attempt before executing.
	for _, o := range p.objectives {
		for _, a := range o.Assignments {
			if previewExecuting(a.State) {
				if _, err := s.commitPreview(o.ID, "interrupted", "desktopd", a.Target.Node, a.Attempt,
					"Session restored. The previous mock run ended with desktopd. Retry to start a new attempt."); err != nil {
					s.coordinatorPreview = nil
					return err
				}
			}
		}
	}
	for _, g := range p.goals {
		if err := s.blockStoppedMockGoal(g.ID); err != nil {
			s.coordinatorPreview = nil
			return err
		}
	}
	return nil
}

func (p *coordinatorPreview) revision() uint64 {
	if p == nil {
		return 0
	}
	return uint64(len(p.events))
}

func (p *coordinatorPreview) viewRevision() uint64 { return p.revision() + p.transient }

func (p *coordinatorPreview) eventLimit() int {
	if p.native != nil {
		return 12000
	}
	return previewMaxEvents
}

func (p *coordinatorPreview) journalLimit() int64 {
	if p.native != nil {
		return 16 * 1024 * 1024
	}
	return previewMaxJournal
}

func (p *coordinatorPreview) find(id uint64) *domainipc.PreviewObjective {
	for i := range p.objectives {
		if p.objectives[i].ID == id {
			return &p.objectives[i]
		}
	}
	return nil
}

func (p *coordinatorPreview) attemptRevision(id uint64, node string) uint64 {
	for i := len(p.events) - 1; i >= 0; i-- {
		e := p.events[i]
		if e.Objective == id && e.Kind != "guidance" && e.Kind != "said" &&
			(e.Node == node || e.Kind == "dispatched" || (e.Kind == "redirected" && len(e.Targets) == 1 && e.Targets[0].Node == node)) {
			return e.Sequence
		}
	}
	return 0
}

func previewAssignment(o *domainipc.PreviewObjective, node string) *domainipc.PreviewAssignment {
	for i := range o.Assignments {
		if o.Assignments[i].Target.Node == node {
			return &o.Assignments[i]
		}
	}
	return nil
}

func previewExecuting(state string) bool {
	return state == "Queued" || state == "Working" || state == "Stopping" || state == previewWaiting
}

func (p *coordinatorPreview) apply(e domainipc.PreviewEvent) error {
	if e.Sequence != p.revision()+1 {
		return errors.New("coordinator preview journal has a sequence gap")
	}
	if e.Kind == "said" || strings.HasPrefix(e.Kind, "native.") {
		p.events = append(p.events, e)
		return nil
	}
	if strings.HasPrefix(e.Kind, "goal.") {
		if err := p.applyGoalDecision(e); err != nil {
			return err
		}
		p.events = append(p.events, e)
		return nil
	}
	o := p.find(e.Objective)
	if e.Kind == "interpreted" {
		if o != nil || e.Sequence != e.Objective {
			return errors.New("coordinator preview journal has a duplicate objective")
		}
		if e.Goal != 0 {
			if err := p.registerGoal(e); err != nil {
				return err
			}
		}
		p.objectives = append(p.objectives, domainipc.PreviewObjective{ID: e.Objective, Goal: e.Goal, Text: e.Text, Script: e.Script, State: previewPlan})
		o = &p.objectives[len(p.objectives)-1]
	} else if o == nil {
		return errors.New("coordinator preview journal refers to an unknown objective")
	}
	if g := p.findGoal(o.Goal); g != nil {
		g.Revision = e.Sequence
		if e.Kind == "result" || e.Kind == "failed" || e.Kind == "interrupted" {
			g.From, g.To, g.Cause = e.Node, "Home", e.Sequence
			g.FromHome, g.ToHome = false, true
		}
	}
	switch e.Kind {
	case "interpreted", "retargeted":
		o.Assignments = nil
		for _, target := range e.Targets {
			o.Assignments = append(o.Assignments, domainipc.PreviewAssignment{
				Target: target, Provider: e.Provider, State: "Proposed",
			})
			if e.Provider == "" {
				o.Assignments[len(o.Assignments)-1].Session = fmt.Sprintf("mock:%s/%d", target.Node, target.CreatedAt)
			}
		}
	case "dispatched":
		for i := range o.Assignments {
			o.Assignments[i].Attempt, o.Assignments[i].State = 1, "Queued"
		}
		o.State = previewRunning
	case "completed":
		o.State = previewCompleted
	case "draft.cancelled":
		o.State = previewCancelled
	default:
		a := previewAssignment(o, e.Node)
		if a == nil || (e.Kind != "retried" && e.Attempt != a.Attempt) {
			return errors.New("coordinator preview journal refers to an unknown attempt")
		}
		if e.Kind == "session.bound" {
			a.Session = e.Session
			p.events = append(p.events, e)
			return nil
		}
		if e.Kind == "guidance" {
			a.Guidance = e.Text
			p.events = append(p.events, e)
			return nil
		}
		a.Request, a.Question = 0, ""
		switch e.Kind {
		case "started", "output", "approval.granted", "approval.responded", "approval.withdrawn":
			a.State = "Working"
		case "stop.requested":
			a.State = "Stopping"
		case "approval.requested":
			a.State, a.Request, a.Question = previewWaiting, e.Sequence, e.Text
		case "result":
			a.State, a.Result = "Result returned", e.Text
			a.Artifacts = slices.Clone(e.Artifacts)
		case "failed":
			a.State = "Failed"
		case "interrupted":
			a.State = "Interrupted"
		case "cancelled", "approval.denied":
			a.State = previewCancelled
		case "retried":
			a.State, a.Attempt, a.Result = "Queued", e.Attempt, ""
			a.Artifacts = nil
		case "redirected":
			if len(e.Targets) != 1 {
				return errors.New("coordinator preview journal has an invalid redirect target")
			}
			target := e.Targets[0]
			*a = domainipc.PreviewAssignment{Target: target, Session: fmt.Sprintf("mock:%s/%d", target.Node, target.CreatedAt), State: "Queued", Attempt: a.Attempt + 1}
		default:
			return fmt.Errorf("unknown coordinator preview event %q", e.Kind)
		}
		o.State = previewObjectiveState(o.Assignments)
		if o.State == previewReview && p.conversationalObjective(o.ID) {
			o.State = previewCompleted
		}
	}
	p.events = append(p.events, e)
	return nil
}

func (p *coordinatorPreview) conversationalObjective(id uint64) bool {
	return slices.ContainsFunc(p.events, func(e domainipc.PreviewEvent) bool {
		return e.Objective == id && e.Kind == "dispatched" && (e.Prompt != "" || e.Provider != "")
	})
}

func previewObjectiveState(assignments []domainipc.PreviewAssignment) string {
	for _, state := range []string{previewWaiting, "Working", "Stopping", "Queued", "Failed", "Interrupted", previewCancelled} {
		for _, a := range assignments {
			if a.State == state {
				switch state {
				case "Working", "Stopping", "Queued":
					return previewRunning
				case "Failed", "Interrupted":
					return previewAttention
				default:
					return state
				}
			}
		}
	}
	return previewReview
}

func writePreviewJournal(path string, events []domainipc.PreviewEvent, limit int64) error {
	f, err := os.CreateTemp(filepath.Dir(path), ".coordinator-preview-*")
	if err != nil {
		return err
	}
	defer os.Remove(f.Name())
	err = json.NewEncoder(f).Encode(events)
	if err == nil {
		if info, statErr := f.Stat(); statErr != nil {
			err = statErr
		} else if info.Size() > limit {
			err = errors.New("the coordinator journal exceeds the size limit")
		}
	}
	if err == nil {
		err = f.Sync()
	}
	if closeErr := f.Close(); err == nil {
		err = closeErr
	}
	if err != nil {
		return err
	}
	return os.Rename(f.Name(), path)
}

func (s *Service) commitPreviewEvent(e domainipc.PreviewEvent) (domainipc.PreviewReceipt, error) {
	return s.commitPreviewEvents(e)
}

// Commit a group of facts before publishing any of its revisions. The
// automatic dispatch and the interpreted objective share one journal write.
func (s *Service) commitPreviewEvents(events ...domainipc.PreviewEvent) (domainipc.PreviewReceipt, error) {
	p := s.coordinatorPreview
	if len(p.events)+len(events) > p.eventLimit() {
		return domainipc.PreviewReceipt{}, errors.New("the coordinator journal is full")
	}
	next := *p
	next.events = slices.Clone(p.events)
	next.objectives = slices.Clone(p.objectives)
	next.goals = slices.Clone(p.goals)
	for i := range next.objectives {
		next.objectives[i].Assignments = slices.Clone(next.objectives[i].Assignments)
	}
	var objective uint64
	at := s.unixNow()
	for _, e := range events {
		e.Sequence, e.At = next.revision()+1, at
		if e.Kind == "interpreted" {
			objective = e.Sequence
		}
		if e.Objective == 0 {
			e.Objective = objective
		}
		if err := next.apply(e); err != nil {
			return domainipc.PreviewReceipt{}, err
		}
	}
	if err := writePreviewJournal(p.path, next.events, p.journalLimit()); err != nil {
		return domainipc.PreviewReceipt{}, fmt.Errorf("save coordinator preview: %w", err)
	}
	committed := next.events[len(p.events):]
	p.events, p.objectives, p.goals = next.events, next.objectives, next.goals
	for _, e := range committed {
		s.publish(Update{Kind: domainipc.CoordinatorPreviewEvent, CoordinatorRevision: e.Sequence + p.transient})
	}
	last := committed[len(committed)-1]
	return domainipc.PreviewReceipt{Objective: last.Objective, Revision: last.Sequence}, nil
}

func (s *Service) commitPreview(id uint64, kind, source, node string, attempt int, text string) (domainipc.PreviewReceipt, error) {
	return s.commitPreviewEvent(domainipc.PreviewEvent{
		Objective: id, Kind: kind, Source: source, Node: node, Attempt: attempt, Text: text,
	})
}

func (s *Service) CoordinatorPreviewView(q domainipc.PreviewQuery) (domainipc.PreviewView, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	p := s.coordinatorPreview
	if p == nil {
		return domainipc.PreviewView{}, ErrCoordinatorPreviewDisabled
	}
	if q.Attempt < 0 || (q.Attempt > 0 && (q.Node == "" || q.Objective == 0)) {
		return domainipc.PreviewView{}, errors.New("choose the ship task for this attempt")
	}
	if q.Goal != 0 || q.GoalsOnly {
		if q.Node != "" || q.Objective != 0 || q.Conversation || (q.GoalsOnly && q.Goal != 0) {
			return domainipc.PreviewView{}, errors.New("choose a single goal query")
		}
		if q.Goal != 0 {
			return p.goalView(q.Goal, q.Before)
		}
		v := domainipc.PreviewView{Revision: p.viewRevision()}
		p.appendGoalPage(&v, q.Before)
		return v, nil
	}
	if q.Conversation {
		if q.Node != "" || q.Objective != 0 {
			return domainipc.PreviewView{}, errors.New("the conversation is scoped to Home")
		}
		v := p.conversation(q.Before)
		p.providerView(&v, 0)
		return v, nil
	}
	v := domainipc.PreviewView{Revision: p.viewRevision(), Session: previewHomeSession, Nodes: s.names.Names()}
	if q.Objective != 0 {
		o := p.find(q.Objective)
		if o == nil || (q.Node != "" && previewAssignment(o, q.Node) == nil) {
			return v, errors.New("no matching objective")
		}
		detail := *o
		detail.Assignments = slices.Clone(o.Assignments)
		if q.Node != "" {
			detail.Assignments = slices.DeleteFunc(detail.Assignments, func(a domainipc.PreviewAssignment) bool { return a.Target.Node != q.Node })
		}
		v.Objective = &detail
		p.providerView(&v, q.Objective)
		past := q.Attempt > 0 && q.Attempt != detail.Assignments[0].Attempt
		if past {
			v.Streaming, v.Pending = "", nil
			detail.Assignments[0].Artifacts = nil
			detail.Assignments[0].Result = ""
		}
		if p.native != nil {
			v.Objective.Text = providerPacketText(v.Objective.Text, 2800)
			for i := range v.Objective.Assignments {
				a := &v.Objective.Assignments[i]
				a.Result = providerPacketText(a.Result, 2800)
			}
		}
		for i := len(p.events) - 1; i >= 0 && len(v.Events) < 18; i-- {
			e := p.events[i]
			if q.Attempt != 0 && e.Attempt != q.Attempt {
				continue
			}
			if e.Kind != "said" && !strings.HasPrefix(e.Kind, "native.") && e.Objective == q.Objective && (q.Node == "" || e.Node == "" || e.Node == q.Node) {
				e.Prompt, e.Reply, e.Key, e.Workspace = "", "", "", ""
				e.GoalText = ""
				if !past && len(e.Artifacts) > 0 {
					if current := previewAssignment(o, e.Node); current != nil && current.Attempt == e.Attempt {
						e.Artifacts = nil
					}
				}
				if p.native != nil {
					e.Text = providerPacketText(e.Text, 2800)
				}
				if p.native == nil || packetFitsDetail(v, e) {
					v.Events = append(v.Events, e)
				} else {
					break
				}
			}
		}
		slices.Reverse(v.Events)
		return v, nil
	}
	p.providerView(&v, 0)
	for i := len(p.objectives) - 1; i >= 0; i-- {
		o := p.objectives[i]
		if p.native != nil && len(v.Objectives) >= previewMaxObjectives && p.native.runs[o.ID] == nil {
			continue
		}
		o.Assignments = slices.Clone(o.Assignments)
		if q.Node != "" {
			o.Assignments = slices.DeleteFunc(o.Assignments, func(a domainipc.PreviewAssignment) bool { return a.Target.Node != q.Node })
			if len(o.Assignments) == 0 {
				continue
			}
		}
		// The compact Home projection carries only labels and state.
		for j := range o.Assignments {
			o.Assignments[j].Result = ""
			o.Assignments[j].Question = ""
			o.Assignments[j].Guidance = ""
			o.Assignments[j].Artifacts = nil
		}
		// Limit the wire size independently of the full objective text.
		runes := []rune(o.Text)
		if len(runes) > 92 {
			o.Text = string(runes[:92]) + "…"
		}
		v.Objectives = append(v.Objectives, o)
	}
	if q.Node == "" {
		p.appendGoalPage(&v, 0)
	}
	return v, nil
}

func (s *Service) previewTargets(primary string, parallel bool) ([]domainipc.PreviewTarget, error) {
	names := s.names.Names()
	if len(names) == 0 || (parallel && len(names) < 2) {
		return nil, errors.New("this plan needs more named Nodes")
	}
	if primary == "" {
		primary = names[0]
	}
	if !s.names.Exists(primary) {
		return nil, ErrUnknownDomain
	}
	selected := []string{primary}
	if parallel {
		for _, node := range names {
			if node != primary {
				selected = append(selected, node)
				break
			}
		}
	}
	targets := make([]domainipc.PreviewTarget, 0, len(selected))
	for _, node := range selected {
		targets = append(targets, domainipc.PreviewTarget{Node: node, CreatedAt: s.names.Node(node).CreatedAt})
	}
	return targets, nil
}

func (s *Service) previewTargetCurrent(target domainipc.PreviewTarget) bool {
	return s.deleting != target.Node && s.names.Exists(target.Node) && s.names.Node(target.Node).CreatedAt == target.CreatedAt
}

func (s *Service) previewTargetAvailable(target domainipc.PreviewTarget) error {
	if !s.previewTargetCurrent(target) {
		return fmt.Errorf("Node %s changed. Create a plan for the current Node.", target.Node)
	}
	for _, o := range s.coordinatorPreview.objectives {
		if a := previewAssignment(&o, target.Node); a != nil && previewExecuting(a.State) {
			return fmt.Errorf("Node %s already has a running or waiting attempt", target.Node)
		}
	}
	return nil
}

func (s *Service) CoordinatorPreviewCommand(c domainipc.PreviewCommand) (domainipc.PreviewReceipt, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	p := s.coordinatorPreview
	if p == nil {
		return domainipc.PreviewReceipt{}, ErrCoordinatorPreviewDisabled
	}
	if strings.HasPrefix(c.Op, "goal.") {
		return s.commandGoal(c)
	}
	if p.native != nil {
		return s.commandProvider(c)
	}
	if c.Op == "interpret" {
		return s.interpretPreview(c)
	}
	if c.Op == "say" {
		return s.sayPreview(c)
	}
	o := p.find(c.Objective)
	if o == nil {
		return domainipc.PreviewReceipt{}, errors.New("choose an objective")
	}
	switch c.Op {
	case "retarget":
		if o.State == previewPlan {
			targets, err := s.previewTargets(c.Node, o.Script == "Parallel comparison")
			if err != nil {
				return domainipc.PreviewReceipt{}, err
			}
			return s.commitPreviewEvent(domainipc.PreviewEvent{
				Objective: o.ID, Kind: "retargeted", Source: "operator", Targets: targets,
			})
		}
	case "dispatch":
		if o.State == previewPlan {
			for _, a := range o.Assignments {
				if err := s.previewTargetAvailable(a.Target); err != nil {
					return domainipc.PreviewReceipt{}, err
				}
			}
			r, err := s.commitPreview(o.ID, "dispatched", "operator", "", 0, "Operator dispatched the reviewed plan.")
			if err == nil {
				for _, a := range o.Assignments {
					s.schedulePreviewAssignment(o.ID, a.Target.Node, "start")
				}
			}
			return r, err
		}
	case "complete":
		if o.State == previewReview {
			return s.commitPreview(o.ID, "completed", "operator", "", 0, "Operator accepted the returned results.")
		}
	case "cancel-draft":
		if o.State == previewPlan {
			return s.commitPreview(o.ID, "draft.cancelled", "operator", "", 0, "Operator discarded the plan.")
		}
	case "approve", "deny", "cancel", "retry", "steer":
		return s.commandPreviewAttempt(o, c, domainipc.PreviewEvent{})
	}
	return domainipc.PreviewReceipt{}, errors.New("the objective changed or this action is unavailable")
}

func (s *Service) interpretPreview(c domainipc.PreviewCommand) (domainipc.PreviewReceipt, error) {
	p := s.coordinatorPreview
	if c.Key == "" || len(c.Key) > 64 {
		return domainipc.PreviewReceipt{}, errors.New("objective submission requires a request key")
	}
	for _, e := range p.events {
		if e.Key == c.Key {
			return domainipc.PreviewReceipt{Objective: e.Objective, Revision: e.Sequence}, nil
		}
	}
	if len(p.objectives) >= previewMaxObjectives {
		return domainipc.PreviewReceipt{}, errors.New("this review profile holds ten objectives; start a fresh review profile for more")
	}
	text, err := previewInput(c.Text)
	if err != nil {
		return domainipc.PreviewReceipt{}, err
	}
	script := "Draft with approval"
	lower := strings.ToLower(text)
	switch {
	case strings.Contains(lower, "fail") || strings.Contains(lower, "handoff"):
		script = "Handoff with recovery"
	case strings.Contains(lower, "compare") || strings.Contains(lower, "parallel"):
		script = "Parallel comparison"
	}
	targets, err := s.previewTargets(c.Node, script == "Parallel comparison")
	if err != nil {
		return domainipc.PreviewReceipt{}, err
	}
	return s.commitPreviewEvent(domainipc.PreviewEvent{
		Kind: "interpreted", Source: "mock coordinator", Text: text, Key: c.Key, Script: script, Targets: targets,
	})
}

func previewInput(text string) (string, error) {
	if !utf8.ValidString(text) {
		return "", errors.New("enter a valid UTF-8 message")
	}
	text = strings.Join(strings.Fields(text), " ")
	if text == "" || len(text) > previewMaxText || strings.ContainsFunc(text, unicode.IsControl) {
		return "", fmt.Errorf("enter a message up to %d UTF-8 bytes", previewMaxText)
	}
	return text, nil
}

func (s *Service) commandPreviewAttempt(o *domainipc.PreviewObjective, c domainipc.PreviewCommand, e domainipc.PreviewEvent) (domainipc.PreviewReceipt, error) {
	a := previewAssignment(o, c.Node)
	if a == nil || a.Attempt != c.Attempt || c.Attempt < 1 {
		return domainipc.PreviewReceipt{}, errors.New("the selected attempt changed")
	}
	e.Objective, e.Source, e.Node, e.Attempt = o.ID, "operator", c.Node, c.Attempt
	commit := func(kind, text string) (domainipc.PreviewReceipt, error) {
		e.Kind, e.Text = kind, text
		return s.commitPreviewEvent(e)
	}
	switch c.Op {
	case "approve", "deny":
		if a.State == previewWaiting && a.Request != 0 && a.Request == c.Request {
			if c.Op == "deny" {
				r, err := commit("approval.denied", "Operator denied the simulated write.")
				if err == nil {
					err = s.blockStoppedMockGoal(o.Goal)
				}
				return r, err
			}
			if !s.previewTargetCurrent(a.Target) {
				return domainipc.PreviewReceipt{}, fmt.Errorf("Node %s changed. Cancel this attempt and create a new plan.", a.Target.Node)
			}
			r, err := commit("approval.granted", "Operator approved the simulated write for this attempt.")
			if err == nil {
				s.schedulePreviewAssignment(o.ID, c.Node, "result")
			}
			return r, err
		}
	case "cancel":
		if previewExecuting(a.State) {
			r, err := commit("cancelled", "Operator cancelled this attempt.")
			if err == nil {
				err = s.blockStoppedMockGoal(o.Goal)
			}
			return r, err
		}
	case "retry":
		if (a.State == "Failed" || a.State == "Interrupted" || a.State == previewCancelled) && a.Attempt < 3 {
			if err := s.previewTargetAvailable(a.Target); err != nil {
				return domainipc.PreviewReceipt{}, err
			}
			e.Attempt++
			e.Kind, e.Text = "retried", "Operator started a new attempt in the same mock session."
			var facts []domainipc.PreviewEvent
			if g := s.coordinatorPreview.findGoal(o.Goal); g != nil && g.State != previewRunning {
				if g.State != goalInput {
					return domainipc.PreviewReceipt{}, errors.New("the goal already has a result")
				}
				facts = append(facts, domainipc.PreviewEvent{Kind: "goal.answered", Objective: g.ID, Goal: g.ID, Source: "operator", Cause: g.Revision, Text: "Retry " + c.Node})
			}
			r, err := s.commitPreviewEvents(append(facts, e)...)
			if err == nil {
				s.schedulePreviewAssignment(o.ID, c.Node, "start")
			}
			return r, err
		}
	case "steer":
		if previewExecuting(a.State) {
			guidance, err := previewInput(c.Text)
			if err != nil {
				return domainipc.PreviewReceipt{}, err
			}
			return commit("guidance", guidance)
		}
	}
	return domainipc.PreviewReceipt{}, errors.New("this attempt or exact approval request is no longer actionable")
}

func (s *Service) schedulePreviewAssignment(id uint64, node, phase string) {
	s.schedulePreview(id, *previewAssignment(s.coordinatorPreview.find(id), node), phase)
}

// The scripted provider emits bounded facts. Each callback is fenced to the
// current attempt and phase so cancellation and retry cannot settle old work.
func (s *Service) schedulePreview(id uint64, a domainipc.PreviewAssignment, phase string) {
	p := s.coordinatorPreview
	revision := p.attemptRevision(id, a.Target.Node)
	delays := map[string]time.Duration{
		"start": 600 * time.Millisecond, "first": 1800 * time.Millisecond,
		"checkpoint": 3800 * time.Millisecond, "result": 2400 * time.Millisecond,
	}
	p.schedule(delays[phase], func() {
		s.mu.Lock()
		defer s.mu.Unlock()
		o := p.find(id)
		if p != s.coordinatorPreview || o == nil {
			return
		}
		current := previewAssignment(o, a.Target.Node)
		if current == nil || current.Attempt != a.Attempt || p.attemptRevision(id, a.Target.Node) != revision {
			return
		}
		kind, message, next := previewProviderFact(phase, o.Script, a.Target.Node, a.Attempt)
		if kind == "result" {
			message = mockReport(*o, message)
		}
		if !s.previewTargetCurrent(a.Target) {
			kind, message, next = "interrupted", "The assigned Node no longer exists in this context.", ""
		}
		if kind == "result" && current.Guidance != "" {
			message += " Guidance considered: " + current.Guidance
		}
		fact := domainipc.PreviewEvent{
			Objective: id, Kind: kind, Source: "mock provider", Node: a.Target.Node, Attempt: a.Attempt, Text: message,
		}
		if kind == "result" {
			fact.Reply = previewResultReply(*o, fact)
		}
		if _, err := s.commitPreviewEvent(fact); err != nil {
			if s.reportPersistence != nil {
				s.reportPersistence(err)
			}
			return
		}
		if kind == "result" && o.Goal != 0 {
			if err := s.finishMockGoal(*p.find(id), fact); err != nil && s.reportPersistence != nil {
				s.reportPersistence(err)
			}
		}
		if kind == "failed" || kind == "interrupted" {
			if err := s.blockStoppedMockGoal(o.Goal); err != nil && s.reportPersistence != nil {
				s.reportPersistence(err)
			}
		}
		if next != "" {
			s.schedulePreviewAssignment(id, a.Target.Node, next)
		}
	})
}

func previewResultReply(o domainipc.PreviewObjective, result domainipc.PreviewEvent) string {
	reply := previewEventReply(result)
	for _, a := range o.Assignments {
		if a.Target.Node != result.Node && a.State != "Result returned" {
			return reply
		}
	}
	switch o.Script {
	case mockReleaseDraft, mockReleaseCheck, mockReleaseDate, mockReleaseRevise, mockReleaseVerify, mockGoalRevision:
		return reply
	case "Parallel comparison":
		return reply + " Both ships flagged an example. I'd check the two examples before revising the release notes."
	case "Handoff with recovery", "Workspace handoff":
		return reply + " I'd confirm the owner and the next action before we hand this over."
	default:
		return reply + " I'd resolve the two follow-up questions before sharing the draft."
	}
}

func previewProviderFact(phase, script, node string, attempt int) (kind, message, next string) {
	switch phase {
	case "start":
		return "started", "Mock session accepted the scoped assignment.", "first"
	case "first":
		return "output", "Read the assigned fixture and identified the relevant section.", "checkpoint"
	case "checkpoint":
		switch {
		case script == "Draft with approval":
			return "approval.requested", "Allow the mock agent to save draft.md in its simulated workspace?", ""
		case script == "Handoff with recovery" && attempt == 1:
			return "failed", "The simulated handoff fixture was temporarily unavailable. Retry is available.", ""
		default:
			return "output", "Prepared the finding and its evidence reference.", "result"
		}
	default:
		switch script {
		case "Parallel comparison":
			return "result", "Compared the " + node + " fixture with the requested baseline. One example needs follow-up. Mock artifact: comparison.md.", ""
		case "Handoff with recovery":
			return "result", "The fixture is available. Captured the handoff owner and next action. Mock artifact: handoff.md.", ""
		case "Workspace handoff":
			return "result", "Outlined the migration handoff with an owner, validation step, and next action. Mock artifact: handoff.md.", ""
		default:
			return "result", "Drafted the requested review from the fixture and included two follow-up questions. Mock artifact: draft.md.", ""
		}
	}
}
