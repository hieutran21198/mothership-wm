//go:build linux && cgo && panel

package main

/*
#include "native.h"
*/
import "C"

import (
	"strconv"
	"time"

	"mothership-wm/internal/domainipc"
)

func notificationAgentView(c *controller) (domainipc.Snapshot, uint64) {
	if c == nil {
		return domainipc.Snapshot{}, 0
	}
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.agentView(), c.agentGeneration
}

func syncNotificationApprovals(e domainipc.Event) {
	s, generation := notificationAgentView(active)
	var updated domainipc.AgentRequest
	if e.Event == domainipc.RequestUpdatedEvent {
		updated, _ = domainipc.Decode[domainipc.AgentRequest](e.Body)
	}
	for _, notice := range panelNotices.entries {
		a := notice.approval
		if !a.pending() || a.available(s, generation) {
			continue
		}
		if a.generation == generation && sameApproval(a.request, updated) {
			switch updated.State {
			case domainipc.RequestApproved:
				if !a.applying {
					a.status = "Approved"
				}
				continue
			case domainipc.RequestDenied:
				a.status = "Rejected"
			case domainipc.RequestExpired:
				a.status = "Request expired"
			default:
				a.status = "Request ended"
			}
		} else {
			a.status = "Request ended"
		}
		a.applying = false
	}
	for _, request := range s.Requests {
		if request.Kind != domainipc.RequestApproval || request.State != domainipc.RequestOpen {
			continue
		}
		found := false
		for _, notice := range panelNotices.entries {
			if a := notice.approval; a != nil && a.generation == generation && sameApproval(a.request, request) {
				found = true
				break
			}
		}
		agent, known := findAgent(s, request.Agent)
		if found || !known {
			continue
		}
		view := approvalNotice(agent, request)
		n := notification{Source: view.source, App: view.app, Title: view.title, Body: view.body,
			Received: time.Unix(request.Created, 0),
			approval: &notificationApproval{request: request, generation: generation, status: "Approval needed"}}
		if updated.State == domainipc.RequestOpen && sameApproval(request, updated) {
			deliverNotification(n, notificationSnapshot(), true)
		} else {
			panelNotices.prepend(n) // Session refresh restores controls without a toast.
		}
	}
	renderNotificationLog()
}

//export panelNotificationApproval
func panelNotificationApproval(id C.guint, toast C.gboolean) {
	n, _ := panelNotices.entry(uint32(id))
	a := n.approval
	if a == nil {
		C.notice_approval_details(id, toast, nil, nil, nil, 0, 0)
		return
	}
	label := a.status
	if a.applying {
		label = "Applying…"
	}
	s, generation := notificationAgentView(active)
	actionable := a.pending() && !a.applying && a.available(s, generation)
	cNoticeStrings([]string{a.request.Command, label, "Request #" + strconv.FormatUint(a.request.ID, 10)}, func(v []*C.char) {
		C.notice_approval_details(id, toast, v[0], v[1], v[2], C.gboolean(cBool(actionable)), C.gboolean(cBool(a.pending())))
	})
}

//export panelPendingApprovalNotice
func panelPendingApprovalNotice() C.guint {
	s, generation := notificationAgentView(active)
	for _, n := range panelNotices.entries {
		if n.approval.pending() && n.approval.available(s, generation) {
			return C.guint(n.id)
		}
	}
	return 0
}

//export panelResolveNotificationApproval
func panelResolveNotificationApproval(id C.guint, approve C.gboolean) {
	n, _ := panelNotices.entry(uint32(id))
	a := n.approval
	s, generation := notificationAgentView(active)
	if !a.pending() || a.applying || !a.available(s, generation) {
		renderNotificationLog()
		return
	}
	decision, status := domainipc.DecisionDeny, "Rejected"
	if approve != 0 {
		decision, status = domainipc.DecisionApprove, "Approved"
	}
	a.applying = true
	renderNotificationLog()
	agentCall(domainipc.AgentsResolveMethod, domainipc.AgentsResolveBody{
		Agent: a.request.Agent, Request: a.request.ID, Decision: decision,
	}, func(err error) {
		onGTK(func() {
			a.applying = false
			if err != nil {
				a.status = err.Error()
			} else {
				a.status = status
			}
			renderNotificationLog()
		})
	})
}
