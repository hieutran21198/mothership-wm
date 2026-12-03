package main

import (
	"bytes"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"sort"

	"mothership-wm/internal/domainipc"
	"mothership-wm/internal/userconfig"
)

// A muster roll is the last fleet: each named Node's relaunchable apps in
// open order with their Flow sizes, its layout and its station. It stores
// desktop entry IDs and sizes only: no titles, paths, window IDs or app
// state. See docs/software-knowledges/flows/muster-fleet-at-login.md.

const (
	musterVersion  = 1
	musterFile     = "muster.json"
	musterMaxNodes = 64
	musterMaxSize  = 16384
)

const (
	musterAsk = iota
	musterAlways
	musterOff
)

var musterModeNames = [...]string{"ask", "always", "off"}

type musterApp struct {
	Entry  string `json:"entry"`
	Width  int    `json:"width,omitempty"`
	Height int    `json:"height,omitempty"`
}

type musterNode struct {
	Node   string `json:"node"`
	Layout string `json:"layout,omitempty"`
	// Station is empty for the Bridge, the only station today.
	Station string      `json:"station,omitempty"`
	Apps    []musterApp `json:"apps"`
	// Skipped counts members that could not be relaunched.
	Skipped int `json:"skipped,omitempty"`
}

type musterRoll struct {
	Version    int   `json:"version"`
	RecordedAt int64 `json:"recorded_at"`
	// Clean is true when the session that wrote it ended normally.
	Clean bool `json:"clean,omitempty"`
	// Session is the WM session that wrote it, so a replaced Panel in the
	// same session does not offer the fleet it is already running.
	Session string `json:"session,omitempty"`
	// Shown is the Node the Bridge showed; empty for Home.
	Shown string       `json:"shown,omitempty"`
	Nodes []musterNode `json:"nodes"`
}

// musterGeom is one window's place and Flow size as the WM reports it.
type musterGeom struct {
	order         uint32
	width, height int
}

func musterPath() string {
	state := os.Getenv("XDG_STATE_HOME")
	if !filepath.IsAbs(state) {
		home, err := os.UserHomeDir()
		if err != nil {
			return ""
		}
		state = filepath.Join(home, ".local", "state")
	}
	return filepath.Join(state, "mothership-wm", musterFile)
}

// buildMuster records the live fleet. entry resolves a window to the
// desktop entry that relaunches it, or "". modes holds each Node's last
// acknowledged layout this session.
func buildMuster(s domainipc.Snapshot, entry func(domainipc.Window) string,
	geom map[uint64]musterGeom, modes map[string]string, now int64) musterRoll {
	roll := musterRoll{Version: musterVersion, RecordedAt: now, Session: s.Session, Nodes: []musterNode{}}
	if s.Selection.State == "acknowledged" && s.Selection.Domain != "" {
		roll.Shown = s.Selection.Domain
	}
	members := map[string][]domainipc.Window{}
	for _, w := range s.Windows {
		if w.Domain != "" && w.Mapped {
			members[w.Domain] = append(members[w.Domain], w)
		}
	}
	for _, name := range s.Domains {
		windows := members[name]
		if len(windows) == 0 {
			continue
		}
		// Layout order first; a window the Node has not laid out yet
		// follows in open order.
		sort.SliceStable(windows, func(i, j int) bool {
			a, b := geom[windows[i].ID].order, geom[windows[j].ID].order
			if (a == 0) != (b == 0) {
				return a != 0
			}
			if a != b {
				return a < b
			}
			return windows[i].ID < windows[j].ID
		})
		n := musterNode{Node: name, Layout: modes[name], Apps: []musterApp{}}
		for _, w := range windows {
			e := entry(w)
			if e == "" || len(n.Apps) >= domainipc.NodeWindowCapacity {
				n.Skipped++
				continue
			}
			g := geom[w.ID]
			n.Apps = append(n.Apps, musterApp{Entry: e, Width: g.width, Height: g.height})
		}
		if len(n.Apps) > 0 {
			roll.Nodes = append(roll.Nodes, n)
		}
	}
	if roll.Shown != "" && !slices.ContainsFunc(roll.Nodes, func(n musterNode) bool { return n.Node == roll.Shown }) {
		roll.Shown = ""
	}
	return roll
}

