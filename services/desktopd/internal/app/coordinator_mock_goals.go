package app

import (
	"errors"
	"fmt"
	"strings"

	"mothership-wm/internal/domainipc"
)

// These scripts only run in the simulated review profile.
const (
	mockReleaseDraft  = "Release announcement"
	mockReleaseCheck  = "Check announcement"
	mockReleaseDate   = "Check release calendar"
	mockReleaseRevise = "Revise announcement"
	mockReleaseVerify = "Verify revised announcement"
	mockGoalRevision  = "Revise returned result"
)

// A failed, denied or interrupted fixture leaves a concrete decision on
// Home after its last active sibling has settled.
func (s *Service) blockStoppedMockGoal(id uint64) error {
	p := s.coordinatorPreview
	g := p.findGoal(id)
	if g == nil || g.State != previewRunning {
		return nil
	}
	var stopped string
	for _, o := range p.objectives {
		if o.Goal != id {
			continue
		}
		for _, a := range o.Assignments {
			if previewExecuting(a.State) {
				return nil
			}
			switch a.State {
			case "Failed", "Interrupted", previewCancelled:
				stopped = fmt.Sprintf("%s · %s. What should Home check before continuing?", a.Target.Node, a.State)
			}
		}
	}
	if stopped != "" {
		_, err := s.commitPreviewEvent(domainipc.PreviewEvent{Goal: id, Objective: id, Kind: "goal.blocked", Cause: p.revision(), Source: "desktopd", Text: stopped})
		return err
	}
	return nil
}

func mockAnnouncementScript(intent string) string {
	if strings.Contains(intent, "release announcement") || strings.Contains(intent, "thông báo cập nhật") {
		return mockReleaseDraft
	}
	return ""
}

func mockReport(o domainipc.PreviewObjective, message string) string {
	switch o.Script {
	case mockReleaseDraft:
		return "Draft announcement: the app update is ready. The publication date still needs verification."
	case mockReleaseCheck:
		return "I checked the submitted draft. It has no confirmed release date."
	case mockReleaseDate:
		return "I also checked the release calendar. It has no confirmed release date."
	case mockReleaseRevise, mockGoalRevision:
		return o.Text
	case mockReleaseVerify:
		// The submitted task contains the exact revision sent by Docs.
		return "Ops checked the revised announcement.\n" + o.Text
	}
	return message
}

// The deterministic review provider uses the same durable goal, handoff and
// operator-decision records as the account-backed providers.
func (s *Service) finishMockGoal(o domainipc.PreviewObjective, result domainipc.PreviewEvent) error {
	p := s.coordinatorPreview
	g := p.findGoal(o.Goal)
	if g == nil || g.State != previewRunning {
		return nil
	}
	for _, a := range o.Assignments {
		if previewExecuting(a.State) {
			return nil
		}
	}
	cause := p.revision()
	node, script, brief := "", "", ""
	switch o.Script {
	case mockReleaseDraft:
		node, script, brief = "Ops", mockReleaseCheck, "Check the release date against the draft.\n"+result.Text
	case mockReleaseCheck:
		node, script, brief = "Ops", mockReleaseDate, "Check the release calendar for the date missing from the draft."
	case mockReleaseDate:
		_, err := s.commitPreviewEvent(domainipc.PreviewEvent{Kind: "goal.blocked", Objective: g.ID, Goal: g.ID, Cause: cause, Source: "mock coordinator", Text: "Docs checked the draft and Ops checked the release calendar. Neither gives a date. What release date should Docs use?"})
		return err
	case mockReleaseRevise:
		node, script, brief = "Ops", mockReleaseVerify, result.Text
	default:
		var reports []string
		for _, a := range o.Assignments {
			if a.State != "Result returned" {
				return s.blockStoppedMockGoal(g.ID)
			}
			reports = append(reports, fmt.Sprintf("%s · attempt %d\n%s", a.Target.Node, a.Attempt, a.Result))
		}
		_, err := s.commitPreviewEvent(domainipc.PreviewEvent{Kind: "goal.ready", Objective: g.ID, Goal: g.ID, Cause: cause, Source: "mock coordinator", Text: strings.Join(reports, "\n\n")})
		return err
	}
	_, err := s.dispatchMockFollowup(g.ID, cause, node, script, brief)
	if err != nil {
		_, err = s.commitPreviewEvent(domainipc.PreviewEvent{Kind: "goal.blocked", Objective: g.ID, Goal: g.ID, Cause: cause, Source: "mock coordinator", Text: fmt.Sprintf("The %s step could not start: %s. When should Home try the handoff again?", node, err)})
	}
	return err
}

func (s *Service) dispatchMockFollowup(goal, cause uint64, node, script, text string, prefix ...domainipc.PreviewEvent) (domainipc.PreviewReceipt, error) {
	p := s.coordinatorPreview
	if !s.names.Exists(node) {
		return domainipc.PreviewReceipt{}, fmt.Errorf("Node %s is unavailable", node)
	}
	target := s.previewNamedTarget(node)
	if err := s.previewTargetAvailable(target); err != nil {
		return domainipc.PreviewReceipt{}, err
	}
	if len(p.objectives) >= previewMaxObjectives {
		return domainipc.PreviewReceipt{}, errors.New("the simulated review profile holds ten tasks")
	}
	events := append(prefix, domainipc.PreviewEvent{Kind: "interpreted", Goal: goal, Cause: cause, Source: "mock coordinator", Script: script, Text: text, Targets: []domainipc.PreviewTarget{target}},
		domainipc.PreviewEvent{Kind: "dispatched", Source: "mock coordinator", Node: node, Reply: "I sent the next step to " + node + "."})
	r, err := s.commitPreviewEvents(events...)
	if err == nil {
		s.schedulePreviewAssignment(r.Objective, node, "start")
	}
	return r, err
}

func (s *Service) resumeMockGoal(g domainipc.PreviewGoal, e domainipc.PreviewEvent) (domainipc.PreviewReceipt, error) {
	p := s.coordinatorPreview
	root := p.find(g.ID)
	if root == nil || len(root.Assignments) == 0 {
		return domainipc.PreviewReceipt{}, errors.New("no ship is available for this goal")
	}
	node, script := root.Assignments[0].Target.Node, mockGoalRevision
	text := providerText(g.Text+"\nRequested change: "+e.Text, 3200)
	if root.Script == mockReleaseDraft {
		script = mockReleaseRevise
		if e.Kind == "goal.answered" {
			text = "Updated announcement: the app update is scheduled for " + e.Text + "."
		} else {
			// Build from the most recent Docs output, before the Ops review wrapper.
			for i := len(p.objectives) - 1; i >= 0; i-- {
				work := p.objectives[i]
				if work.Goal == g.ID && work.Script == mockReleaseRevise && len(work.Assignments) > 0 && work.Assignments[0].Result != "" {
					text = providerText(work.Assignments[0].Result, 1800) + "\nAdditional release note: " + e.Text
					break
				}
			}
		}
	}
	seq := p.revision() + 1
	_, err := s.dispatchMockFollowup(g.ID, seq, node, script, text, e)
	if err != nil {
		return domainipc.PreviewReceipt{}, err
	}
	return domainipc.PreviewReceipt{Objective: g.ID, Revision: seq}, nil
}
