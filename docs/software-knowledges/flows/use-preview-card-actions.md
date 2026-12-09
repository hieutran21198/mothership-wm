# Act on a window from its preview card

**Status:** Design approved by the owner 2026-11-30 ([Panel additions preview](../system/panel-additions-preview.html)). Implemented 2026-11-30 on private shell protocol v36: middle-click close, the card and `+N` tile menu with Move to Node…, Pin to Home or Unpin, and Close, the pinned-card diamond, and the lane slide when a window leaves. Approved default: **M** on the focused card opens its menu; on the lane this is **Meta + M** for the focused window, and in the `+N` grid **M** on the selected tile. Native acceptance (F-CARD-1 to F-CARD-4) is pending.
Surface: the [Node Panel preview lane](../system/home-panel.md#node-panel)
and its `+N` grid, in a named Node or Default Node.
No new Goal: this flow adds a second path to existing outcomes. See
[Proposed criteria](#proposed-criteria-for-existing-goals).

Trigger and preconditions: the settled Node Panel shows the preview lane.
No beam, Alt+Tab, `+N` keyboard chooser, Slash, Node Panel Settings or
Notices board owns input.
Participants and outcome: the WM resolves the card, the Panel shows the
menu, and each action reuses its existing owner. The chosen window closes,
toggles its pin or moves to another Node; nothing else changes.
Local transaction or state change: none new. Close and pin commit in the
WM; a move commits through the existing desktopd `assign` or `unassign`.
Failure and recovery: a window that unmapped or left the Node before the
action makes the request a no-op and closes the menu. A failed move keeps
the window where it was and logs the existing System notice
([F-BEAM-3](tractor-beam-window.md#f-beam-3)).

## Who owns lane input today

The WM paints the cards and hit-tests their clipped, painted bounds
(`strip_hit` in `apps/wm/nested.c`). The Panel's lane is a transparent
`GtkDrawingArea` that only reports a pointer x for hover and a primary
click (`node_strip_hover` / `node_strip_focus`, protocol v8). The WM takes
over a primary press on a card for the beam and group drag. Secondary and
middle presses reach the Panel surface, whose lane gesture listens to the
primary button only, so they do nothing today. The `+N` grid is
Panel-owned GTK buttons with WM-drawn thumbnails at Panel-given boxes.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Resolve | WM | A middle or secondary press on the lane is resolved with the same painted-card hit test as a click, at press time. The action runs on release over the same card with less than 6 px of movement; otherwise it is dropped. Presses during a beam or window move stay blocked. In a group tile, the hit member is the target. |
| Close (middle) | WM | Middle release sends the app's normal close request, the same as **Close focused window**, without changing focus. The window folds away under [F-VIEW-9](view-node-layouts.md#f-view-9). An app that keeps itself open stays, card included. A group with one member left dissolves under [F-VIEW-5](view-node-layouts.md#f-view-5). |
| Open menu (secondary) | WM → Panel | Secondary release sends the window ID, the card's resting box, its title and app ID, and its pin state over the private shell connection. No pointer stream is sent. |
| Show menu | Panel | The Panel opens a small analog glass menu centered over the card, 16 logical px above the dock and clamped to the output. It takes keyboard focus on demand like the `+N` grid. The rows are **Move to Node…**, **Pin to Home** (or **Unpin** when pinned) and **Close**, using the [analog item highlight](../system/shell-design.md#analog-item-highlights). The accessible name is **Window actions: <title>**; each row has its visible label as its name. The card keeps its hover lift while the menu is open. |
| Keys | Panel | The first row has focus. **W** or **A** moves up, **S** or **D** moves down, without wrapping. **Enter** runs the row. **Escape**, a click outside, a Node change, or the target unmapping dismisses the menu without acting. |
| Move | Panel → desktopd → WM | **Move to Node…** replaces the rows with the destinations from the beam: Default Node (Inbox) when enabled, then named Nodes. The window's own Node is marked **Current** and a Node with eight windows **Full · 8/8**; neither can be chosen. Click or **Enter** submits the existing [`assign`](use-command-center.md#f-command-2), or `unassign` for Inbox, then the window settles as in [Tractor-beam a window](tractor-beam-window.md). |
| Pin | Panel → WM | **Pin to Home** toggles that window's pin by ID with the rules of **Meta + P** in [Pin windows to the Home fleet](pin-comms-window.md): it logs **Window pinned** on addition and the frame stripes follow. The window need not be focused. |
| Close | Panel → WM | **Close** asks the WM for the normal close of that window ID, as middle-click does. |
| Grid | Panel → WM | In the `+N` grid, a secondary click on a tile opens the same menu for that window and a middle click closes it. The **Menu** key or **Shift + F10** opens the menu for the selected tile. |

### F-CARD-1

In Ops with three windows, focus A and middle-click B's card. B receives a
close request and folds away; A keeps keyboard focus. Middle-click an app
with unsaved changes: it stays open with its card. Middle-click a group
member: only it closes. Drag a card up a little and release with the middle
button pressed during the beam: no close.

### F-CARD-2

Right-click C's card. The menu opens above it with **Move to Node…**
focused. Press **S** twice and **Enter**: C receives a close request.
Right-click again, choose **Pin to Home**: one **Window pinned** notice
and the amber frame stripes on C, focus unchanged. Reopen the menu: the row
reads **Unpin**. Press **Escape**, then right-click and click outside the
menu: nothing happens and no app behind it is clicked.

### F-CARD-3

Right-click B, choose **Move to Node…**, and pick Research with **S** and
**Enter**. B leaves Ops and is present in Research; the view stays on Ops.
**Current** and a full Node cannot be chosen. Stop desktopd and repeat:
B stays, the menu closes and a System notice reports the failure.

### F-CARD-4

With windows hidden behind `+N`, open the grid. Right-click a tile and close
it from the menu. Select a tile with **D** and press **Shift + F10**: the
menu opens for that window. Close a window from another app while its menu
is open: the menu dismisses and a later **Enter** does nothing. Check that
a screen reader reads **Window actions: <title>** and each row.

## Contract changes

Private shell protocol version 36:

- Event `strip_card_menu` (window ID high/low, resting x, y, width,
  height, pinned, title, app ID). Titles already travel on this
  connection for `picker_row` and `window_list_row`. A zero window ID
  dismisses the menu when its window unmaps or leaves the active Node.
- Request `card_menu` (window ID high/low): asks for `strip_card_menu`
  for a `+N` tile; zero reports that the Panel closed its menu, which
  ends the card's held lift.
- Request `close_node_window` (window ID high/low): normal close for a
  mapped member of the active projection. `close_home_window` keeps its
  unassigned-only rule.
- Request `set_window_pin` (window ID high/low, pinned) with the checks of
  the **Meta + P** handler, emitting the existing pin events.

## Proposed criteria for existing goals

- [Move a window to another Node](../goals/manage-windows.md#move-a-window-to-another-node-in-one-gesture),
  new **G-WIN-BEAM-4 Menu**: from a card's menu, choose a Node by pointer or
  keyboard; the window moves there and the view stays. Proven by F-CARD-3.
  G-WIN-BEAM-3 Safe also covers it.
- [Find and reopen pinned windows](../goals/use-home-fleet.md#find-and-reopen-pinned-windows-on-home), extend
  **G-HOME-PIN-1**: the card menu toggles any window's pin without focusing it.
  Proven by F-CARD-2.
- [Connect to Nodes and choose a layout](../goals/use-home-fleet.md#connect-to-nodes-from-home-and-choose-a-layout), extend
  **G-HOME-VIEW-2**: a window can be closed from its card or `+N` tile without
  focusing it. Proven by F-CARD-1 and F-CARD-4.

[F-VIEW-5](view-node-layouts.md#f-view-5) currently expects a right-click
on a tray entry to open no toolbar. It would change to: it opens the card
menu for that member, not a group toolbar.

## Open decisions

- Whether **Move to Node…** lists destinations inside the menu (this draft)
  or reuses the paint-only Vector Strip with a keyboard choose mode.
- Whether a close whose app opens a confirmation dialog should reveal and
  focus that window so the prompt is visible. This draft does not.
- Whether to add a keyboard entry for the focused window's card menu
  outside the `+N` grid.
- Final label for **Pin to Home**; the Home flow calls these pins.
