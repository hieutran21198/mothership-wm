# Search windows and connect to one

**Status:** implemented 2026-11-27; owner accepted in a native Mothership Dev session (candidate `build-96C5L99n`) on 2026-11-27.
Supports [Find any open window by name](../goals/manage-windows.md#find-any-open-window-by-name).
Design: [Fleet Ops preview, scene 5](../system/fleet-ops-preview.html).

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Open | Panel | Completing the `windows` module in [Slash](../system/home-panel.md#slash-palette) on Home or with **Meta + /** in a Node requests one window list. Unlike Node-scoped commands, it covers the whole session. |
| List | WM → Panel | `window_list` (private shell protocol v27) returns one `window_list_row` per live mapped toplevel: session window ID, title and app ID, then `window_list_end`. No pixels are sent. An older WM shows **Window search needs a newer Mothership compositor.** |
| Join | Panel | Join rows with the desktopd snapshot for membership; drop windows desktopd does not list as mapped. List windows in named Nodes. Unassigned windows are available through [Home markers](use-home-inbox.md). Order by Node recency (the [switcher order](view-node-layouts.md#f-view-7)), unvisited Nodes by name, then by title. |
| Filter | Panel | Case-insensitive substring match on title, app name and app ID. Prefix matches rank first. Show app icon, one-line title and Node label with its number key. Show **No matching windows** when empty. |
| Connect | Panel → desktopd → WM | Enter sends [Connect to a window](#connect-to-a-window) with the session and window ID. Close Slash after the acknowledged selection. |

## Connect to a window

The [Home fleet's pinned previews](pin-comms-window.md) also use this step.
The caller sends [`focus.window`](../../architecture/desktopd-client-ipc.md)
with the session and window ID. desktopd resolves the window's current
Domain at execution, under the same lock as the selection, so a moved
window takes the caller to its new Node. Inbox windows must be docked before opening. The WM receives
`node_window` with the target, ranks it first before projecting and
makes it the keyboard target when it is mapped and eligible
([WIN-2](../artifacts/window.md)); a minimized target is restored through
the normal preview focus path. Otherwise it follows the normal focus
restore. A stale session or closed window is rejected with `stale_session`
or `unknown_window`; the view does not change. The WM advertises this with
`ready_home_markers`.

### F-SCAN-1

Open three windows in two Nodes and one in Inbox, with two sharing an app
ID. Type `windows` then part of one title. Matching rows show the right
Node labels; the duplicate app ID windows appear separately by title.
Trace desktopd's socket traffic and panel logs: no title appears.

### F-SCAN-2

From Home, select a window in a hidden Node and press Enter. The Node
opens and the chosen window, not its last focused sibling, receives the
next key. Repeat from inside another Node with **Meta + /**. Use Home to dock
an unassigned window before opening it.

### F-SCAN-3

Open the list, then close the target window from another view and press
Enter: Slash shows **Window closed** and stays open with the query intact.
Move the target to another Node instead: Enter opens the new Node.

## Decisions

- Module name `windows`, matching the existing noun modules.