// carryMuster keeps the Nodes of an earlier roll that this session has not
// given any members yet, while its offer is unanswered: a login that leaves
// the board for Later still has the fleet to muster next time.
func carryMuster(cur, prev musterRoll, live map[string]bool, exists func(string) bool) musterRoll {
	for _, n := range prev.Nodes {
		if live[n.Node] || !exists(n.Node) || slices.ContainsFunc(cur.Nodes, func(c musterNode) bool { return c.Node == n.Node }) {
			continue
		}
		cur.Nodes = append(cur.Nodes, n)
	}
	if cur.Shown == "" && prev.Shown != "" && !live[prev.Shown] {
		cur.Shown = prev.Shown
	}
	return cur
}

// sameMuster compares the recorded fleet, not when or by which session.
func sameMuster(a, b musterRoll) bool {
	a.RecordedAt, b.RecordedAt, a.Clean, b.Clean, a.Session, b.Session = 0, 0, false, false, "", ""
	x, _ := json.Marshal(a)
	y, _ := json.Marshal(b)
	return bytes.Equal(x, y)
}

func validMuster(r musterRoll) error {
	if r.Version != musterVersion {
		return fmt.Errorf("unsupported muster roll version %d", r.Version)
	}
	if len(r.Session) > 128 {
		return errors.New("invalid session")
	}
	if len(r.Nodes) > musterMaxNodes {
		return errors.New("too many Nodes")
	}
	seen := map[string]bool{}
	for _, n := range r.Nodes {
		if !domainipc.ValidNodeName(n.Node) || seen[n.Node] {
			return fmt.Errorf("invalid Node %q", n.Node)
		}
		seen[n.Node] = true
		if n.Layout != "" && !domainipc.ValidLayout(n.Layout) {
			return fmt.Errorf("invalid layout %q", n.Layout)
		}
		if len(n.Apps) == 0 || len(n.Apps) > domainipc.NodeWindowCapacity || n.Skipped < 0 {
			return fmt.Errorf("invalid app list for %s", n.Node)
		}
		for _, a := range n.Apps {
			if !validEntryID(a.Entry) || a.Width < 0 || a.Height < 0 || a.Width > musterMaxSize || a.Height > musterMaxSize {
				return fmt.Errorf("invalid app in %s", n.Node)
			}
		}
	}
	if r.Shown != "" && !seen[r.Shown] {
		return errors.New("shown Node is not in the roll")
	}
	return nil
}

func validEntryID(s string) bool {
	const suffix = ".desktop"
	if len(s) <= len(suffix) || len(s) > 255 || s[len(s)-len(suffix):] != suffix {
		return false
	}
	for _, b := range []byte(s) {
		if (b < 'a' || b > 'z') && (b < 'A' || b > 'Z') && (b < '0' || b > '9') && b != '_' && b != '-' && b != '.' {
			return false
		}
	}
	return true
}

// readMuster loads the roll. A missing file is no roll; a corrupt or newer
// one is set aside as muster.json.bad and reported once.
func readMuster(path string) (musterRoll, bool, error) {
	data, err := os.ReadFile(path)
	if errors.Is(err, os.ErrNotExist) {
		return musterRoll{}, false, nil
	}
	if err != nil {
		return musterRoll{}, false, err
	}
	var r musterRoll
	err = json.Unmarshal(data, &r)
	if err == nil {
		err = validMuster(r)
	}
	if err != nil {
		_ = os.Rename(path, path+".bad")
		return musterRoll{}, false, fmt.Errorf("the muster roll was unreadable and was set aside as %s.bad: %w", filepath.Base(path), err)
	}
	return r, len(r.Nodes) > 0, nil
}

