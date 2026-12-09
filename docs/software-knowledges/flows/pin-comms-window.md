# Pin windows to the Home fleet

Supports [Find and reopen pinned windows on Home](../goals/use-home-fleet.md#find-and-reopen-pinned-windows-on-home).
The [Home fleet UI contract](../system/center-map-ui.md#pinned-window-previews)
owns preview placement and appearance.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Pin | WM | **Meta + P** in a named Node or the Default Node toggles the focused window's pin. The WM keeps pins in order by session window ID. The amber mark on the [window frame](../system/window-frame.md) follows pin membership. |
| Announce | WM → Panel | On addition, Panel logs one Node · System **Window pinned** notice with the app and title and the unpin shortcut. Toast delivery follows [Show notifications](show-notifications.md) and [Silent running](run-silent.md). Removing, moving or replaying a pin is silent. |
| Place | Panel → WM | On settled Home, Panel combines WM pin membership with the current desktopd window assignment and places the newest mapped pins by their ship. Inbox pins belong to Mothership when Default Node is enabled. A move updates the source ship. A temporarily unmapped window keeps its pin and returns to the layout when it maps again. |
| Draw | WM | In each visible tile, fit the app's existing buffer at its source aspect ratio and retain client size. Show a neutral placeholder if the buffer is unavailable. Continue frame callbacks for hidden app surfaces only while their tile is drawn. Retire previews on leaving Home and during radar, arcade, screenshot, Connect relay and workspace reveal. |
| Activate | WM → Panel → desktopd → WM | A short click on a visible tile starts [Connect to a window](search-windows.md#connect-to-a-window). The WM switches to the window's current Node and focuses that exact window. The tile consumes the click and keeps the pin. |
| Release | WM | Press **Meta + P** again while the pinned window is focused. Closing the window also removes its pin. Ending the session clears every pin. |

### F-PIN-1

Open windows in two named Nodes and Inbox, including a window with changing
content. Pin a subset, then return to Home. Only pinned windows have pin tiles. Home window markers follow the [docking flow](use-home-inbox.md).
Each tile appears beside the current source ship. Toggle Default Node off
and verify that Mothership only serves as the route origin. Enable it and
verify that the Inbox pins return. Compare app configure sizes and frame
callbacks before pinning, while the previews are shown and when entering
the workspace of a different Node. Every preview disappears on entering a
Node, including the corner area previously used by the stack.

### F-PIN-2

Pin two windows with the same app ID in a Node. Focus one, return Home, then
click the other preview and type. The clicked window receives the next key.
Return Home and start a drag on the preview. Releasing after a drag does not
open a Node. Reassign the pinned window to another Node, then return Home.
The tile follows the new ship. Click it and confirm that the destination and
keyboard target follow the current assignment.

### F-PIN-3

At 100% and 150% output scale, capture the full Home fleet and a matching crop
of one ship's preview row and Detail. Pin at least four windows in one Node,
then resize to a compact output. Check the 45° cuts, amber marks, gaps, and
clearance from Detail, fleet labels, the guide and the frame. Check that
`+N` counts only additional mapped pins in that Node, that it does not open
a view, and that the hidden previews receive no extra frame callbacks.
Open a shell overlay over a tile and verify that the overlay owns that
click. Verify that the tiles disappear during screenshot, arcade and
workspace transitions and return on settled Home.

### F-PIN-4

Pin two framed windows in one Node and switch focus between them. The amber
stripes remain on both windows while the focus dashes follow focus. Check
that each addition logs one **Window pinned** notice. Unpin one window with
**Meta + P** and close the other. Their tiles disappear individually and
unpinning adds no notice. Temporarily unmap and remap another pinned window
and confirm it regains its place in pin order. Restart the session and check
that pins are cleared.

## Contract

- On the watched private shell connection at version 31, `pin_map_window`
  sends the session window ID and pin state. The WM replays current members
  oldest first when Panel starts watching. Replays are independent of
  `pin_stack_added`, which reports the ID, title and app ID once per addition.
- Panel sends a complete replacement with `set_pin_map_layout`. Each of up
  to 96 entries contains the high and low 32 bits of the window ID followed
  by its logical x, y, width and height. An empty layout removes all tiles.
  The WM draws only eligible pinned windows from this layout.
- A tile click sends `pin_activate`. Panel resolves it with the existing
  `focus.window` operation. Window pixels and the tile's pointer handling
  stay in the WM. The old corner stack geometry events are retired.
