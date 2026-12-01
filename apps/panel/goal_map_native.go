//go:build linux && cgo && panel

package main

/*
#include "goal-map.h"
#include "coordinator-preview.h"
#include "map_hud.h"
*/
import "C"

import (
	"encoding/json"
	"fmt"
	"maps"
	"reflect"
	"slices"
	"strconv"
	"strings"

	"mothership-wm/internal/domainipc"
)

type goalMapRow struct{ label, action, value string }
type goalMapCard struct {
	title, status, list string
	attention, expanded bool
	rows                []goalMapRow
}

var goalMap struct {
	selection                        uint64
	mode, contact                    string
	haveSnapshot                     bool
	summary, page, members           domainipc.PreviewView
	cursor, memberCursor, generation uint64
	loading                          bool
	err                              string
	card                             goalMapCard
	shipGoal, shipRevision           uint64
	ships                            map[domainipc.PreviewTarget]mapShipStep
}

type mapShipStep struct {
	objective uint64
	attempt   int
	state     string
}

func collectMapShips(ships map[domainipc.PreviewTarget]mapShipStep, goal uint64, works []domainipc.PreviewObjective) {
	for _, o := range works {
		if goal == 0 || o.Goal != goal {
			continue
		}
		for _, a := range o.Assignments {
			old := ships[a.Target]
			if a.Target.Node != "" && a.State != "" && (o.ID > old.objective || o.ID == old.objective && a.Attempt >= old.attempt) {
				ships[a.Target] = mapShipStep{o.ID, a.Attempt, a.State}
			}
		}
	}
}

func setMapShips(ships map[domainipc.PreviewTarget]mapShipStep) {
	if maps.Equal(ships, goalMap.ships) {
		return
	}
	goalMap.ships = ships
	C.map_hud_work_clear()
	for target, step := range ships {
		withCoordinatorText([]string{target.Node, step.state}, func(v []*C.char) {
			C.map_hud_work_ship(v[0], C.gint64(target.CreatedAt), v[1])
		})
	}
	C.map_hud_work_finish()
}

// The summary can omit old tasks. Complete the selected goal from its own
// event-driven projection, including tasks on later pages. A changed goal
// or revision invalidates the response before it can affect any ship.
func updateMapShips(g domainipc.PreviewGoal) {
	if g.ID == goalMap.shipGoal && g.Revision == goalMap.shipRevision {
		return
	}
	ships := make(map[domainipc.PreviewTarget]mapShipStep)
	if g.ID != 0 && g.ID == goalMap.shipGoal {
		// Keep ships omitted from the compact snapshot visible while the
		// selected goal's complete membership is loading.
		maps.Copy(ships, goalMap.ships)
	}
	goalMap.shipGoal, goalMap.shipRevision = g.ID, g.Revision
	collectMapShips(ships, g.ID, goalMap.summary.Objectives)
	setMapShips(ships)
	if g.ID == 0 || active == nil {
		return
	}
	epoch := coordinatorUI.connectionEpoch
	go func() {
		complete := make(map[domainipc.PreviewTarget]mapShipStep)
		var before uint64
		for {
			page, err := coordinatorCall[domainipc.PreviewView](domainipc.CoordinatorPreviewGet, domainipc.PreviewQuery{Goal: g.ID, Before: before})
			if err != nil || page.Goal == nil || page.Goal.Revision != g.Revision {
				return
			}
			collectMapShips(complete, g.ID, page.Objectives)
			if page.NextMember == 0 {
				break
			}
			if before != 0 && page.NextMember >= before {
				return
			}
			before = page.NextMember
		}
		onGTK(func() {
			if coordinatorUI.connectionEpoch == epoch && goalMap.shipGoal == g.ID && goalMap.shipRevision == g.Revision {
				setMapShips(complete)
			}
		})
	}()
}

func goalWaiting(g domainipc.PreviewGoal) bool {
	return g.State == "Waiting for input" || g.State == "Ready for review"
}

func mapGoalPage() domainipc.PreviewView {
	if goalMap.cursor != 0 {
		return goalMap.page
	}
	return goalMap.summary
}

func selectedMapGoal() (domainipc.PreviewGoal, bool) {
	for _, g := range mapGoalPage().Goals {
		if g.ID == goalMap.selection {
			return g, true
		}
	}
	return domainipc.PreviewGoal{}, false
}
func chooseMapGoal() {
	if _, ok := selectedMapGoal(); ok {
		return
	}
	goals := mapGoalPage().Goals
	goalMap.selection = 0
	if len(goals) == 0 {
		return
	}
	goalMap.selection = goals[0].ID
	for _, g := range goals {
		if goalWaiting(g) {
			goalMap.selection = g.ID
			break
		}
	}
}
func mapLiveShip(node string) domainipc.PreviewTarget {
	target := domainipc.PreviewTarget{Node: node, CreatedAt: -1}
	if node != "" {
		withCoordinatorText([]string{node}, func(v []*C.char) { target.CreatedAt = int64(C.map_hud_node_created(v[0])) })
	}
	return target
}

