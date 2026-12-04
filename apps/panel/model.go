package main

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"net"
	"slices"
	"sort"
	"strings"
	"sync"
	"time"

	"mothership-wm/internal/domainipc"
)

type controller struct {
	ctx                                       context.Context
	path                                      string
	show                                      func(view)
	showSwitch                                func(*nodeSwitchView)
	windowCatalogChanged                      func()
	membershipChanged                         func()
	agentsChanged                             func(before, after domainipc.Snapshot, e domainipc.Event)
	coordinatorChanged                        func(available bool)
	nodeSwitch                                nodeSwitch
	trail                                     viewTrail
	mu                                        sync.Mutex
	state                                     domainipc.Snapshot
	agentGeneration                           uint64
	launches                                  pendingLaunches
	online                                    bool
	pending                                   bool
	message                                   string
	next                                      uint64
	connectFailed, preparedRelay, focusTicket uint64
}

type view struct {
	title, message, node, mode, session string
	domains, emptyDomains               []string
	windows                             []windowRow
	profiles                            []profileRow
	mappedWindows                       []mappedWindow
	enabled, home, ready, defaultNode   bool
	connectFailed, preparedRelay        uint64
	// Loadout offer for the current named Node; zero when it has none.
	loadoutMissing, loadoutTotal int
	loadoutRunning               bool
}

// loadoutOffer is set by the native shell; tests leave it nil.
var loadoutOffer func(domainipc.Snapshot, string) (int, int, bool)

// missionSelectionChanged lets the native shell refresh today's Mission Log
// totals when the acknowledged view changes; tests leave it nil.
var missionSelectionChanged func(domainipc.Selection)

// musterObserve lets the native shell follow Node layouts and the first
// Home of a session for the muster roll; tests leave it nil.
var musterObserve func(domainipc.Snapshot)

// rerender refreshes the view from outside a state update.
func (c *controller) rerender() {
	c.mu.Lock()
	defer c.mu.Unlock()
	c.render()
}

type windowRow struct{ key, label string }
type mappedWindow struct {
	id          uint64
	node, appID string
}

type profileRow struct {
	domainipc.NodeProfile
	empty bool
	apps  []string
}

func profileRows(s domainipc.Snapshot) []profileRow {
	metadata := make(map[string]domainipc.NodeProfile, len(s.NodeProfiles))
	for _, n := range s.NodeProfiles {
		metadata[n.Domain] = n
	}
	occupied := make(map[string]bool)
	apps := make(map[string]map[string]bool)
	inboxCount := 0
	if s.WMReady {
		for _, w := range s.Windows {
			if w.Domain == "" {
				if !w.Mapped {
					continue
				}
				inboxCount++
			}
			occupied[w.Domain] = true
			if !w.Mapped || w.AppID == "" {
				continue
			}
			id := strings.TrimSuffix(w.AppID, ".desktop")
			if id == "" {
				continue
			}
			if apps[w.Domain] == nil {
				apps[w.Domain] = make(map[string]bool)
			}
			apps[w.Domain][id] = true
		}
	}
	rows := make([]profileRow, 0, len(s.Domains)+1)
	for _, name := range slices.Concat(s.Domains, []string{""}) {
		row := profileRow{NodeProfile: metadata[name], empty: s.WMReady && !occupied[name]}
		row.Domain = name
		if name == "" {
			row.Description = "Default Node"
			switch {
			case inboxCount == 1:
				row.Description += " · 1 window"
			case inboxCount > 1:
				row.Description += fmt.Sprintf(" · %d windows", inboxCount)
			}
		}
		for id := range apps[name] {
			row.apps = append(row.apps, id)
		}
		sort.Strings(row.apps)
		rows = append(rows, row)
	}
	return rows
}

