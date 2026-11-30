# Drop dragged data into any window in the Node

**Status:** Parked by the owner 2026-11-30; not scheduled.

The desktop user dragging a file or text from one app needs to drop it into
another window of the same Node, including one that is scrolled away,
behind Stage or minimized, because releasing the drag to switch windows
loses it and Alt+Tab is not available mid-drag.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-DROP-1 Drag | Dragging data from one visible app window and releasing over another delivers it as the target app expects. Escape or a release over shell space cancels without a drop. | [F-DROP-1](../flows/drop-onto-preview-card.md#f-drop-1) |
| G-DROP-2 Reveal | Holding the drag over a preview card for about 600 ms shows and focuses that window as a click would, while the drag continues. Moving on earlier does nothing. | [F-DROP-2](../flows/drop-onto-preview-card.md#f-drop-2) |
| G-DROP-3 Safe | The Panel never receives the drop. Cancelling after a reveal leaves the revealed window focused with no data delivered and no app resized. | [F-DROP-3](../flows/drop-onto-preview-card.md#f-drop-3) |
