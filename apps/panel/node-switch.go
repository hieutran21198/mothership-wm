package main

import (
	"cmp"
	"slices"

	"mothership-wm/internal/domainipc"
)

type switchNodeRow struct {
	name, description string
	windows           int
	cryo              bool // in Cryosleep
}

// switcherCryo is NODE_SWITCHER_CRYO in node-switcher.h: ORed into a
// window count, it marks a sleeping Node.
const switcherCryo = 1 << 16

type nodeSwitchView struct {
	rows              []switchNodeRow
	current, selected int
}

type nodeSwitch struct {
	session string
	recent  []string // An empty name identifies the reserved Default Node.

	held           bool
	origin         domainipc.Selection
	includeDefault bool
	order          []string
	current        int
	selected       int
}

func selectedSwitchNode(s domainipc.Selection) (string, bool) {
	if s.State != "acknowledged" {
		return "", false
	}
	return s.Domain, s.Domain != "" || s.View == "home_node"
}

func (n *nodeSwitch) reconcile(s domainipc.Snapshot, usable, pending bool) bool {
	sessionChanged := n.session != s.Session
	if sessionChanged {
		n.session = s.Session
		n.recent = nil
	}
	if usable {
		n.recent = slices.DeleteFunc(n.recent, func(name string) bool {
			return name != "" && !slices.Contains(s.Domains, name)
		})
		name, selected := selectedSwitchNode(s.Selection)
		if selected && (name == "" || slices.Contains(s.Domains, name)) &&
			(len(n.recent) == 0 || n.recent[0] != name) {
			n.recent = slices.DeleteFunc(n.recent, func(old string) bool { return old == name })
			n.recent = append([]string{name}, n.recent...)
		}
	}
	if n.order == nil {
		return false
	}
	if !usable || pending || sessionChanged || n.origin != s.Selection {
		n.order = nil
		return true
	}
	for _, name := range n.order {
		if name != "" && !slices.Contains(s.Domains, name) {
			n.order = nil
			return true
		}
	}
	return false
}

func (n *nodeSwitch) step(s domainipc.Snapshot, direction int, allowed, includeDefault bool) *nodeSwitchView {
	if !n.held {
		n.held = true
		if !allowed {
			return nil
		}
		n.origin, n.includeDefault = s.Selection, includeDefault
		n.order = make([]string, 0, len(s.Domains)+1)
		for _, name := range n.recent {
			if name != "" || includeDefault {
				n.order = append(n.order, name)
			}
		}
		unseen := slices.Clone(s.Domains)
		if includeDefault {
			unseen = append(unseen, "")
		}
		slices.SortFunc(unseen, func(a, b string) int {
			return cmp.Compare(switchNodeName(a), switchNodeName(b))
		})
		for _, name := range unseen {
			if !slices.Contains(n.order, name) {
				n.order = append(n.order, name)
			}
		}
		n.current = -1
		if name, ok := selectedSwitchNode(s.Selection); ok {
			n.current = slices.Index(n.order, name)
		}
		if len(n.order) == 0 || (len(n.order) == 1 && n.current == 0) {
			n.order = nil
			return nil
		}
		n.selected = n.current
		if n.current < 0 && direction < 0 {
			n.selected = 0
		}
	}
	if !allowed || includeDefault != n.includeDefault {
		n.order = nil
	}
	if len(n.order) == 0 {
		return nil
	}
	n.selected = (n.selected + direction + len(n.order)) % len(n.order)
	descriptions := make(map[string]string, len(s.NodeProfiles))
	asleep := make(map[string]bool)
	for _, profile := range s.NodeProfiles {
		descriptions[profile.Domain] = profile.Description
		asleep[profile.Domain] = profile.Cryo != 0
	}
	counts := make(map[string]int)
	for _, window := range s.Windows {
		if window.Mapped {
			counts[window.Domain]++
		}
	}
	rows := make([]switchNodeRow, len(n.order))
	for i, name := range n.order {
		row := switchNodeRow{name: switchNodeName(name), description: descriptions[name], windows: counts[name], cryo: asleep[name]}
		if name == "" {
			row.description = "Unassigned windows"
		}
		rows[i] = row
	}
	return &nodeSwitchView{rows: rows, current: n.current, selected: n.selected}
}

func switchNodeName(name string) string {
	if name == "" {
		return "Default Node"
	}
	return name
}

func (n *nodeSwitch) finish(commit, includeDefault bool) (string, bool) {
	defer func() {
		n.held, n.order = false, nil
	}()
	if !commit || len(n.order) == 0 || n.selected == n.current || n.includeDefault != includeDefault {
		return "", false
	}
	return n.order[n.selected], true
}

func (c *controller) stepNodeSwitch(direction int, allowed, includeDefault bool) {
	if direction != -1 && direction != 1 {
		return
	}
	c.mu.Lock()
	defer c.mu.Unlock()
	allowed = allowed && c.online && c.state.WMReady && !c.pending && c.state.Selection.State == "acknowledged"
	c.showSwitch(c.nodeSwitch.step(c.state, direction, allowed, includeDefault))
}

func (c *controller) finishNodeSwitch(commit, includeDefault bool) {
	c.mu.Lock()
	defer c.mu.Unlock()
	name, selected := c.nodeSwitch.finish(commit && c.online && c.state.WMReady && !c.pending, includeDefault)
	c.showSwitch(nil)
	if !selected {
		return
	}
	method, body := nodeSelectionRequest(name, 0)
	c.startCommand(method, body, 0, nil)
}

// viewRef names an acknowledged view: Home, a named Node, or the Default
// Node when home is false and node is empty.
type viewRef struct {
	home bool
	node string
}

// viewTrail remembers the acknowledged view before the current one, so
// `back` returns to it. Home is a view like any Node.
type viewTrail struct {
	session              string
	current, previous    viewRef
	known, knownPrevious bool
}

func (t *viewTrail) observe(s domainipc.Snapshot) {
	if t.session != s.Session {
		*t = viewTrail{session: s.Session}
	}
	sel := s.Selection
	if sel.State != "acknowledged" {
		return
	}
	now := viewRef{home: sel.View == "home", node: sel.Domain}
	if !now.home && now.node == "" && sel.View != "home_node" {
		return
	}
	if t.known && now != t.current {
		t.previous, t.knownPrevious = t.current, true
	}
	t.current, t.known = now, true
}

// rename keeps the trail pointing at a Node that changed its name.
func (t *viewTrail) rename(from, to string) {
	if t.previous.node == from && !t.previous.home {
		t.previous.node = to
	}
	if t.current.node == from && !t.current.home {
		t.current.node = to
	}
}

// back reports the previous view while it still exists.
func (t *viewTrail) back(domains []string) (viewRef, bool) {
	if !t.knownPrevious || (t.previous.node != "" && !slices.Contains(domains, t.previous.node)) {
		return viewRef{}, false
	}
	return t.previous, true
}
