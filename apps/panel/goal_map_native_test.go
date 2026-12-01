//go:build linux && cgo && panel

package main

import (
	"encoding/json"
	"reflect"
	"testing"

	"mothership-wm/internal/domainipc"
)

// A stream-only update advances the view revision, independently of journal
// sequence numbers. Use the recorded handoff to distinguish a replay.
func TestMapHandoffUsesGoalCause(t *testing.T) {
	goal := domainipc.PreviewGoal{ID: 5, Cause: 30, From: "Docs", To: "Ops"}
	prev := domainipc.PreviewView{Revision: 1000, Goals: []domainipc.PreviewGoal{goal}}
	if newMapHandoff(prev, goal) {
		t.Fatal("replayed a snapshot")
	}
	goal.Cause++
	if !newMapHandoff(prev, goal) {
		t.Fatal("missed a fresh handoff after streamed updates")
	}
	goal.To = goal.From
	if newMapHandoff(prev, goal) {
		t.Fatal("self route")
	}
	goal.From, goal.To, goal.FromHome = "Home", "Home", true
	if !newMapHandoff(prev, goal) || mapEndpointKey(goal.From, goal.FromHome) == mapEndpointKey(goal.To, goal.ToHome) {
		t.Fatal("a Node named Home is a separate ship")
	}
	goal.From = ""
	if newMapHandoff(prev, goal) {
		t.Fatal("unknown endpoint")
	}
}

func TestMapShipStateUsesLatestTaskAndExactInstance(t *testing.T) {
	old := domainipc.PreviewTarget{Node: "Docs", CreatedAt: 10}
	current := domainipc.PreviewTarget{Node: "Docs", CreatedAt: 20}
	ships := make(map[domainipc.PreviewTarget]mapShipStep)
	for _, tc := range []struct {
		goal, id uint64
		target   domainipc.PreviewTarget
		attempt  int
		state    string
	}{
		{1, 32, current, 2, "Working"}, {1, 32, current, 1, "Interrupted"},
		{1, 20, current, 4, "Result returned"}, {1, 22, old, 1, "Failed"},
		{2, 42, current, 1, "Needs approval"},
	} {
		collectMapShips(ships, 1, []domainipc.PreviewObjective{{ID: tc.id, Goal: tc.goal, Assignments: []domainipc.PreviewAssignment{{Target: tc.target, Attempt: tc.attempt, State: tc.state}}}})
	}
	if len(ships) != 2 || ships[current].state != "Working" || ships[old].state != "Failed" {
		t.Fatalf("ship states = %+v", ships)
	}
}

func TestGoalMapKeepsEveryPendingAttempt(t *testing.T) {
	before := goalMap
	t.Cleanup(func() { goalMap = before })
	goalMap.mode = "goals"
	goalMap.selection = 42
	goalMap.summary = domainipc.PreviewView{Goals: []domainipc.PreviewGoal{{ID: 42, Text: "Release", State: "Running"}}}
	for i, node := range []string{"Docs", "Ops", "QA", "Docs"} {
		goalMap.summary.Objectives = append(goalMap.summary.Objectives, domainipc.PreviewObjective{
			ID: uint64(i + 1), Goal: 42, Text: "Check release",
			Assignments: []domainipc.PreviewAssignment{{Target: domainipc.PreviewTarget{Node: node}, State: "Needs approval", Attempt: i + 1}},
		})
	}
	renderGoalMap()
	var choices []coordinatorTaskChoice
	for _, r := range goalMap.card.rows {
		if r.action != "map-assignment" {
			continue
		}
		var choice coordinatorTaskChoice
		if err := json.Unmarshal([]byte(r.value), &choice); err != nil {
			t.Fatal(err)
		}
		choices = append(choices, choice)
	}
	if len(choices) != 4 || goalMap.card.list != "Waiting · 4" {
		t.Fatalf("%s, %+v", goalMap.card.list, choices)
	}
	want := coordinatorTaskChoice{Goal: 42, Objective: 4, Node: "Docs", Attempt: 4}
	if !reflect.DeepEqual(choices[3], want) {
		t.Fatalf("last pending action = %+v", choices[3])
	}
}
