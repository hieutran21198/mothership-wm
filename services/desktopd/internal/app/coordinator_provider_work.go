package app

import (
	"encoding/json"
	"errors"
	"io"
	"strings"

	"mothership-wm/internal/domainipc"
)

type providerWorkGoal struct {
	domainipc.PreviewGoal
	Approvals []providerWorkApproval `json:"awaiting_permission,omitempty"`
}

type providerWorkApproval struct {
	Node     string `json:"node"`
	Task     uint64 `json:"task"`
	Attempt  int    `json:"attempt"`
	Request  uint64 `json:"request"`
	Question string `json:"question"`
}

type providerWorkPage struct {
	Goals []providerWorkGoal           `json:"open_goals,omitempty"`
	Goal  *domainipc.PreviewGoal       `json:"goal,omitempty"`
	Tasks []domainipc.PreviewObjective `json:"tasks,omitempty"`
	Next  uint64                       `json:"next_before,omitempty"`
}

func (p *coordinatorPreview) readProviderWork(run *providerRun, args json.RawMessage) (string, error) {
	var query struct{ Goal, Before uint64 }
	decoder := json.NewDecoder(strings.NewReader(string(args)))
	decoder.DisallowUnknownFields()
	if err := decoder.Decode(&query); err != nil || decoder.Decode(new(any)) != io.EOF || strings.TrimSpace(string(args)) == "null" {
		return "", errors.New("get_work expects an optional goal ID and pagination cursor")
	}
	if !run.operatorInput {
		if run.goal == 0 || (query.Goal != 0 && query.Goal != run.goal) {
			return "", errors.New("this review can inspect only its assigned goal")
		}
		query.Goal = run.goal
	}
	page := providerWorkPage{}
	if query.Goal == 0 {
		p.openProviderWork(&page, query.Before)
		if len(page.Goals) == 0 && page.Next == 0 {
			return `{"open_goals":[]}`, nil
		}
	} else {
		v, err := p.goalView(query.Goal, query.Before)
		if err != nil {
			return "", err
		}
		page.Goal = v.Goal
		page.Goal.Evidence = providerPacketText(page.Goal.Evidence, 1600)
		page.Next = v.NextMember
		for _, item := range v.Objectives {
			original := p.find(item.ID)
			for i := range item.Assignments {
				a := &item.Assignments[i]
				source := previewAssignment(original, a.Target.Node)
				a.Session = ""
				a.Artifacts = nil
				for _, file := range source.Artifacts {
					a.Artifacts = append(a.Artifacts, domainipc.PreviewArtifact{Path: file.Path, Status: file.Status, Digest: file.Digest})
				}
				a.Question = source.Question
				a.Result = providerPacketText(source.Result, 700)
			}
			page.Tasks = append(page.Tasks, item)
			if !page.fits() {
				page.Tasks = page.Tasks[:len(page.Tasks)-1]
				page.Next = item.ID + 1
				break
			}
		}
	}
	data, err := json.Marshal(page)
	return string(data), err
}

func (p *coordinatorPreview) openProviderWork(page *providerWorkPage, before uint64) {
	// At most four managed ships can actively wait for a tool permission.
	approvals := make(map[uint64][]providerWorkApproval)
	for _, run := range p.native.runs {
		if run.objective != 0 && run.goal != 0 && run.pending != nil {
			approvals[run.goal] = append(approvals[run.goal], providerWorkApproval{Node: run.node, Task: run.objective, Attempt: run.attempt, Request: run.pending.ID, Question: providerPacketText(run.pending.Summary, 420)})
		}
	}
	for {
		v := domainipc.PreviewView{}
		p.appendGoalPage(&v, before)
		for _, goal := range v.Goals {
			if goal.State == previewCompleted {
				continue
			}
			page.Goals = append(page.Goals, providerWorkGoal{PreviewGoal: goal, Approvals: approvals[goal.ID]})
			if !page.fits() {
				page.Goals = page.Goals[:len(page.Goals)-1]
				page.Next = goal.ID + 1
				return
			}
		}
		page.Next = v.NextGoal
		if v.NextGoal == 0 || len(page.Goals) > 0 {
			return
		}
		before = v.NextGoal
	}
}

func (v *providerWorkPage) fits() bool {
	data, err := json.Marshal(v)
	return err == nil && len(data) <= domainipc.MaxPacket-256
}
