package app

import (
	"encoding/json"
	"errors"
	"fmt"
	"strings"
	"unicode/utf8"

	"mothership-wm/internal/domainipc"
)

const (
	goalReview = "Ready for review"
	goalInput  = "Waiting for input"
)

func (p *coordinatorPreview) findGoal(id uint64) *domainipc.PreviewGoal {
	if id == 0 {
		return nil
	}
	for i := len(p.goals) - 1; i >= 0; i-- {
		if p.goals[i].ID == id {
			return &p.goals[i]
		}
	}
	return nil
}

func (p *coordinatorPreview) registerGoal(e domainipc.PreviewEvent) error {
	if e.Goal == e.Objective {
		if e.GoalText == "" || (e.Completion != "automatic" && e.Completion != "review") {
			return errors.New("a new goal needs an intent and completion mode")
		}
		p.goals = append(p.goals, domainipc.PreviewGoal{ID: e.Goal, Text: e.GoalText, Completion: e.Completion, State: previewRunning})
	}
	g := p.findGoal(e.Goal)
	if g == nil || g.State != previewRunning {
		return errors.New("this goal is no longer taking assignments")
	}
	if e.Cause > 0 {
		if e.Cause > uint64(len(p.events)) {
			return errors.New("unknown handoff event")
		}
		source := p.events[e.Cause-1]
		if source.Objective != 0 {
			o := p.find(source.Objective)
			if o == nil || o.Goal != g.ID {
				return errors.New("the handoff belongs to another goal")
			}
		}
	}
	g.From = "Home"
	g.FromHome, g.ToHome = true, false
	if e.Cause > 0 && p.events[e.Cause-1].Node != "" {
		g.From = p.events[e.Cause-1].Node
		g.FromHome = false
	}
	g.To = ""
	if len(e.Targets) > 0 {
		g.To = e.Targets[0].Node
	}
	g.Cause = e.Sequence
	return nil
}

func (p *coordinatorPreview) applyGoalDecision(e domainipc.PreviewEvent) error {
	g := p.findGoal(e.Objective)
	if g == nil {
		return errors.New("unknown goal")
	}
	switch e.Kind {
	case "goal.completion":
		if (g.State != previewRunning && g.State != goalInput) || !validGoalCompletion(e.Completion) {
			return errors.New("the completion mode can only change before final review")
		}
		g.Completion = e.Completion
	case "goal.ready", "goal.blocked":
		if g.State != previewRunning || strings.TrimSpace(e.Text) == "" {
			return errors.New("this goal cannot settle without a current report")
		}
		for _, o := range p.objectives {
			if o.Goal == g.ID {
				for _, a := range o.Assignments {
					if previewExecuting(a.State) {
						return errors.New("a ship is still working on this goal")
					}
				}
			}
		}
		g.State = goalInput
		if e.Kind == "goal.ready" {
			g.State = goalReview
			if g.Completion == "automatic" {
				g.State = previewCompleted
			}
		}
		g.Evidence = e.Text
	case "goal.accepted":
		if g.State != goalReview {
			return errors.New("the goal has no result awaiting acceptance")
		}
		g.State = previewCompleted
	case "goal.revised", "goal.answered":
		if (e.Kind == "goal.answered" && g.State != goalInput) || (e.Kind == "goal.revised" && g.State != goalReview) {
			return errors.New("the goal is no longer waiting for this response")
		}
		g.State, g.Evidence = previewRunning, e.Text
	default:
		return fmt.Errorf("unknown goal event %q", e.Kind)
	}
	g.Revision = e.Sequence
	return nil
}

func validGoalCompletion(value string) bool { return value == "review" || value == "automatic" }

