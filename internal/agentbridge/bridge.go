package agentbridge

import (
	"context"
	"errors"
	"fmt"
	"slices"
	"strings"
	"sync"
	"time"

	"mothership-wm/internal/domainipc"
)

const (
	maxChanges = 40
	waitPoll   = 25 * time.Second
)

// Bridge is one agent's standing connection to the desktop.
type Bridge struct {
	hello domainipc.AgentConnectBody
	// path overrides the session's socket in tests.
	path string

	mu       sync.Mutex
	session  *Session
	stop     context.CancelFunc
	state    domainipc.Snapshot
	fresh    bool
	changes  []string
	overflow bool
	inbox    []domainipc.Directive
	signal   chan struct{}
	synced   chan struct{}
	// expect counts change lines this agent is about to cause itself.
	expect map[string]int
}

func New(hello domainipc.AgentConnectBody) *Bridge {
	return &Bridge{hello: hello, signal: make(chan struct{})}
}

// Close ends the session; desktopd then shows the agent as disconnected.
func (b *Bridge) Close() {
	b.mu.Lock()
	defer b.mu.Unlock()
	b.drop(b.session)
}

// drop runs under b.mu.
func (b *Bridge) drop(s *Session) {
	if s == nil || b.session != s {
		return
	}
	b.stop()
	s.Close()
	b.session, b.fresh = nil, false
	b.notify()
}

// notify wakes waiters; runs under b.mu.
func (b *Bridge) notify() {
	close(b.signal)
	b.signal = make(chan struct{})
}

// ensure returns the live session, connecting first when there is none.
// A lost session reconnects on the next call, for example after desktopd
// restarts with a new Mothership session.
func (b *Bridge) ensure(ctx context.Context) (*Session, error) {
	b.mu.Lock()
	if b.session == nil {
		path := b.path
		if path == "" {
			var err error
			if path, err = SocketPath(); err != nil {
				b.mu.Unlock()
				return nil, err
			}
		}
		s, err := Connect(ctx, path, b.hello)
		if err != nil {
			b.mu.Unlock()
			return nil, err
		}
		run, stop := context.WithCancel(context.Background())
		b.session, b.stop, b.synced = s, stop, make(chan struct{})
		b.inbox, b.changes, b.overflow = nil, nil, false
		go b.watch(run, path, b.synced)
		go b.listen(run, s, path)
	}
	s, synced := b.session, b.synced
	b.mu.Unlock()
	// The stream is the source of truth: wait for its first snapshot.
	select {
	case <-synced:
	case <-time.After(2 * domainipc.Timeout):
	case <-ctx.Done():
	}
	return s, nil
}

// watch follows desktopd's event stream so state is read without polling.
func (b *Bridge) watch(ctx context.Context, path string, ready chan struct{}) {
	first := true
	for ctx.Err() == nil {
		_ = b.follow(ctx, path, func() {
			if first {
				first = false
				close(ready)
			}
		})
		b.mu.Lock()
		b.fresh = false
		b.mu.Unlock()
		select {
		case <-time.After(time.Second):
		case <-ctx.Done():
		}
	}
}

func (b *Bridge) follow(ctx context.Context, path string, synced func()) error {
	c, err := domainipc.Dial(ctx, path)
	if err != nil {
		return err
	}
	defer c.Close()
	stop := context.AfterFunc(ctx, func() { c.Close() })
	defer stop()
	body, err := exchange(c, 1, domainipc.SubscribeMethod, domainipc.Empty{}, 2*domainipc.Timeout)
	if err != nil {
		return err
	}
	snapshot, err := domainipc.Decode[domainipc.Snapshot](body)
	if err != nil {
		return err
	}
	b.mu.Lock()
	b.state, b.fresh = snapshot, true
	b.mu.Unlock()
	synced()
	_ = c.SetReadDeadline(time.Time{})
	for {
		packet, err := domainipc.Read(c)
		if err != nil {
			return err
		}
		e, err := domainipc.Decode[domainipc.Event]([]byte(packet))
		if err != nil {
			return err
		}
		b.mu.Lock()
		before := b.state
		before.Windows = slices.Clone(before.Windows)
		before.Agents = slices.Clone(before.Agents)
		err = b.state.Apply(e)
		if err == nil {
			if line := describe(before, b.state, e, b.selfID()); line != "" && b.expect[line] > 0 {
				b.expect[line]-- // The agent did this itself; it is not news.
			} else if line != "" {
				b.changes = append(b.changes, line)
				if len(b.changes) > maxChanges {
					b.changes, b.overflow = b.changes[len(b.changes)-maxChanges:], true
				}
				b.notify()
			}
		}
		b.mu.Unlock()
		if err != nil {
			return err
		}
	}
}