func (c *controller) render() {
	s := c.state
	if c.nodeSwitch.reconcile(s, c.online && s.WMReady, c.pending) && c.showSwitch != nil {
		c.showSwitch(nil)
	}
	if c.online && s.WMReady {
		c.trail.observe(s)
	}
	title := "View unavailable"
	if c.online && s.WMReady {
		switch {
		case s.Selection.State == "acknowledged" && s.Selection.View == "home":
			title = "Home"
		case s.Selection.State == "acknowledged" && s.Selection.View == "home_node":
			title = "Default Node"
		case s.Selection.State == "acknowledged" && s.Selection.Domain != "":
			title = "Node: " + s.Selection.Domain
		case s.Selection.State == "not_selected":
			title = "No view selected"
		case s.Selection.State == "unknown":
			title = "View outcome unknown"
		}
	}
	v := view{title: title, message: c.message, ready: c.online && s.WMReady, connectFailed: c.connectFailed, preparedRelay: c.preparedRelay, enabled: c.online && s.WMReady && !c.pending}
	if c.online && s.Selection.State == "acknowledged" {
		v.node, v.mode = s.Selection.Domain, s.Selection.Mode
	}
	v.home = c.online && s.WMReady && s.Selection.State == "acknowledged" && s.Selection.View == "home"
	if missionSelectionChanged != nil && c.online && s.WMReady {
		missionSelectionChanged(s.Selection)
	}
	if musterObserve != nil && c.online && s.WMReady {
		musterObserve(s)
	}
	if loadoutOffer != nil && c.online && s.WMReady && v.node != "" {
		v.loadoutMissing, v.loadoutTotal, v.loadoutRunning = loadoutOffer(s, v.node)
	}
	v.defaultNode = c.online && s.WMReady && s.Selection.State == "acknowledged" && s.Selection.View == "home_node"
	if c.online {
		v.session = s.Session
		v.domains = append([]string(nil), s.Domains...)
		v.profiles = profileRows(s)
		for _, row := range v.profiles {
			if row.Domain != "" && row.empty {
				v.emptyDomains = append(v.emptyDomains, row.Domain)
			}
		}
		for _, w := range s.Windows {
			if v.ready && w.Mapped {
				v.mappedWindows = append(v.mappedWindows, mappedWindow{id: w.ID, node: w.Domain, appID: w.AppID})
			}
			target := w.Domain
			if target == "" {
				target = "Home / Inbox"
			}
			label := fmt.Sprintf("Window %d  ·  %s", w.ID, target)
			if !w.Mapped {
				label += " (unmapped)"
			}
			v.windows = append(v.windows, windowRow{fmt.Sprintf("%s:%d", s.Session, w.ID), label})
		}
	}
	c.show(v)
}

// agentView copies the agents and their open requests under c.mu.
func (c *controller) agentView() domainipc.Snapshot {
	if !c.online {
		return domainipc.Snapshot{}
	}
	return domainipc.Snapshot{Agents: slices.Clone(c.state.Agents), Requests: slices.Clone(c.state.Requests)}
}

// notifyAgents runs agentsChanged outside c.mu. An empty event means the
// whole view was replaced, which tells the human nothing new.
func (c *controller) notifyAgents(before, after domainipc.Snapshot, e domainipc.Event) {
	if c.agentsChanged != nil {
		c.agentsChanged(before, after, e)
	}
}

// notifyMembership runs membershipChanged after any change that can alter
// which Node a window belongs to, including a new snapshot and going offline.
func (c *controller) notifyMembership() {
	if c.membershipChanged != nil {
		c.membershipChanged()
	}
}

func (c *controller) run() {
	for c.ctx.Err() == nil {
		err := c.subscribe()
		if c.ctx.Err() != nil {
			return
		}
		c.mu.Lock()
		c.online = false
		c.message = "Disconnected; reconnecting"
		if err != nil {
			c.message += ": " + err.Error()
		}
		c.render()
		c.mu.Unlock()
		c.notifyMembership()
		c.notifyAgents(domainipc.Snapshot{}, domainipc.Snapshot{}, domainipc.Event{})
		if c.coordinatorChanged != nil {
			c.coordinatorChanged(false)
		}
		select {
		case <-time.After(time.Second):
		case <-c.ctx.Done():
		}
	}
}