// writeMuster commits the roll atomically, private to the user.
func writeMuster(path string, r musterRoll) error {
	if err := validMuster(r); err != nil {
		return err
	}
	data, err := json.MarshalIndent(r, "", "  ")
	if err != nil {
		return err
	}
	dir := filepath.Dir(path)
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return err
	}
	tmp, err := os.CreateTemp(dir, ".muster-*")
	if err != nil {
		return err
	}
	defer os.Remove(tmp.Name())
	if err := tmp.Chmod(0o600); err != nil {
		tmp.Close()
		return err
	}
	if _, err := tmp.Write(append(data, '\n')); err != nil {
		tmp.Close()
		return err
	}
	if err := tmp.Sync(); err != nil {
		tmp.Close()
		return err
	}
	if err := tmp.Close(); err != nil {
		return err
	}
	return os.Rename(tmp.Name(), path)
}

// musterPlan lists what to launch for one Node: its recorded entries that
// are not already open there, in roll order.
func musterPlan(n musterNode, open []string) []string {
	entries := make([]string, len(n.Apps))
	for i, a := range n.Apps {
		entries[i] = a.Entry
	}
	members := make([]loadoutMember, len(open))
	for i, e := range open {
		members[i] = loadoutMember{entry: e}
	}
	return missingEntries(entries, members)
}

// musterSizes pairs a Node's members (in open order) with the roll's apps:
// each member takes the next unmatched app of the same entry. Nothing is
// matched by title, PID or app name alone.
func musterSizes(n musterNode, members []loadoutMember) map[uint64]musterApp {
	used := make([]bool, len(n.Apps))
	out := map[uint64]musterApp{}
	for _, m := range members {
		if m.entry == "" {
			continue
		}
		for i, a := range n.Apps {
			if used[i] || a.Entry != m.entry {
				continue
			}
			used[i] = true
			if a.Width > 0 && a.Height > 0 {
				out[m.window.ID] = a
			}
			break
		}
	}
	return out
}

// musterOrder puts the Node the Bridge showed first, then the roll order.
func musterOrder(r musterRoll, chosen map[string]bool) []musterNode {
	var out []musterNode
	for _, n := range r.Nodes {
		if chosen[n.Node] && n.Node == r.Shown {
			out = append(out, n)
		}
	}
	for _, n := range r.Nodes {
		if chosen[n.Node] && n.Node != r.Shown {
			out = append(out, n)
		}
	}
	return out
}

func loadMusterMode(doc userconfig.Object, warn func(string, ...any)) int {
	obj, err := doc.Child("muster")
	if err != nil {
		warn("muster: %v", err)
		return musterAsk
	}
	raw, ok := obj["at_login"]
	if !ok {
		return musterAsk
	}
	var name string
	if json.Unmarshal(raw, &name) == nil {
		for i, v := range musterModeNames {
			if v == name {
				return i
			}
		}
	}
	warn("muster.at_login must be ask, always or off")
	return musterAsk
}

// saveMusterMode keeps the module sparse: Ask is the default.
func (p *panelPreferences) saveMusterMode(path string, mode int) error {
	if mode < musterAsk || mode > musterOff {
		return errors.New("unknown muster mode")
	}
	doc, _, err := userconfig.Read(path)
	if err != nil {
		return err
	}
	obj, err := doc.Child("muster")
	if err != nil {
		return err
	}
	delete(obj, "at_login")
	if mode != musterAsk {
		if err := obj.Set("at_login", musterModeNames[mode]); err != nil {
			return err
		}
	}
	if len(obj) == 0 {
		delete(doc, "muster")
	} else if err := doc.Set("muster", obj); err != nil {
		return err
	}
	if err := userconfig.Write(path, doc); err != nil {
		return err
	}
	p.musterMode = mode
	return nil
}