func goalMapChoiceForNode(node string) (coordinatorTaskChoice, bool) {
	step, ok := goalMap.ships[mapLiveShip(node)]
	return coordinatorTaskChoice{Goal: goalMap.selection, Objective: step.objective, Node: node, Attempt: step.attempt}, ok
}

// A refreshed projection can repeat a handoff indefinitely. Animate only a new
// journal event observed on this connection, never opening Home or paging history.
func updateGoalMap(summary domainipc.PreviewView) {
	prev := goalMap.summary
	goalMap.summary = summary
	if !coordinatorUI.ready {
		goalMap.haveSnapshot, goalMap.contact = false, ""
		goalMap.page, goalMap.members = domainipc.PreviewView{}, domainipc.PreviewView{}
		goalMap.generation++
		goalMap.selection, goalMap.cursor, goalMap.memberCursor = 0, 0, 0
		goalMap.mode, goalMap.err, goalMap.loading = "", "", false
		renderGoalMap()
		return
	}
	chooseMapGoal()
	g, ok := selectedMapGoal()
	if ok && goalMap.haveSnapshot && goalMap.cursor == 0 && newMapHandoff(prev, g) {
		withCoordinatorText([]string{mapEndpointKey(g.From, g.FromHome), mapEndpointKey(g.To, g.ToHome)}, func(v []*C.char) { C.map_hud_handoff(v[0], v[1]) })
	}
	goalMap.haveSnapshot = true
	if summary.Revision != prev.Revision && goalMap.mode != "" && !goalMap.loading &&
		(goalMap.cursor != 0 || goalMap.mode == "members" && ok) {
		fetchGoalMapPage()
	}
	renderGoalMap()
}

func mapEndpointKey(name string, flagship bool) string {
	if flagship {
		return "@home"
	}
	return name
}
func mapEndpointLabel(name string, flagship bool) string {
	if !flagship && name == "Home" {
		return "Node Home"
	}
	return name
}

func newMapHandoff(prev domainipc.PreviewView, g domainipc.PreviewGoal) bool {
	if g.Cause == 0 || g.From == "" || g.To == "" || g.From == g.To && g.FromHome == g.ToHome {
		return false
	}
	var newest uint64
	for _, old := range prev.Goals {
		if old.ID == g.ID {
			return g.Cause > old.Cause
		}
		if old.ID > newest {
			newest = old.ID
		}
	}
	return g.ID > newest
}

// A ship selected on the full Map keeps its normal Node Detail. Its own
// actionable tasks also become available in the goal board.
//
//export panelGoalMapContact
func panelGoalMapContact(name *C.char) {
	node := C.GoString(name)
	if node == "" {
		if goalMap.contact != "" {
			goalMap.contact, goalMap.mode = "", ""
			fetchGoalMapPage()
			renderGoalMap()
		}
		return
	}
	if goalMap.contact == node && goalMap.mode == "members" {
		return
	}
	if _, ok := goalMapChoiceForNode(node); !ok {
		found := false
		target := mapLiveShip(node)
		for _, o := range goalMap.summary.Objectives {
			for _, a := range o.Assignments {
				if a.Target != target {
					continue
				}
				if o.Goal == 0 && (a.State == "Needs approval" || a.State == "Failed" || a.State == "Interrupted") ||
					o.Goal != 0 && slices.ContainsFunc(goalMap.summary.Goals, func(g domainipc.PreviewGoal) bool { return g.ID == o.Goal }) {
					goalMap.selection, goalMap.cursor = o.Goal, 0
					found = true
					break
				}
			}
			if found {
				break
			}
		}
		if !found {
			return
		}
	}
	goalMap.contact, goalMap.mode, goalMap.memberCursor = node, "members", 0
	fetchGoalMapPage()
	renderGoalMap()
}

func mapAssignmentRow(work domainipc.PreviewObjective, a domainipc.PreviewAssignment) goalMapRow {
	ref := coordinatorTaskChoice{Goal: work.Goal, Objective: work.ID, Node: a.Target.Node, Attempt: a.Attempt}
	key, _ := json.Marshal(ref)
	return goalMapRow{a.Target.Node + " · " + a.State + " · " + work.Text, "map-assignment", string(key)}
}