// An operator decision always targets the goal version displayed in Comms or
// on the Map. A reconnect may repeat that decision after a lost reply.
func (s *Service) commandGoal(c domainipc.PreviewCommand) (domainipc.PreviewReceipt, error) {
	p := s.coordinatorPreview
	g := p.findGoal(c.Objective)
	if g == nil || c.Request == 0 {
		return domainipc.PreviewReceipt{}, errors.New("open the current goal to respond")
	}
	if c.Op == "goal.completion" {
		if c.Request != g.Revision {
			return domainipc.PreviewReceipt{}, errors.New("the goal changed; open it again")
		}
		return s.commitPreviewEvent(domainipc.PreviewEvent{Kind: c.Op, Objective: g.ID, Goal: g.ID, Source: "operator", Cause: c.Request, Completion: c.Completion})
	}
	kind := map[string]string{"goal.accept": "goal.accepted", "goal.answer": "goal.answered", "goal.revise": "goal.revised"}[c.Op]
	if kind == "" {
		return domainipc.PreviewReceipt{}, errors.New("unknown goal action")
	}
	text := strings.TrimSpace(c.Text)
	if c.Op != "goal.accept" && (text == "" || len(text) > 2000 || !utf8.ValidString(text) || providerText(text, 2000) != text) {
		return domainipc.PreviewReceipt{}, errors.New("enter feedback or an answer up to 2000 UTF-8 bytes")
	}
	if c.Op == "goal.accept" {
		text = ""
	}
	if c.Request != g.Revision {
		for i := len(p.events) - 1; i >= 0 && p.events[i].Sequence > c.Request; i-- {
			e := p.events[i]
			if e.Objective == g.ID && e.Kind == kind && e.Cause == c.Request && e.Text == text {
				return domainipc.PreviewReceipt{Objective: g.ID, Revision: e.Sequence}, nil
			}
		}
		return domainipc.PreviewReceipt{}, errors.New("the goal changed; open the current result before responding")
	}
	e := domainipc.PreviewEvent{Objective: g.ID, Goal: g.ID, Kind: kind, Source: "operator", Cause: c.Request, Text: text}
	if kind != "goal.accepted" {
		e.Prompt = text
	}
	if p.native == nil && kind != "goal.accepted" {
		return s.resumeMockGoal(*g, e)
	}
	r, err := s.commitPreviewEvent(e)
	if err != nil || kind == "goal.accepted" {
		return r, err
	}
	err = s.resumeProviderGoal(r.Objective, r.Revision, text)
	return r, err
}

func fitsCoordinatorView(v *domainipc.PreviewView) bool {
	data, err := json.Marshal(v)
	return err == nil && len(data) <= domainipc.MaxPacket-256
}

// Use creation IDs as exclusive cursors so concurrent status changes never
// shuffle an older goal out of the next page.
func (p *coordinatorPreview) appendGoalPage(v *domainipc.PreviewView, before uint64) {
	for i := len(p.goals) - 1; i >= 0; i-- {
		g := p.goals[i]
		if before != 0 && g.ID >= before {
			continue
		}
		g.Text = providerPacketText(g.Text, 280)
		g.Evidence = providerPacketText(g.Evidence, 300)
		v.Goals = append(v.Goals, g)
		if !fitsCoordinatorView(v) {
			v.Goals = v.Goals[:len(v.Goals)-1]
			v.NextGoal = g.ID + 1
			return
		}
	}
}

func (p *coordinatorPreview) goalView(id, before uint64) (domainipc.PreviewView, error) {
	g := p.findGoal(id)
	if g == nil {
		return domainipc.PreviewView{}, errors.New("unknown goal")
	}
	detail := *g
	detail.Text = providerPacketText(detail.Text, 2300)
	detail.Evidence = providerPacketText(detail.Evidence, 6500)
	v := domainipc.PreviewView{Revision: p.viewRevision(), Goal: &detail}
	for i := len(p.objectives) - 1; i >= 0; i-- {
		o := p.objectives[i]
		if o.Goal != id || before != 0 && o.ID >= before {
			continue
		}
		v.Objectives = append(v.Objectives, compactPreviewObjective(o))
		if !fitsCoordinatorView(&v) {
			v.Objectives = v.Objectives[:len(v.Objectives)-1]
			v.NextMember = o.ID + 1
			break
		}
	}
	return v, nil
}

func compactPreviewObjective(o domainipc.PreviewObjective) domainipc.PreviewObjective {
	o.Text = providerPacketText(o.Text, 280)
	a := make([]domainipc.PreviewAssignment, len(o.Assignments))
	for i, item := range o.Assignments {
		item.Result, item.Guidance, item.Question = "", "", ""
		item.Artifacts = nil
		a[i] = item
	}
	o.Assignments = a
	return o
}