func connection(ctx context.Context, path, method string, id uint64, body any) (*net.UnixConn, domainipc.Response, func(), error) {
	var reply domainipc.Response
	socket, err := domainipc.Dial(ctx, path)
	if err != nil {
		return nil, reply, func() {}, err
	}
	stop := context.AfterFunc(ctx, func() { _ = socket.Close() })
	cleanup := func() { stop(); _ = socket.Close() }
	_ = socket.SetReadDeadline(time.Now().Add(2 * domainipc.Timeout))
	data, err := json.Marshal(body)
	if err == nil {
		err = domainipc.WriteJSON(socket, domainipc.Request{ID: id, Method: method, Body: data})
	}
	if err == nil {
		var packet string
		packet, err = domainipc.Read(socket)
		if err == nil {
			reply, err = domainipc.Decode[domainipc.Response]([]byte(packet))
		}
	}
	if err == nil && reply.ID != id {
		err = errors.New("desktopd response ID did not match")
	}
	if err == nil && reply.Error != nil {
		err = errors.New(reply.Error.Message)
	}
	if err != nil {
		cleanup()
		return nil, reply, func() {}, err
	}
	return socket, reply, cleanup, nil
}

func (c *controller) subscribe() error {
	conn, reply, closeConn, err := connection(c.ctx, c.path, domainipc.SubscribeMethod, 1, domainipc.Empty{})
	if err != nil {
		return err
	}
	defer closeConn()
	s, err := domainipc.Decode[domainipc.Snapshot](reply.Body)
	if err != nil {
		return err
	}
	_ = conn.SetReadDeadline(time.Time{})
	c.mu.Lock()
	c.state, c.online, c.message = s, true, "Connected"
	c.agentGeneration++
	c.render()
	agents := c.agentView()
	c.mu.Unlock()
	c.notifyMembership()
	c.notifyAgents(domainipc.Snapshot{}, agents, domainipc.Event{})
	if c.coordinatorChanged != nil {
		c.coordinatorChanged(s.CoordinatorRevision != nil)
	}
	for {
		packet, err := domainipc.Read(conn)
		if err != nil {
			return err
		}
		e, err := domainipc.Decode[domainipc.Event]([]byte(packet))
		if err != nil {
			return err
		}
		c.mu.Lock()
		windowCount := len(c.state.Windows)
		agentEvent := e.Event == domainipc.AgentUpdatedEvent || e.Event == domainipc.AgentRemovedEvent || e.Event == domainipc.RequestUpdatedEvent
		coordinatorEvent := e.Event == domainipc.CoordinatorPreviewEvent
		var agentsBefore, agentsAfter domainipc.Snapshot
		if agentEvent {
			agentsBefore = c.agentView()
		}
		err = reduce(&c.state, e)
		s := c.state
		if agentEvent && err == nil {
			agentsAfter = c.agentView()
		}
		if err == nil {
			if e.Event == domainipc.DomainRenamedEvent {
				v, _ := domainipc.Decode[domainipc.RenameBody](e.Body)
				if i := slices.Index(c.nodeSwitch.recent, v.Domain); i >= 0 {
					c.nodeSwitch.recent[i] = v.Name
				}
				c.trail.rename(v.Domain, v.Name)
			}
			// The rendered view holds no agent fields; their surfaces
			// update through notifyAgents without redrawing the shell.
			if !agentEvent && !coordinatorEvent {
				c.render()
			}
		}
		c.mu.Unlock()
		if err != nil {
			return err
		}
		if agentEvent {
			c.notifyAgents(agentsBefore, agentsAfter, e)
			continue
		}
		if coordinatorEvent || e.Event == "domain.created" || e.Event == domainipc.DomainRenamedEvent || e.Event == domainipc.DomainDeletedEvent {
			if c.coordinatorChanged != nil {
				c.coordinatorChanged(s.CoordinatorRevision != nil)
			}
		}
		if coordinatorEvent {
			continue
		}
		if c.windowCatalogChanged != nil && (e.Event == "window.updated" || e.Event == "window.closed" || e.Event == domainipc.DomainRenamedEvent) {
			c.windowCatalogChanged()
		}
		switch e.Event {
		case "window.updated", "window.closed", "wm.changed", domainipc.DomainRenamedEvent, domainipc.DomainDeletedEvent:
			c.notifyMembership()
		}
		if len(s.Windows) <= windowCount || e.Event != "window.updated" || !s.WMReady || s.Selection.State != "acknowledged" {
			continue
		}
		// Only catalog insertion describes a new independent toplevel. Later
		// maps of the same ID and subscription snapshots keep their placement.
		w, _ := domainipc.Decode[domainipc.Window](e.Body) // validated by reduce
		if w.Domain != "" || w.LaunchToken != "" {
			continue
		}
		node := spawnedWindowNode(s, w.PID, procAudioParent)
		if node == "" || c.launches.hasOtherDestination(s.Session, w.ID, w.PID, node) {
			continue
		}
		placement := domainipc.AssignBody{Session: s.Session, WindowID: w.ID, Domain: node, IfUnassigned: true}
		_, _, closeRequest, err := connection(c.ctx, c.path, domainipc.AssignMethod, 1, placement)
		closeRequest()
		if err != nil {
			c.report(err.Error())
		}
	}
}