func renderGoalMap() {
	page := mapGoalPage()
	card := goalMapCard{list: "Goals", expanded: goalMap.mode != ""}
	goal, hasGoal := selectedMapGoal()
	updateMapShips(goal)
	contact := mapLiveShip(goalMap.contact)
	if hasGoal {
		card.title, card.status, card.attention = goal.Text, goal.State, goalWaiting(goal)
		if goal.From != "" && goal.To != "" && (goal.From != goal.To || goal.FromHome != goal.ToHome) {
			card.status += " · " + mapEndpointLabel(goal.From, goal.FromHome) + " → " + mapEndpointLabel(goal.To, goal.ToHome)
		}
		if goal.State == "Running" {
			for _, o := range goalMap.summary.Objectives {
				if o.Goal != goal.ID {
					continue
				}
				for _, a := range o.Assignments {
					// Show the actual ship and step even when its task repeats
					// the operator's goal word for word.
					if a.State != "" {
						step := a.State
						if a.Target.Node != goal.To || goal.ToHome {
							step = a.Target.Node + " · " + step
						}
						task, _, _ := strings.Cut(strings.TrimSpace(o.Text), "\n")
						if task != "" && task != strings.TrimSpace(goal.Text) && !(strings.HasSuffix(task, "…") && strings.HasPrefix(goal.Text, strings.TrimSuffix(task, "…"))) {
							step += " · " + task
						}
						card.status += " · " + step
						break
					}
				}
				break
			}
		} else if goal.Evidence != "" {
			card.status += " · " + goal.Evidence
		}
	}
	var pending []goalMapRow
	var shipPending []goalMapRow
	if req := goalMap.summary.Pending; req != nil {
		pending = append(pending, goalMapRow{"Home · Permission requested · " + req.Summary, "map-home-request", strconv.FormatUint(req.ID, 10)})
	}
	for _, o := range goalMap.summary.Objectives {
		for _, a := range o.Assignments {
			if a.State == "Needs approval" || a.State == "Interrupted" || a.State == "Failed" {
				row := mapAssignmentRow(o, a)
				pending = append(pending, row)
				if goalMap.contact == "" || contact == a.Target {
					shipPending = append(shipPending, row)
				}
				if hasGoal && goal.ID == o.Goal {
					card.attention = true
				}
			}
		}
	}
	if !hasGoal && (goalMap.cursor != 0 || page.NextGoal != 0) {
		card.title, card.status = "Goals", "Earlier goals"
	}
	if !hasGoal && len(pending) > 0 {
		card.title, card.status, card.attention = "Needs attention", fmt.Sprintf("%d requests", len(pending)), true
	}
	if hasGoal || len(pending) > 0 {
		waiting := len(pending)
		for _, g := range page.Goals {
			if goalWaiting(g) {
				waiting++
			}
		}
		if waiting > 0 {
			card.list = fmt.Sprintf("Waiting · %d", waiting)
			if page.NextGoal != 0 {
				card.list += "+"
			}
		}
	}
	switch goalMap.mode {
	case "goals":
		card.rows = append(card.rows, pending...)
		for _, g := range page.Goals {
			card.rows = append(card.rows, goalMapRow{g.State + " · " + g.Text, "map-select", strconv.FormatUint(g.ID, 10)})
		}
		if page.NextGoal != 0 {
			card.rows = append(card.rows, goalMapRow{"Older goals", "map-older", ""})
		}
		if goalMap.cursor != 0 {
			card.rows = append(card.rows, goalMapRow{"Latest goals", "map-latest", ""})
		}
	case "members":
		if hasGoal {
			card.rows = append(card.rows, goalMapRow{"Open goal in Comms", "map-report", strconv.FormatUint(goal.ID, 10)})
			works := goalMap.members.Objectives
			if goalMap.members.Goal == nil || goalMap.members.Goal.ID != goal.ID {
				works = goalMap.summary.Objectives
			}
			for _, work := range works {
				if work.Goal != goal.ID {
					continue
				}
				for _, a := range work.Assignments {
					if goalMap.contact == "" || contact == a.Target {
						card.rows = append(card.rows, mapAssignmentRow(work, a))
					}
				}
			}
			if goalMap.members.NextMember != 0 {
				card.rows = append(card.rows, goalMapRow{"Earlier tasks", "map-earlier-members", ""})
			}
			if goalMap.memberCursor != 0 {
				card.rows = append(card.rows, goalMapRow{"Latest tasks", "map-latest-members", ""})
			}
		} else {
			if goalMap.contact != "" {
				card.rows = append(card.rows, shipPending...)
			} else {
				card.rows = append(card.rows, pending...)
			}
		}
	}
	if goalMap.err != "" && card.expanded {
		card.rows = append(card.rows, goalMapRow{"Retry · " + goalMap.err, "map-retry", ""})
	}
	if reflect.DeepEqual(goalMap.card, card) {
		return
	}
	goalMap.card = card
	withCoordinatorText([]string{card.title, card.status, card.list}, func(v []*C.char) {
		C.goal_map_begin(v[0], v[1], v[2], cBool(card.attention), cBool(card.expanded))
	})
	for _, row := range card.rows {
		withCoordinatorText([]string{row.label, row.action, row.value}, func(v []*C.char) { C.goal_map_row(v[0], v[1], v[2]) })
	}
	C.goal_map_finish()
}

