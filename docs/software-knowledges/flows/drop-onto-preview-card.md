# Drop onto a window through its preview card

**Status:** Parked by the owner 2026-11-30; not scheduled.
Supports [Drop dragged data into any window in the Node](../goals/manage-windows.md#drop-dragged-data-into-any-window-in-the-node).
Surface: the [Node Panel preview lane](../system/home-panel.md#node-panel).

Trigger and preconditions: an app in the active named Node or Default Node
starts a Wayland drag (`wl_data_device.start_drag`) with the pointer.
Participants and outcome: the source app, the WM and the target app. The
Panel takes no part. Hovering a card reveals and focuses its window so the
user can carry the drag into it and drop.
Local transaction or state change: the drag, the dwell timer, the reveal
and the focus change are WM state. Data passes directly between the apps
through the Wayland data device. No pointer position or drag data goes to
the Panel or desktopd.
Failure and recovery: Escape, a release over the rail or empty shell
space, the source cancelling or the target unmapping ends the drag with no
drop. A reveal that already happened stays as a normal focus change.

## Prerequisite: the WM does not accept drags today

The WM creates the data device manager and accepts clipboard selection
only (`apps/wm/nested-seat.c` listens for `request_set_selection`, not
`request_start_drag`). wlroots leaves starting a drag to the compositor
(`wlr_seat_start_pointer_drag`), and the seat notes that cross-window drags
are out of scope. So app-to-app drag and drop most likely does not start
in the nested session yet; confirm with a Wayland trace. Step **Accept**
below is that prerequisite.

The lane cannot use the Panel's hover reports during a drag: the Panel's
GTK lane receives no ordinary motion while a drag holds the pointer.
The WM already knows the lane bounds and each card's painted box, so it
hit-tests the lane itself.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Accept | App → WM | The WM validates the press serial and starts a pointer drag. It draws the app's drag icon above the scene at the pointer and routes enter, motion and leave to the app window under the pointer. Shell surfaces are never drop targets. |
| Hover | WM | When the pointer is over the lane, the WM hit-tests the painted cards with its own pointer position and shows the normal hover preview for the card under it. Wheel over the lane scrolls it as usual. `+N`, the rail and its buttons do not react. |
| Dwell | WM | After the pointer rests on the same card for about 600 ms, the WM focuses that window as a card click would: Flow slides it into view, Stage presents it, a minimized window restores, a group member focuses its group. The focus marker moves with its normal crossfade. Leaving the card earlier resets the timer. A card that is already focused does nothing. |
| Carry | User → WM | The user moves the drag up out of the lane into the revealed window. The WM gives the drag focus to the window under the pointer; the target app shows its own drop feedback. |
| Drop | App → App | Releasing over an app window that accepted the offer completes the transfer through the data device. The WM changes no size or membership. |
| Cancel | WM | Escape, a release over the lane, rail or shell space, or source cancellation ends the drag with no drop and clears the drag icon. Focus stays on the last revealed window. |

### F-DROP-1

In Ops, place a file manager and a text editor side by side in Flow. Drag
a file from the file manager onto the editor and release: the editor
receives it. Start another drag and press **Escape**: nothing is dropped
and the source app sees a cancel. Release a drag over the rail: no drop
and the Panel shows nothing new.

### F-DROP-2

In Ops with five windows, scroll the editor out of view. Drag a file from
the file manager over the editor's card and hold: after about 600 ms the
strip slides the editor into view and its card shows the focus marker.
Move up into the editor and release: the file drops there. Repeat in Stage
and with the editor minimized. Pass over two cards quickly: neither
reveals. Repeat with Motion Off: the reveal is immediate at 600 ms.

### F-DROP-3

Reveal a window through its card, then press **Escape**: the revealed
window stays focused and receives no data. Close the target app during the
dwell: no reveal happens and the drag continues. Check the Wayland trace:
the Panel surface receives no data-device enter or drop, and no app
receives a new size from the reveal beyond the normal Flow or Stage rules.

## Open decisions

- Whether app-to-app drag and drop (step **Accept**) is approved as part of
  this feature or as its own slice first.
- Whether the dwell shows a one-shot progress cue on the card or relies on
  the hover preview alone (this draft).
- Whether hovering `+N` during a drag should open the grid; this draft
  leaves it inert. Drags from the host desktop into the nested session are
  out of scope.
