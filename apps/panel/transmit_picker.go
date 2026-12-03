package main

import (
	"sort"
	"strings"
	"time"

	"mothership-wm/internal/domainipc"
	"mothership-wm/internal/transmit"
)

// transmitRow is one choice in the Transmit picker. Group is the left-column
// heading: Displays, a Node name, or Inbox.
type transmitRow struct {
	Kind   transmit.Kind
	Group  string
	Title  string
	Detail string
	App    string
	Line   string
	Window uint64
}

const (
	transmitDisplays = "DISPLAYS"
	transmitInbox    = "INBOX"
)

// transmitRows orders the backend's candidates for the picker: displays
// first, then windows grouped under their Node in name order, then the
// Inbox. A window the WM has not paired with an identifier lands in the
// Inbox; nothing the backend offered is dropped.
func transmitRows(sources []transmit.Source, ids map[string]uint64, windows []domainipc.Window) []transmitRow {
	byID := make(map[uint64]domainipc.Window, len(windows))
	for _, w := range windows {
		byID[w.ID] = w
	}
	var displays, rest []transmitRow
	for _, s := range sources {
		switch s.Kind {
		case transmit.Display:
			displays = append(displays, transmitRow{Kind: s.Kind, Group: transmitDisplays, Title: s.Connector,
				Detail: s.Detail, Line: s.Line})
		case transmit.Window:
			row := transmitRow{Kind: s.Kind, Group: transmitInbox, Title: s.Title, Line: s.Line}
			if id, ok := ids[s.Identifier]; ok {
				row.Window = id
				if w, ok := byID[id]; ok {
					row.App = w.AppID
					if w.Domain != "" {
						row.Group = w.Domain
					}
				}
			}
			rest = append(rest, row)
		}
	}
	sort.SliceStable(rest, func(i, j int) bool {
		a, b := rest[i].Group, rest[j].Group
		if (a == transmitInbox) != (b == transmitInbox) {
			return b == transmitInbox
		}
		return strings.ToLower(a) < strings.ToLower(b)
	})
	return append(displays, rest...)
}

// transmitWire flattens rows for the C picker: one row per line, fields
// separated by tabs (kind, group, title, detail, app). Tabs and newlines in
// titles become spaces.
func transmitWire(rows []transmitRow) string {
	clean := strings.NewReplacer("\t", " ", "\n", " ", "\r", " ")
	var b strings.Builder
	for _, r := range rows {
		kind := "w"
		if r.Kind == transmit.Display {
			kind = "d"
		}
		b.WriteString(kind + "\t" + clean.Replace(r.Group) + "\t" + clean.Replace(r.Title) + "\t" +
			clean.Replace(r.Detail) + "\t" + clean.Replace(r.App) + "\n")
	}
	return b.String()
}

// Chromium asks twice: a preview session for its own share dialog, then the
// real one after Share. The backend restores neither a window nor, without a
// persist mode, a display, so the picker answers the follow-up itself: the
// same source, once, within this time.
const transmitRepeatWindow = 60 * time.Second

// repeatOffered reports whether a follow-up request may reuse the choice
// confirmed at `at`: still recent and still among the offered sources.
func repeatOffered(line string, at time.Time, sources []transmit.Source, now time.Time) bool {
	if line == "" || now.Sub(at) > transmitRepeatWindow || now.Before(at) {
		return false
	}
	for _, s := range sources {
		if s.Line == line {
			return true
		}
	}
	return false
}
