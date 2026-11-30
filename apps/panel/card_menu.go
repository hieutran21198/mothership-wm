package main

import (
	"fmt"

	"mothership-wm/internal/domainipc"
)

// cardMoveRow is one destination under Move to Node… in a card menu.
type cardMoveRow struct {
	node, label, status string
	enabled             bool
}

// cardMoveRows lists the tractor-beam destinations. The window's own Node
// and a full Node are shown but cannot be chosen.
func cardMoveRows(targets []beamTarget, current int) []cardMoveRow {
	rows := make([]cardMoveRow, 0, len(targets))
	for i, t := range targets {
		row := cardMoveRow{node: t.node, label: t.label, enabled: true}
		switch {
		case i == current:
			row.status, row.enabled = "Current", false
		case t.windows >= domainipc.NodeWindowCapacity:
			row.status, row.enabled = fmt.Sprintf("Full · %d/%d", domainipc.NodeWindowCapacity, domainipc.NodeWindowCapacity), false
		case t.node == "":
			row.status = "Inbox"
		}
		rows = append(rows, row)
	}
	return rows
}
