// Package reactorplace keeps each Node's processes in its reactor leaf. It
// follows desktopd's own state stream and reconciles the cgroup tree after
// a Node or window change; it holds no state of its own.
package reactorplace

import (
	"context"
	"time"

	"mothership-wm/internal/reactor"
	"mothership-wm/services/desktopd/internal/app"
)

const debounce = 100 * time.Millisecond

// Source is the part of the desktopd service the placer reads.
type Source interface {
	Subscribe() (app.Snapshot, <-chan app.Update, func(), error)
	Snapshot() app.Snapshot
}

// Run reconciles until ctx ends. A repeated error is reported once.
func Run(ctx context.Context, root string, src Source, report func(error)) {
	var last string
	apply := func(s app.Snapshot) {
		err := reactor.Reconcile(root, s.Domains, windows(s))
		msg := ""
		if err != nil {
			msg = err.Error()
		}
		if msg != last && err != nil {
			report(err)
		}
		last = msg
	}
	for ctx.Err() == nil {
		snap, updates, cancel, err := src.Subscribe()
		if err != nil {
			select {
			case <-ctx.Done():
				return
			case <-time.After(time.Second):
			}
			continue
		}
		apply(snap)
		follow(ctx, updates, func() { apply(src.Snapshot()) })
		cancel()
	}
}

// follow coalesces relevant updates and returns when the stream closes.
func follow(ctx context.Context, updates <-chan app.Update, apply func()) {
	timer := time.NewTimer(time.Hour)
	timer.Stop()
	defer timer.Stop()
	pending := false
	for {
		select {
		case <-ctx.Done():
			return
		case u, ok := <-updates:
			if !ok {
				return
			}
			if relevant(u.Kind) && !pending {
				pending = true
				timer.Reset(debounce)
			}
		case <-timer.C:
			pending = false
			apply()
		}
	}
}

func relevant(kind string) bool {
	switch kind {
	case app.WMChanged, app.DomainCreated, app.DomainRenamed, app.DomainDeleted, app.WindowUpdated, app.WindowClosed:
		return true
	}
	return false
}

func windows(s app.Snapshot) []reactor.Window {
	out := make([]reactor.Window, 0, len(s.Windows))
	for _, w := range s.Windows {
		out = append(out, reactor.Window{PID: w.PID, Node: w.Domain})
	}
	return out
}
