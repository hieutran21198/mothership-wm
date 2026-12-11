package main

import "mothership-wm/internal/domainipc"

// mediaWindow picks the window whose frame shows a player's media deck. The
// player belongs to the nearest ancestor of pid that owns a mapped window.
// When that process has several windows, the most recently focused one gets
// the deck; windows never focused fall back to the lowest ID.
func mediaWindow(windows []domainipc.Window, focused map[uint64]uint64, pid int, parent func(int) int) uint64 {
	owned := make(map[int][]uint64)
	for _, w := range windows {
		if w.Mapped && w.PID > 0 && w.ID != 0 {
			owned[w.PID] = append(owned[w.PID], w.ID)
		}
	}
	for n := 0; pid > 1 && n < 16; n++ {
		if ids, ok := owned[pid]; ok {
			best := ids[0]
			for _, id := range ids[1:] {
				if focused[id] > focused[best] || (focused[id] == focused[best] && id < best) {
					best = id
				}
			}
			return best
		}
		next := parent(pid)
		if next == pid {
			break
		}
		pid = next
	}
	return 0
}

// mediaFocusOrder keeps the order in which windows took keyboard focus.
type mediaFocusOrder struct {
	seq uint64
	at  map[uint64]uint64
}

func (o *mediaFocusOrder) focus(id uint64) {
	if id == 0 {
		return
	}
	if o.at == nil {
		o.at = make(map[uint64]uint64)
	}
	o.seq++
	o.at[id] = o.seq
}

// prune forgets windows that are gone once the record grows.
func (o *mediaFocusOrder) prune(windows []domainipc.Window) {
	if len(o.at) <= 2*len(windows)+32 {
		return
	}
	live := make(map[uint64]bool, len(windows))
	for _, w := range windows {
		live[w.ID] = true
	}
	for id := range o.at {
		if !live[id] {
			delete(o.at, id)
		}
	}
}