// selfID runs under b.mu.
func (b *Bridge) selfID() string {
	if b.session == nil {
		return ""
	}
	return b.session.Welcome.Agent.ID
}

// listen long-polls for what the human told this agent.
func (b *Bridge) listen(ctx context.Context, s *Session, path string) {
	wait := domainipc.AgentWaitBody{Agent: s.Welcome.Agent.ID, Token: s.Welcome.Token, TimeoutMS: int(waitPoll / time.Millisecond)}
	for ctx.Err() == nil {
		body, err := Call(ctx, path, domainipc.AgentWaitMethod, wait, waitPoll+2*domainipc.Timeout)
		if ctx.Err() != nil {
			return
		}
		if err != nil {
			// The session ended or desktopd went away. The next tool call
			// reconnects; desktopd gives the same runtime its identity back.
			b.mu.Lock()
			b.drop(s)
			b.mu.Unlock()
			return
		}
		got, err := domainipc.Decode[domainipc.AgentDirectives](body)
		if err != nil || len(got.Directives) == 0 {
			continue
		}
		b.mu.Lock()
		b.inbox = append(b.inbox, got.Directives...)
		b.notify()
		b.mu.Unlock()
	}
}

// call runs one session request and drops a session whose connection died.
func (b *Bridge) call(ctx context.Context, method string, body any) ([]byte, error) {
	s, err := b.ensure(ctx)
	if err != nil {
		return nil, err
	}
	reply, err := s.Call(method, body)
	if err != nil {
		var failure *Failure
		if !errors.As(err, &failure) {
			b.mu.Lock()
			b.drop(s)
			b.mu.Unlock()
			return nil, fmt.Errorf("lost the Mothership session: %w", err)
		}
	}
	return reply, err
}

// take returns and clears what the human said and what changed.
func (b *Bridge) take() ([]domainipc.Directive, []string) {
	b.mu.Lock()
	defer b.mu.Unlock()
	directives, changes := b.inbox, b.changes
	if b.overflow {
		changes = append([]string{"earlier changes were dropped; read mothership_state"}, changes...)
	}
	b.inbox, b.changes, b.overflow = nil, nil, false
	return directives, changes
}

// own marks a change the agent just caused, so it is not reported back to
// it as news. The event may already have arrived or still be on its way.
func (b *Bridge) own(line string) {
	b.mu.Lock()
	defer b.mu.Unlock()
	if i := slices.Index(b.changes, line); i >= 0 {
		b.changes = slices.Delete(b.changes, i, i+1)
		return
	}
	if b.expect == nil {
		b.expect = make(map[string]int)
	}
	b.expect[line]++
}

// await blocks until the human says something, the desktop changes (when
// changes is set), or the time runs out. While the agent's own request is
// open only the human's word ends the wait.
func (b *Bridge) await(ctx context.Context, limit time.Duration, changes bool, request uint64) {
	timer := time.NewTimer(limit)
	defer timer.Stop()
	for {
		b.mu.Lock()
		asking := false
		for _, r := range b.state.Requests {
			asking = asking || r.Agent == b.selfID()
		}
		ready := b.session == nil || (changes && !asking && len(b.changes) > 0)
		for _, d := range b.inbox {
			if request == 0 || d.Request == request || d.Kind == domainipc.DirectiveInterrupt {
				ready = true
			}
		}
		signal, heard := b.signal, len(b.inbox) > 0
		b.mu.Unlock()
		if ready {
			if !heard {
				// A change often comes just ahead of the human's word about
				// it on the other connection; give that a moment to land.
				select {
				case <-signal:
				case <-time.After(150 * time.Millisecond):
				case <-ctx.Done():
				}
			}
			return
		}
		select {
		case <-signal:
		case <-timer.C:
			return
		case <-ctx.Done():
			return
		}
	}
}

