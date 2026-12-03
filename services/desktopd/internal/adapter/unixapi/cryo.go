package unixapi

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"sync"
	"time"

	"mothership-wm/internal/reactor"
	"mothership-wm/services/desktopd/internal/app"
	"mothership-wm/services/desktopd/internal/domain"
)

// Cryosleep (docs/software-knowledges/flows/run-node-reactor-and-cryosleep.md):
// the WM holds the Node's windows, then desktopd freezes its reactor. Wake
// thaws first, then releases the hold. Tests replace these.
type cryoHooks struct {
	freeze, thaw func(string, time.Duration) error
	thawAll      func(string) error
	cgroup       func(int) (string, error)
}

var (
	cryoMu   sync.RWMutex
	cryoImpl = cryoHooks{reactor.Freeze, reactor.Thaw, reactor.ThawAll, reactor.Of}
)

func cryo() cryoHooks {
	cryoMu.RLock()
	defer cryoMu.RUnlock()
	return cryoImpl
}

var errCryoUnavailable = errors.New("Cryosleep needs Node reactors, which this session does not have")

func (d *desktop) sleepNode(name string) error {
	d.controlMu.Lock()
	defer d.controlMu.Unlock()
	if d.reactorRoot == "" {
		return errCryoUnavailable
	}
	if !domain.ValidName(name) {
		return app.ErrUnknownDomain
	}
	leaf := filepath.Join(d.reactorRoot, reactor.NodeLeaf(name))
	if st, err := os.Stat(leaf); err != nil || !st.IsDir() {
		return errCryoUnavailable
	}
	d.mu.Lock()
	w := d.wm
	snap := d.service.Snapshot()
	if w == nil || !w.ready || !w.cryo || w.session.ID != snap.Session {
		d.mu.Unlock()
		return errors.New("WM does not support Cryosleep")
	}
	if err := cryoRefusal(snap, name, d.service.AgentWorksIn(name)); err != nil {
		d.mu.Unlock()
		return err
	}
	ids := memberIDs(snap, name)
	ack := d.beginApply(w, nil)
	d.mu.Unlock()
	if !d.awaitApply(w, ack, cryoPacket(ack.serial, "hold", ids)) {
		return errOutcomeUnknown
	}
	if err := cryo().freeze(leaf, reactor.FreezeTimeout); err != nil {
		d.release(w, ids)
		return fmt.Errorf("Cryosleep failed: %w", err)
	}
	return d.service.SetCryo(name, true)
}

// cryoRefusal returns the reason a Node cannot sleep now, or nil.
func cryoRefusal(snap app.Snapshot, name string, agent bool) error {
	if !slices.Contains(snap.Domains, name) {
		return app.ErrUnknownDomain
	}
	if snap.Cryo[name] != 0 {
		return errors.New("this Node is already in Cryosleep")
	}
	sel := snap.Selection
	if sel.Kind == app.SelectionAcknowledged && !sel.Home && sel.Domain == name {
		return errors.New("leave this Node before putting it into Cryosleep")
	}
	if agent {
		return errors.New("an agent works in this Node")
	}
	for _, w := range snap.Windows {
		if w.Domain != name || w.PID <= 0 {
			continue
		}
		if dir, err := cryo().cgroup(w.PID); err == nil && filepath.Base(dir) == reactor.Shared {
			return errors.New("a window here shares its app with another Node")
		}
	}
	return nil
}

func memberIDs(snap app.Snapshot, name string) []uint64 {
	var ids []uint64
	for _, w := range snap.Windows {
		if w.Domain == name {
			ids = append(ids, w.ID)
		}
	}
	return ids
}

func cryoPacket(serial uint64, op string, ids []uint64) string {
	packet := fmt.Sprintf("cryo %d %s", serial, op)
	for _, id := range ids {
		packet += fmt.Sprintf(" %d", id)
	}
	return packet
}

func (d *desktop) wakeNode(name string) error {
	d.controlMu.Lock()
	defer d.controlMu.Unlock()
	return d.wakeLocked(name)
}

// wakeLocked runs under controlMu. It thaws the reactor, waits for the
// kernel, releases the WM hold and then clears the state. A Node that is
// awake needs nothing.
func (d *desktop) wakeLocked(name string) error {
	if name == "" || !d.service.Asleep(name) {
		return nil
	}
	leaf := filepath.Join(d.reactorRoot, reactor.NodeLeaf(name))
	if err := cryo().thaw(leaf, reactor.FreezeTimeout); err != nil {
		return fmt.Errorf("Thaw failed: %w", err)
	}
	d.mu.Lock()
	w := d.wm
	ids := memberIDs(d.service.Snapshot(), name)
	d.mu.Unlock()
	if w != nil && w.ready && w.cryo {
		d.release(w, ids)
	}
	return d.service.SetCryo(name, false)
}

func (d *desktop) release(w *wmPeer, ids []uint64) {
	d.mu.Lock()
	if d.wm != w {
		d.mu.Unlock()
		return
	}
	ack := d.beginApply(w, nil)
	d.mu.Unlock()
	d.awaitApply(w, ack, cryoPacket(ack.serial, "release", ids))
}
