package domainipc

import (
	"errors"
	"fmt"
	"slices"
	"sort"
)

// Apply folds one subscription event into a snapshot. Every client keeps
// its view of the desktop this way. An error means the view is stale and
// the client must subscribe again.
func (s *Snapshot) Apply(e Event) error {
	if e.Revision != s.Revision+1 {
		return fmt.Errorf("subscription revision gap")
	}
	switch e.Event {
	case "wm.changed":
		v, err := Decode[WMChangedBody](e.Body)
		if err != nil {
			return err
		}
		s.WMReady, s.Session, s.Selection, s.Windows = v.WMReady, v.Session, v.Selection, nil
		// Window IDs belong to the WM session that ended.
		for i := range s.Agents {
			s.Agents[i].WindowID = 0
		}
	case "domain.created":
		v, err := Decode[NodeProfile](e.Body)
		if err != nil {
			return err
		}
		s.Domains = append(s.Domains, v.Domain)
		s.NodeProfiles = append(s.NodeProfiles, v)
		sort.Strings(s.Domains)
	case DomainRenamedEvent:
		v, err := Decode[RenameBody](e.Body)
		if err != nil {
			return err
		}
		i := slices.Index(s.Domains, v.Domain)
		if i < 0 || v.Name == "" || slices.Contains(s.Domains, v.Name) {
			return errors.New("inconsistent Node rename")
		}
		s.Domains[i] = v.Name
		sort.Strings(s.Domains)
		for i := range s.NodeProfiles {
			if s.NodeProfiles[i].Domain == v.Domain {
				s.NodeProfiles[i].Domain = v.Name
				break
			}
		}
		for i := range s.Windows {
			if s.Windows[i].Domain == v.Domain {
				s.Windows[i].Domain = v.Name
			}
		}
		for i := range s.Agents {
			if s.Agents[i].Node == v.Domain {
				s.Agents[i].Node = v.Name
			}
		}
	case DomainDeletedEvent:
		v, err := Decode[DomainBody](e.Body)
		if err != nil {
			return err
		}
		s.Domains = slices.DeleteFunc(s.Domains, func(name string) bool { return name == v.Domain })
		s.NodeProfiles = slices.DeleteFunc(s.NodeProfiles, func(n NodeProfile) bool { return n.Domain == v.Domain })
	case "window.updated":
		v, err := Decode[Window](e.Body)
		if err != nil {
			return err
		}
		i := sort.Search(len(s.Windows), func(i int) bool { return s.Windows[i].ID >= v.ID })
		if i < len(s.Windows) && s.Windows[i].ID == v.ID {
			s.Windows[i] = v
		} else {
			s.Windows = append(s.Windows, Window{})
			copy(s.Windows[i+1:], s.Windows[i:])
			s.Windows[i] = v
		}
	case "window.closed":
		v, err := Decode[WindowClosedBody](e.Body)
		if err != nil {
			return err
		}
		for i, w := range s.Windows {
			if w.ID == v.WindowID {
				s.Windows = append(s.Windows[:i], s.Windows[i+1:]...)
				break
			}
		}
		for i := range s.Agents {
			if s.Agents[i].WindowID == v.WindowID {
				s.Agents[i].WindowID = 0
			}
		}
	case MapChangedEvent:
		v, err := Decode[MapVisibility](e.Body)
		if err != nil {
			return err
		}
		s.MapVisible = v.Visible
	case NodeCryoEvent:
		v, err := Decode[CryoBody](e.Body)
		if err != nil {
			return err
		}
		for i := range s.NodeProfiles {
			if s.NodeProfiles[i].Domain == v.Domain {
				s.NodeProfiles[i].Cryo = v.Since
				break
			}
		}
	case NodeLoadoutEvent:
		v, err := Decode[LoadoutBody](e.Body)
		if err != nil {
			return err
		}
		for i := range s.NodeProfiles {
			if s.NodeProfiles[i].Domain == v.Domain {
				s.NodeProfiles[i].Loadout = v.Entries
				break
			}
		}
	case "selection.changed":
		v, err := Decode[Selection](e.Body)
		if err != nil {
			return err
		}
		if v.Domain != "" && v.LastActive > 0 {
			for i := range s.NodeProfiles {
				if s.NodeProfiles[i].Domain == v.Domain {
					s.NodeProfiles[i].LastActive = v.LastActive
					break
				}
			}
		}
		v.LastActive = 0
		s.Selection = v
	case AgentUpdatedEvent:
		v, err := Decode[Agent](e.Body)
		if err != nil {
			return err
		}
		if i := slices.IndexFunc(s.Agents, func(a Agent) bool { return a.ID == v.ID }); i >= 0 {
			s.Agents[i] = v
		} else {
			s.Agents = append(s.Agents, v)
		}
	case AgentRemovedEvent:
		v, err := Decode[AgentRef](e.Body)
		if err != nil {
			return err
		}
		s.Agents = slices.DeleteFunc(s.Agents, func(a Agent) bool { return a.ID == v.Agent })
		s.Requests = slices.DeleteFunc(s.Requests, func(r AgentRequest) bool { return r.Agent == v.Agent })
	case RequestUpdatedEvent:
		v, err := Decode[AgentRequest](e.Body)
		if err != nil {
			return err
		}
		// The snapshot holds open requests only; a settled one leaves it.
		s.Requests = slices.DeleteFunc(s.Requests, func(r AgentRequest) bool { return r.ID == v.ID })
		if v.State == RequestOpen {
			s.Requests = append(s.Requests, v)
		}
	case CoordinatorPreviewEvent:
		v, err := Decode[PreviewRevision](e.Body)
		if err != nil {
			return err
		}
		if s.CoordinatorRevision == nil || v.Revision != *s.CoordinatorRevision+1 {
			return errors.New("coordinator preview revision gap")
		}
		s.CoordinatorRevision = &v.Revision
	default:
		return fmt.Errorf("unknown desktopd event %q", e.Event)
	}
	s.Revision = e.Revision
	return nil
}
