package app

import (
	"errors"
	"sort"

	"mothership-wm/internal/domainipc"
)

// NodeCryoChanged reports a Node entering or leaving Cryosleep.
const NodeCryoChanged = domainipc.NodeCryoEvent

var ErrAsleep = errors.New("this Node is in Cryosleep; wake it first")

// Cryosleep is session-only: it never reaches the Node store and ends with
// the WM session (docs/software-knowledges/flows/run-node-reactor-and-cryosleep.md).

// Asleep reports whether a Node is in Cryosleep.
func (s *Service) Asleep(name string) bool {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.cryo[name] != 0
}

// SetCryo records a Node entering Cryosleep now, or leaving it (asleep false).
func (s *Service) SetCryo(name string, asleep bool) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	if !s.names.Exists(name) {
		return ErrUnknownDomain
	}
	since := int64(0)
	if asleep {
		since = s.unixNow()
	}
	if (s.cryo[name] != 0) == asleep {
		return nil
	}
	if s.cryo == nil {
		s.cryo = make(map[string]int64)
	}
	if asleep {
		s.cryo[name] = since
	} else {
		delete(s.cryo, name)
	}
	s.publish(Update{Kind: NodeCryoChanged, Domain: name, Since: since})
	return nil
}

// CryoNodes lists the Nodes in Cryosleep.
func (s *Service) CryoNodes() []string {
	s.mu.Lock()
	defer s.mu.Unlock()
	out := make([]string, 0, len(s.cryo))
	for name := range s.cryo {
		out = append(out, name)
	}
	sort.Strings(out)
	return out
}

// clearCryo wakes every Node in the state; the caller holds s.mu and has
// already thawed their reactors.
func (s *Service) clearCryo() {
	for _, name := range s.cryoNamesLocked() {
		delete(s.cryo, name)
		s.publish(Update{Kind: NodeCryoChanged, Domain: name})
	}
}

func (s *Service) cryoNamesLocked() []string {
	out := make([]string, 0, len(s.cryo))
	for name := range s.cryo {
		out = append(out, name)
	}
	sort.Strings(out)
	return out
}

// AgentWorksIn reports whether a live agent is attached to the Node.
func (s *Service) AgentWorksIn(name string) bool {
	s.mu.Lock()
	defer s.mu.Unlock()
	for _, a := range s.agents {
		if a.live && a.Node == name {
			return true
		}
	}
	return false
}