func windowLabel(w domainipc.Window) string {
	if w.AppID != "" {
		return fmt.Sprintf("window %d (%s)", w.ID, w.AppID)
	}
	return fmt.Sprintf("window %d", w.ID)
}

func nodeLabel(node string) string {
	if node == "" {
		return "the Home Inbox"
	}
	return "Node " + node
}

func viewLabel(s domainipc.Selection) string {
	switch {
	case s.State != "acknowledged":
		return "unknown"
	case s.Domain != "":
		return "Node " + s.Domain
	case s.View == "home_node":
		return "the Default Node"
	default:
		return "Home"
	}
}

// describe says in one line what an event changed, or nothing when the
// agent caused it itself or it does not matter to an agent.
func describe(before, after domainipc.Snapshot, e domainipc.Event, self string) string {
	find := func(s domainipc.Snapshot, id uint64) (domainipc.Window, bool) {
		for _, w := range s.Windows {
			if w.ID == id {
				return w, true
			}
		}
		return domainipc.Window{}, false
	}
	switch e.Event {
	case "window.updated":
		w, err := domainipc.Decode[domainipc.Window](e.Body)
		if err != nil {
			return ""
		}
		old, known := find(before, w.ID)
		switch {
		case !known:
			return ""
		case !old.Mapped && w.Mapped && old.Domain == w.Domain:
			return windowLabel(w) + " opened in " + nodeLabel(w.Domain)
		case old.Domain != w.Domain:
			return windowLabel(w) + " moved to " + nodeLabel(w.Domain)
		case old.AppID == "" && w.AppID != "" && w.Mapped:
			return windowLabel(w) + " is in " + nodeLabel(w.Domain)
		}
	case "window.closed":
		v, err := domainipc.Decode[domainipc.WindowClosedBody](e.Body)
		if err == nil {
			if old, known := find(before, v.WindowID); known {
				return windowLabel(old) + " in " + nodeLabel(old.Domain) + " closed"
			}
		}
	case "selection.changed":
		if viewLabel(before.Selection) != viewLabel(after.Selection) || before.Selection.Mode != after.Selection.Mode {
			line := "the human's view is now " + viewLabel(after.Selection)
			if after.Selection.Mode != "" {
				line += " (" + after.Selection.Mode + ")"
			}
			return line
		}
	case "wm.changed":
		if after.WMReady {
			return "the window manager session is new; earlier window IDs are invalid"
		}
		return "the window manager is unavailable"
	case "domain.created":
		if v, err := domainipc.Decode[domainipc.NodeProfile](e.Body); err == nil {
			return "Node " + v.Domain + " was created"
		}
	case domainipc.DomainRenamedEvent:
		if v, err := domainipc.Decode[domainipc.RenameBody](e.Body); err == nil {
			return "Node " + v.Domain + " was renamed to " + v.Name
		}
	case domainipc.DomainDeletedEvent:
		if v, err := domainipc.Decode[domainipc.DomainBody](e.Body); err == nil {
			return "Node " + v.Domain + " was deleted"
		}
	case domainipc.AgentUpdatedEvent:
		v, err := domainipc.Decode[domainipc.Agent](e.Body)
		if err != nil {
			return ""
		}
		var old domainipc.Agent
		for _, a := range before.Agents {
			if a.ID == v.ID {
				old = a
			}
		}
		switch {
		case v.ID == self && old.Node != v.Node && old.ID != "":
			if v.Node == "" {
				return "you are no longer attached to a Node"
			}
			return "you now work in Node " + v.Node
		case v.ID == self:
			return ""
		case old.ID == "":
			return fmt.Sprintf("agent %s (%s) connected", v.ID, v.Name)
		case old.State != v.State:
			return fmt.Sprintf("agent %s is now %s", v.ID, strings.ReplaceAll(v.State, "_", " "))
		}
	}
	return ""
}
