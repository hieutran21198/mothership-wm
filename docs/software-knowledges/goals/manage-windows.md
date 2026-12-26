# Manage windows across Nodes

The desktop user needs to find, move, watch and arrange windows across Nodes
and displays without losing their place.

## Success criteria

| ID | Criterion | Proven by |
| --- | --- | --- |
| G-WIN-COMMAND-1 | Create a named empty Node without selecting it. Attach an exact window from Home or another Node. | [F-COMMAND-1](../flows/use-command-center.md#f-command-1) |
| G-WIN-COMMAND-2 | Moving the focused window out of the selected Node keeps that Node open and sends the next key to a remaining visible window, or clears focus if none remains. | [F-COMMAND-2](../flows/use-command-center.md#f-command-2) |
| G-WIN-COMMAND-3 | Connect and Home explicitly switch views and leave existing clients and their contents intact. | [F-COMMAND-3](../flows/use-command-center.md#f-command-3) |
| G-WIN-COMMAND-4 | Remove an unused user-created Node, or move its windows to Default Node before removing it. Do not disrupt an attached agent manager. | [F-COMMAND-4](../flows/use-command-center.md#f-command-4), [F-COMMAND-5](../flows/use-command-center.md#f-command-5), [F-COMMAND-6](../flows/use-command-center.md#f-command-6) |
| G-WIN-COMMAND-5 | Rename a user-created Node from Home and keep its live windows, shortcut, layout and loadout. The new name survives a restart. | [F-COMMAND-7](../flows/use-command-center.md#f-command-7) |
| G-WIN-COMMAND-6 | Discover and run the commands available in the current view. Choose an exact window when multiple windows share a title. | [F-COMMAND-8](../flows/use-command-center.md#f-command-8), [F-COMMAND-9](../flows/use-command-center.md#f-command-9) |
| G-WIN-SCAN-1 | **Search.** `windows <query>` in Slash lists live mapped windows from every Node and Inbox whose title, app name or app ID matches, labelled with the Node. | [F-SCAN-1](../flows/search-windows.md#f-scan-1) |
| G-WIN-SCAN-2 | **Go.** Enter connects to that window's Node and gives that exact window keyboard focus. | [F-SCAN-2](../flows/search-windows.md#f-scan-2) |
| G-WIN-SCAN-3 | **Stale.** A window that closes or moves after the list was taken produces a clear error or the new Node, never focus on a different window. | [F-SCAN-3](../flows/search-windows.md#f-scan-3) |
| G-WIN-SCAN-4 | **Private.** Window titles stay on the WM–Panel Wayland path. They are not sent to desktopd or logged, and are saved only as title text the user keeps in a [float rule](#float-chosen-windows-automatically). | [F-SCAN-1](../flows/search-windows.md#f-scan-1) |
| G-WIN-BEAM-1 | **Drag.** Dragging a preview card up out of the Node Panel shows the Node targets. Dropping on one moves that exact window there without changing the current view. | [F-BEAM-1](../flows/tractor-beam-window.md#f-beam-1) |
| G-WIN-BEAM-2 | **Keys.** **Meta + Shift + 1–9** moves the focused window to the matching numbered Node. **1** returns it to Inbox. | [F-BEAM-2](../flows/tractor-beam-window.md#f-beam-2) |
| G-WIN-BEAM-3 | **Safe.** Cancel, a full Node or a failed assign leaves the window where it was, focused as before. | [F-BEAM-3](../flows/tractor-beam-window.md#f-beam-3) |
| G-WIN-ATTN-1 | **Mark.** A window in the current Node that asks for attention without receiving focus shows a steady amber corner mark on its preview card. Focus stays where it was. | [F-ATTN-1](../flows/mark-window-attention.md#f-attn-1) |
| G-WIN-ATTN-2 | **Hidden.** When the marked window has no visible card, `+N` carries the mark and its accessible description says how many hidden windows need attention. The mark also appears on that window's tile in the `+N` grid. | [F-ATTN-2](../flows/mark-window-attention.md#f-attn-2) |
| G-WIN-ATTN-3 | **Calm.** The mark arrives with one pulse and then holds still. Nothing loops, rotates or moves the lane. Motion Off shows only the steady mark. | [F-ATTN-1](../flows/mark-window-attention.md#f-attn-1), [F-ATTN-4](../flows/mark-window-attention.md#f-attn-4) |
| G-WIN-ATTN-4 | **Clear.** Focusing the window by any path clears its mark. Closing it removes the mark. Moving it to another Node or changing layout keeps the mark. | [F-ATTN-3](../flows/mark-window-attention.md#f-attn-3) |
| G-WIN-ATTN-5 | **Source.** Only an activation request or a notification that resolves to exactly that window marks it. Ambiguous senders and Mothership notices mark nothing. | [F-ATTN-4](../flows/mark-window-attention.md#f-attn-4) |
| G-WIN-PIP-1 | **Playback.** Opening PiP shows the live player above Flow or Stage. Its controls respond without taking keyboard focus from the working app. | [F-PIP-1](../flows/use-picture-in-picture.md#f-pip-1) |
| G-WIN-PIP-2 | **Home.** The same player remains interactive inside the lower-right corner of the Home map. Leaving Home restores its Node corner and size. | [F-PIP-2](../flows/use-picture-in-picture.md#f-pip-2) |
| G-WIN-PIP-3 | **Placement.** Dragging the frame in a Node snaps it to a corner. Resizing preserves the player's aspect ratio. Motion Off uses the final placement immediately. | [F-PIP-3](../flows/use-picture-in-picture.md#f-pip-3) |
| G-WIN-PIP-4 | **Dismissal.** Close removes the player and its input target. Return to source opens the originating app. | [F-PIP-4](../flows/use-picture-in-picture.md#f-pip-4) |
| G-WIN-STN-1 | **Every output.** Each connected output becomes a station at its saved position, scale and mode, and the pointer crosses between them along their shared edges. The first output, or the one the user chose, is the Bridge. | [F-STN-1](../flows/use-bridge-stations.md#f-stn-1) |
| G-WIN-STN-2 | **One Node, one station.** A station shows at most one Node and a Node is shown on at most one station. Entering a Node that another station shows moves focus to that station; it never duplicates or steals the Node. | [F-STN-2](../flows/use-bridge-stations.md#f-stn-2) |
| G-WIN-STN-3 | **Move a Node.** Meta + Ctrl + ← / → sends the current Node to the neighbouring station. On Home, dropping a ship on a station's berth opens that Node there. Window membership and the Node layout do not change. | [F-STN-3](../flows/use-bridge-stations.md#f-stn-3) |
| G-WIN-STN-4 | **Station rail.** Each station with a Node has its own Node Panel for that Node. A dark station shows the wallpaper and a **berth plaque** with its name, display model and how to send a Node there. On Home, every station is a **berth** on the matching edge of the fleet frame showing the ship it holds; that ship's tag carries the station's short name. | [F-STN-4](../flows/use-bridge-stations.md#f-stn-4) |
| G-WIN-STN-5 | **Hotplug.** Unplugging a station returns its Node to the fleet (not shown, windows kept) and moves keyboard focus to the Bridge. Unplugging the Bridge makes the leftmost remaining station the Bridge and moves Home there. Plugging a known display restores its arrangement. | [F-STN-5](../flows/use-bridge-stations.md#f-stn-5) |
| G-WIN-STN-6 | **Arrange.** A **Displays** module on the Systems board arranges stations, sets scale and mode, chooses the Bridge and keeps the result per set of displays. A change that loses the picture reverts after 15 s unless confirmed. **Identify** shows each station's name large on its own display for 3 s. | [F-STN-6](../flows/use-bridge-stations.md#f-stn-6) |
| G-WIN-DROP-1 | **Drag.** Dragging data from one visible app window and releasing over another delivers it as the target app expects. Escape or a release over shell space cancels without a drop. | [F-DROP-1](../flows/drop-onto-preview-card.md#f-drop-1) |
| G-WIN-DROP-2 | **Reveal.** Holding the drag over a preview card for about 600 ms shows and focuses that window as a click would, while the drag continues. Moving on earlier does nothing. | [F-DROP-2](../flows/drop-onto-preview-card.md#f-drop-2) |
| G-WIN-RULE-1 | **Pick.** In a Node, **Pick window** in Window Rules lets the user click one app window. The draft rule fills in that window's app ID and title. Escape or a click outside an app window cancels and changes nothing. | [F-RULE-1](../flows/float-windows-by-rule.md#f-rule-1) |
| G-WIN-RULE-2 | **Edit.** The user can add, change and remove rules by hand: an app ID and a title condition (Any, Contains, Starts with or Is). Save keeps the rules for the next session; Cancel or Escape discards the draft. | [F-RULE-2](../flows/float-windows-by-rule.md#f-rule-2) |
| G-WIN-RULE-3 | **Float on open.** A window whose app ID and title match a saved rule when it opens floats in Flow at its requested size. Windows open before the save keep their placement, except the picked window, which floats on Save. | [F-RULE-1](../flows/float-windows-by-rule.md#f-rule-1), [F-RULE-3](../flows/float-windows-by-rule.md#f-rule-3) |
| G-WIN-RULE-4 | **Still yours.** A rule only chooses the starting placement. Return, Maximize and Close work as for any Float, and a later title change never floats or returns a window. | [F-RULE-3](../flows/float-windows-by-rule.md#f-rule-3) |
| G-WIN-RULE-5 | **Private.** Rules travel only between the Panel and the WM. desktopd, logs and notices never receive a rule's title text. | [F-RULE-2](../flows/float-windows-by-rule.md#f-rule-2) |
| G-WIN-DROP-3 | **Safe.** The Panel never receives the drop. Cancelling after a reveal leaves the revealed window focused with no data delivered and no app resized. | [F-DROP-3](../flows/drop-onto-preview-card.md#f-drop-3) |
| G-WIN-TABS-1 | **Gather.** With **Group windows by app** on, windows of one app in a Node share one frame and one tray card with their count. A new window opens as a tab without moving or resizing the frame. | [F-TABS-1](../flows/group-app-windows-as-tabs.md#f-tabs-1), [F-TABS-4](../flows/group-app-windows-as-tabs.md#f-tabs-4) |
| G-WIN-TABS-2 | **Reach.** A click, the tab keys, Alt + Tab or window search opens any tab with keyboard focus. A hidden tab that needs attention is marked on its plate and on the tray card. | [F-TABS-2](../flows/group-app-windows-as-tabs.md#f-tabs-2), [F-TABS-6](../flows/group-app-windows-as-tabs.md#f-tabs-6) |
| G-WIN-TABS-3 | **Separate.** A tab dragged off its frame, or separated with a key, keeps its own frame until the user joins it again. | [F-TABS-3](../flows/group-app-windows-as-tabs.md#f-tabs-3) |
| G-WIN-TABS-4 | **One switch.** One setting covers every app, is off by default and applies on Save. Turning it off gives every window its own frame again. | [F-TABS-5](../flows/group-app-windows-as-tabs.md#f-tabs-5) |

## Flows

- [Create a Node, move a window and Connect](../flows/use-command-center.md).
- [Search windows and connect to one](../flows/search-windows.md).
- [Tractor-beam a window to another Node](../flows/tractor-beam-window.md).
- [Mark windows that need attention in the preview lane](../flows/mark-window-attention.md).
- [Use picture-in-picture across Nodes and Home](../flows/use-picture-in-picture.md).
- [Use bridge stations](../flows/use-bridge-stations.md).
- [Drop onto a window through its preview card](../flows/drop-onto-preview-card.md).
- [Act on a window from its preview card](../flows/use-preview-card-actions.md).
- [Float windows by rule](../flows/float-windows-by-rule.md).
- [Group an app's windows as tabs](../flows/group-app-windows-as-tabs.md).

## Organize open windows from Slash

Tracking: [GitHub issue #6](https://github.com/hieutran21198/mothership-wm/issues/6).

A person can create Nodes, move individual live windows and switch views
from Slash and the shell's own controls without using a terminal. The
[interaction model](../system/interaction-model.md) owns the keys and words.

A Node is presented as a named [Domain](../artifacts/domain.md). No map,
preview, animation, new layout, launcher, agent or persistence.

## Find any open window by name

The desktop user needs to reach a window without remembering which Node
holds it, because Nodes hide their windows and a session can hold dozens.

## Move a window to another Node in one gesture

The desktop user needs to send a window to the Node where it belongs while
looking at it, because the Command Center form asks for a Window ID and a
destination and breaks the flow of work.

Dragging from the Center Map Node Detail is a later slice.

## Notice which window in a Node needs attention

The desktop user working in a Node needs to see which of its windows asked
for attention, because an app that cannot take focus (a terminal bell, a
chat message, a finished build) otherwise goes unnoticed in the preview
lane or behind `+N`, and finding it means opening each window.

## Keep a picture-in-picture player visible while changing views

A user can keep one live app-owned picture-in-picture player in sight while working across Nodes and using Home.

## Work across several displays as bridge stations

**Proposed** 2026-12-02, not approved. See the [Main desktop gaps
preview](../system/main-desktop-gaps-preview.html#stations) and [Bridge
stations](../../architecture/bridge-stations.md).

The desktop user with a laptop and one or two monitors needs each display to
show its own Node and to move a Node between displays, because the native
session publishes only the first DRM output today
([Use Mothership Dev](../flows/use-native-dev-session.md)) and a primary
desktop must use every attached display.

**Bridge** is the station that holds Home and the Home dock. Every other
output is a **station** that shows one Node or stands dark.

Not in scope: mirroring, a Home map spanning several outputs, per-station
wallpapers, and multiple outputs in the nested session (the parent desktop
owns its own displays).

## Float chosen windows automatically

**Approved** 2026-12-09 by the owner, implemented 2026-12-09; native
acceptance pending. The owner chose matching by app ID plus title text,
and a Window Rules pane with a pointer picker. Design:
[Window Rules preview](../system/window-rules-preview.html).

The desktop user needs some windows, such as the Meet popup in Brave, to
open floating, because Flow tiles every new window and Float is a manual
action that is lost when the window closes.

Rules only float. They do not pin, move to another Node, maximize or set a
size. A rule applies when the window opens. Stage ignores it until the
Node returns to Flow, as it ignores any Float. The title text a user saves
is the one exception to [G-WIN-SCAN-4](#success-criteria).

## Keep one app's windows together

**Approved** 2026-12-26 by the owner, implemented the same day; native
acceptance pending. The owner chose one switch for all apps over a choice per
app. Design: [tab concept](../system/window-frame-tabs-preview.html), style C.

The desktop user with several windows of one app, such as two browser windows,
needs them to take one place in the Node, because each extra frame pushes the
other apps further along the strip.

Tabs hold windows of the same app only. They do not mix apps, save across
sessions or control the app's own tabs.

## Drop dragged data into any window in the Node

**Parked** by the owner 2026-11-30; not scheduled.

The desktop user dragging a file or text from one app needs to drop it into
another window of the same Node, including one that is scrolled away,
behind Stage or minimized, because releasing the drag to switch windows
loses it and Alt+Tab is not available mid-drag.