// Query the current goal independently of the compact summary. The request
// generation prevents a late result from replacing a newer selection.
func fetchGoalMapPage() {
	goalMap.generation++
	gen, rev := goalMap.generation, goalMap.summary.Revision
	mode, cursor, memberCursor, id := goalMap.mode, goalMap.cursor, goalMap.memberCursor, goalMap.selection
	if mode == "" {
		goalMap.loading = false
		return
	}
	goalMap.loading = true
	goalMap.err = ""
	go func() {
		var page, work domainipc.PreviewView
		var err error
		if cursor != 0 {
			page, err = coordinatorCall[domainipc.PreviewView](domainipc.CoordinatorPreviewGet, domainipc.PreviewQuery{GoalsOnly: true, Before: cursor})
		}
		if err == nil && mode == "members" && id != 0 {
			work, err = coordinatorCall[domainipc.PreviewView](domainipc.CoordinatorPreviewGet, domainipc.PreviewQuery{Goal: id, Before: memberCursor})
		}
		onGTK(func() {
			if gen != goalMap.generation {
				return
			}
			goalMap.loading = false
			if err != nil {
				goalMap.err = err.Error()
			} else {
				if cursor != 0 {
					goalMap.page = page
					chooseMapGoal()
				}
				if mode == "members" {
					goalMap.members = work
				}
			}
			renderGoalMap()
			if rev != goalMap.summary.Revision && err == nil {
				fetchGoalMapPage()
			}
		})
	}()
}

func handleGoalMapAction(op, arg string) bool {
	if !strings.HasPrefix(op, "map-") {
		return false
	}
	switch op {
	case "map-goals", "map-members":
		goalMap.contact = ""
		mode := strings.TrimPrefix(op, "map-")
		if goalMap.mode == mode {
			mode = ""
		}
		goalMap.mode = mode
		goalMap.memberCursor = 0
	case "map-collapse":
		goalMap.mode = ""
	case "map-select":
		id, err := strconv.ParseUint(arg, 10, 64)
		if err != nil || !slices.ContainsFunc(mapGoalPage().Goals, func(g domainipc.PreviewGoal) bool { return g.ID == id }) {
			return true
		}
		goalMap.selection, goalMap.mode, goalMap.memberCursor, goalMap.contact = id, "members", 0, ""
		goalMap.members = domainipc.PreviewView{}
	case "map-older":
		if goalMap.cursor == 0 {
			goalMap.page = goalMap.summary
		}
		if next := mapGoalPage().NextGoal; next != 0 {
			goalMap.cursor = next
		}
	case "map-latest":
		goalMap.cursor = 0
		chooseMapGoal()
	case "map-earlier-members":
		if next := goalMap.members.NextMember; next != 0 {
			goalMap.memberCursor = next
		}
	case "map-latest-members":
		goalMap.memberCursor = 0
	case "map-retry":
	case "map-report":
		id, err := strconv.ParseUint(arg, 10, 64)
		if err == nil && goalMap.selection == id {
			goalMap.mode = ""
			fetchGoalMapPage()
			renderGoalMap()
			showCoordinatorGoal(id)
		}
		return true
	case "map-home-request":
		id, err := strconv.ParseUint(arg, 10, 64)
		if p := goalMap.summary.Pending; err == nil && p != nil && id == p.ID {
			goalMap.mode = ""
			fetchGoalMapPage()
			renderGoalMap()
			if C.panel_coordinator_present() != 0 && coordinatorUI.node == "" {
				coordinatorUI.mode = "conversation"
				coordinatorUI.before = 0
				coordinatorUI.generation++
				renderCoordinator()
				refreshCoordinator()
			}
		}
		return true
	case "map-assignment":
		var ref coordinatorTaskChoice
		if json.Unmarshal([]byte(arg), &ref) == nil && ref.Objective != 0 && ref.Node != "" {
			if ref.Goal != 0 {
				if slices.ContainsFunc(goalMap.summary.Goals, func(g domainipc.PreviewGoal) bool { return g.ID == ref.Goal }) {
					goalMap.cursor = 0
				}
				goalMap.selection = ref.Goal
			}
			goalMap.mode = ""
			fetchGoalMapPage()
			renderGoalMap()
			showCoordinatorAssignment(ref.Goal, ref.Objective, ref.Node, ref.Attempt)
		}
		return true
	default:
		return false
	}
	fetchGoalMapPage()
	renderGoalMap()
	return true
}