func (c *controller) report(message string) {
	c.mu.Lock()
	defer c.mu.Unlock()
	if c.online {
		c.message = message
		c.render()
	}
}

func (c *controller) connect(name string, relay uint64, finish func(error)) {
	method, body := nodeSelectionRequest(name, relay)
	c.submitCommand(method, body, relay, finish)
}

func nodeSelectionRequest(name string, relay uint64) (string, any) {
	if name == "" {
		return domainipc.DefaultNodeMethod, domainipc.Empty{}
	}
	body := domainipc.DomainBody{Domain: name}
	if relay != 0 {
		return domainipc.PrepareFocusMethod, body
	}
	return domainipc.FocusMethod, body
}

func (c *controller) reveal(relay uint64) {
	c.mu.Lock()
	if relay == 0 || c.preparedRelay != relay || c.focusTicket == 0 {
		c.connectFailed = relay
		c.render()
		c.mu.Unlock()
		return
	}
	ticket := c.focusTicket
	c.focusTicket = 0
	c.mu.Unlock()
	c.submitCommand(domainipc.RevealFocusMethod, domainipc.FocusTicket{Ticket: ticket}, relay, nil)
}

func (c *controller) submitCommand(method string, body any, relay uint64, finish func(error)) {
	c.mu.Lock()
	started := c.startCommand(method, body, relay, finish)
	c.mu.Unlock()
	if !started && finish != nil {
		finish(errors.New("Desktop is busy or unavailable. Try again."))
	}
}

// startCommand runs with c.mu held.
func (c *controller) startCommand(method string, body any, relay uint64, finish func(error)) bool {
	if !c.online || !c.state.WMReady || c.pending {
		if relay != 0 {
			c.connectFailed = relay
			c.render()
		}
		return false
	}
	c.pending = true
	c.next++
	id := c.next
	c.message = "Applying…"
	c.render()

	go func() {
		var ticket uint64
		_, reply, done, err := connection(c.ctx, c.path, method, id, body)
		done()
		if err == nil && method == domainipc.PrepareFocusMethod {
			x, decodeErr := domainipc.Decode[domainipc.FocusTicket](reply.Body)
			if decodeErr != nil || x.Ticket == 0 {
				err = errors.New("desktopd sent no prepared workspace")
			} else {
				ticket = x.Ticket
			}
		}
		c.mu.Lock()
		defer c.mu.Unlock()
		c.pending = false
		if ticket != 0 {
			c.preparedRelay, c.focusTicket = relay, ticket
		}
		if err != nil && relay != 0 {
			c.connectFailed = relay
		}
		if c.online {
			c.message = "Applied"
			if err != nil {
				c.message = err.Error()
			}
		}
		// Command replies cannot change or override selection. Only the
		// snapshot/event stream is authoritative, including newer events.
		c.render()
		if finish != nil {
			finish(err)
		}
	}()
	return true
}

// reduce folds one event into the Panel's view with the shared reducer.
func reduce(s *domainipc.Snapshot, e domainipc.Event) error { return s.Apply(e) }
