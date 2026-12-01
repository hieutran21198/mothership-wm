//go:build linux && cgo && panel

package main

import (
	"testing"

	"mothership-wm/internal/domainipc"
)

func TestGoalReplyTargetsTheQuestionOrReportThatOpenedTheComposer(t *testing.T) {
	reply := domainipc.PreviewCommand{Op: "goal.answer", Objective: 7, Request: 21}
	for _, tc := range []struct {
		name string
		goal domainipc.PreviewGoal
		want bool
	}{
		{"same question", domainipc.PreviewGoal{ID: 7, Revision: 21, State: "Waiting for input"}, true},
		{"other goal", domainipc.PreviewGoal{ID: 8, Revision: 21, State: "Waiting for input"}, false},
		{"new question", domainipc.PreviewGoal{ID: 7, Revision: 22, State: "Waiting for input"}, false},
		{"final review", domainipc.PreviewGoal{ID: 7, Revision: 21, State: "Ready for review"}, false},
	} {
		t.Run(tc.name, func(t *testing.T) {
			if currentGoalReply(reply, &tc.goal) != tc.want {
				t.Errorf("unexpected eligibility for %+v", tc.goal)
			}
		})
	}
	reply.Op = "goal.revise"
	if !currentGoalReply(reply, &domainipc.PreviewGoal{ID: 7, Revision: 21, State: "Ready for review"}) {
		t.Fatal("the current final report should accept revision feedback")
	}
	if currentGoalReply(reply, nil) {
		t.Fatal("no report should accept no decision")
	}
}

func TestMemberControlsFollowTheirOwnGoal(t *testing.T) {
	savedSummary, savedGoal := coordinatorUI.summary, coordinatorUI.goalReport
	t.Cleanup(func() { coordinatorUI.summary, coordinatorUI.goalReport = savedSummary, savedGoal })
	coordinatorUI.summary = domainipc.PreviewView{Goals: []domainipc.PreviewGoal{
		{ID: 3, State: "Running"}, {ID: 4, State: "Ready for review"},
		{ID: 5, State: "Waiting for input"}, {ID: 6, State: "Completed"},
	}}
	coordinatorUI.goalReport = domainipc.PreviewView{Goal: &domainipc.PreviewGoal{ID: 7, State: "Running"}}
	for id, want := range map[uint64]bool{0: true, 3: true, 4: false, 5: false, 6: false, 7: true, 8: false} {
		if got := coordinatorGoalCanRun(id); got != want {
			t.Errorf("goal %d: got %t, want %t", id, got, want)
		}
	}
}
