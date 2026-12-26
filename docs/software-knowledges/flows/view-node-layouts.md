# Navigate Home and lay out a Node

Supports [Connect to Nodes from Home and choose a layout](../goals/use-home-fleet.md#connect-to-nodes-from-home-and-choose-a-layout).

Shell displays Nodes and requests explicit actions. desktopd resolves named
Nodes and membership, remembers the acknowledged mode for each Node in the
live session and publishes selection only after WM acknowledgment. WM owns
visibility, geometry, pointer hit testing and keyboard focus.

### F-VIEW-1

Leave Dev for Home. The [framed fleet](show-center-map.md) shows Dev and
Review. Click either ship to inspect and enter its Node. The view changes
with [Dock and slip](../system/center-map-ui.md#dock-and-slip). Unassigned
windows belong to Inbox and appear when Default Node is foregrounded.

Resize the output in Home and in a Node. Verify that the
[dock display](../system/home-panel.md#geometry) stays centered and each
wing fits its controls. Enter and leave the Node with motion enabled and
disabled. Toggle Node Telemetry and open or close several windows. Check
that the resting rail and its buttons stay in place through those changes.
In Home Settings, change **Panel gap**, save, then enter a Node. Check the
bottom clearance on both views, cancel a second edit, and restart to verify
the saved value. On Home, check that the fleet stays 16 logical px above
the rail and that clicks match the new frame.

### F-VIEW-2

Use three actual native windows in Dev. Flow is the initial layout. It puts
members on one non-wrapping strip in stable order, horizontal in landscape
and square outputs, vertical in portrait. The layout commands
`flow-horizontal` and `flow-vertical` override the axis for this Node's live
session independently; `flow` restores automatic orientation.

Wheel or touchpad scroll on empty workspace or window chrome steps focus
to the neighbouring window along the strip, without changing app size, and
slides it to the centre. Each wheel notch is one step; a touchpad swipe
along the strip is one step however far it travels, and a pause or a
reversal starts the next. At either end of the strip scrolling only
recentres the focused window. Wheel over app content remains app input.
If the parent delivers Alt+Tab, switch only within the active Node. A tap
returns to the previously used eligible window. Further Tab presses with
Alt held step through the captured recent order and project the selected
thumbnail above the carousel, without opening the `+N` grid. Shift reverses
the order. Escape or loss of parent keyboard focus cancels and restores
the carousel offset. Releasing Alt ends the projection and commits at most
one focus change. The app windows remain unchanged until commit.
The preview-tray `+N` button opens a separate grid of offscreen window
previews even if the parent intercepts Alt+Tab. Click a thumbnail to focus
that exact window. Commit in Flow centers the selected member without resizing it.
Clicking another Flow window or its preview uses the same transition. A new
focus, including a further wheel step, redirects from the current slide
position without easing in from rest. Longer moves have more time, while
short hops stay quick.
Reduced motion centers immediately. For an independent Float,
raise it without moving the strip.

When an app requests Minimize, WM hides its main window and keeps its
tray card, membership and geometry. The card shows a
[parked icon](../system/home-panel.md#minimized-windows) until the window is
restored. It leaves the Flow strip without leaving
a gap. In Stage, minimizing the active window shows the most recently
used non-minimized window, or leaves Stage empty. Click the preview or
commit Alt+Tab to restore it. Use the Minimize button on the Mothership
frame for a standalone window. Scale the window towards the tray when
minimizing and back from the tray when restoring. Respect reduced motion.
Alt+Tab can restore even the only window in a Node; cancel does not
restore it. This also applies to Default Node.

The [native frame](../system/window-frame.md) controls individual windows.
A float keeps its stable slot but occupies no strip space; returning it
reinserts it in current order. Float bounds are separate from Flow bounds.
Standalone Maximize restores the previous mode and bounds on toggle. With motion
enabled, the frame and app content scale together between their current
bounds and the workspace edge above the rail. A second click on the moving
Maximize/Restore control reverses from the drawn bounds. The app receives
pointer input again when its live frame returns. With reduced motion or an
unavailable capture, apply the final placement immediately. Changes do not
restart apps or change membership. Float or Return slides from the
current painted position to the destination when the positions differ.
If needed, request the final client size once; the slide only translates
the compositor scene. The older explicit Stack, all-
Float and Tiling modes remain compatible; Flow does not depend on Tiling.

When focus moves from a maximized strip member to a regular window, WM shows
a clickable preview in the visible part of the maximized window's Flow slot.
Click the preview to bring the window back at its maximized size. Clicking
changes focus without resizing either app. Panning moves the preview with its
slot. When the visible part is too small for the preview, or the maximized
window came from Float, use the preview tray or Alt+Tab.

Repeat Maximize and Restore in a named Node and Default Node at 100% and
150%. Try a strip window and a moved, resized Float. With a nonzero
Panel gap saved, check that Maximize takes the dock to the bottom of the
output and puts the frame against the rail. Restore or focus a regular
window and check that the saved gap returns. Repeat with a maximized group
member in Flow and Stage and check the outer group frame. With a client that
draws its own title bar, repeat using its Maximize and Restore controls.
Check reduced motion,
a second click during the transition, and a client that delays its resize.
Check the protocol trace for one final size request per toggle. Close or
minimize the window, change Node or layout, and resize the output during
motion. Verify that the captured frame clears and pointer input follows
the live frame.

Maximize A and select neighboring B from the tray. Check that A's preview
appears in its slot, hover keeps focus on B, and one click brings A back
maximized. Check that the click and release do not reach A and that neither
app receives a different size. Repeat in both Flow axes with Motion Off.
Pan A partly and fully offscreen and return by the tray. Minimize or close
A, switch to Stage, and leave the Node with its preview visible. Check that
its preview is dismissed and has no click target in each case.

### F-VIEW-3

Leave Dev, enter an empty Review and return to Dev. Review stays empty and
no hidden window receives input. Dev keeps its last mode; the WM restores
an eligible previous focus or leaves app focus clear.

### F-VIEW-4

Open three native Wayland windows and choose Stage in Node Panel
Settings. Click another preview. Check that both thumbnails keep their
slots and the focus marker follows the selected window. Scroll until a
thumbnail is fully clipped and verify that it appears in `+N`, including
when its window is presenting.

Tap Alt+Tab to switch. Start another gesture and press Tab repeatedly
with Alt held until the selection returns to the presenting window. Check
that its hologram uses its own tray thumbnail, with the app focus and size
held until commit. Release Alt on the presenting window to dismiss the
hologram without a Stage transition. Repeat with Shift to reverse, and
test that Escape and loss of parent keyboard focus restore the prior tray
position. Use a session that delivers Alt+Tab to the WM.

Check the [Stage layout](../system/node-stage.md) at 100% and 150% scale.
Capture the full viewport and matching tray crops for the switch and the
hologram. Repeat with Motion Off and a compact output. Close the focused
window and check that the next eligible window takes its place. Return to
Flow and check that the apps keep their Node membership, Flow sizes, and
order. Repeat in Default Node and check that each Node keeps its own layout.

### F-VIEW-5

On a wide output in Flow or Stage, drag a tray thumbnail onto a second
thumbnail. In Flow, you can also drag the frame's title rail on the desktop.
Show the thumbnail next to the pointer only for drags that start in the tray.
The potential group shows focus corners while the pointer rests on a valid
target. At 300 ms the corners brighten. Release to join, or leave the target
to cancel. A group accepts up to four windows. Use two columns, a large left
tile and two right tiles, or a 2×2 grid for two, three, or four members
respectively. Keep groups local to the Node and the compositor session.
Both layouts retain stored groups on compact outputs and present their
members individually.

A tiled group occupies one stop on the Flow strip or the main area on
Stage. Its members share an outline in the preview tray. Hover projects
the whole group. Alt+Tab selects an individual window for keyboard focus
and commits to its group as a unit. Flow centers the group when switching
to it. A focus change within the group leaves its tiles in place. Animate
the joining app in Flow using a preview and apply the final size when
needed. Respect reduced motion.

The Minimize beside the group's name, at the lower right of its frame, hides
the whole group and keeps its tray entry. Click a member in the tray or commit Alt+Tab to restore the group
with its splits. Groups stay with their Node across view changes and
minimize/restore. Drag the [ribs](#f-view-8) to adjust the splits.

A tiled member's Maximize control or Wayland maximize request fills the
interior of its group. Keep the group frame, its place in the layout, and
every member's tray entry. Hide the other members and the rib marks
without resizing the hidden apps. Restore, or select another member from
the tray or Alt+Tab, to show the saved splits. Focus outside the group keeps
its maximized state. Keep that state across Node and layout switches and
whole-group minimize. On a compact output, use the individual projection
until the group fits again.

Individual Minimize and Float are unavailable in a tiled group. Close
affects only that window. If one window remains, the WM dissolves
the group and treats the remaining window as standalone.

A group shares one metal hull with an opening for each member, a 6 px rib
between side-by-side members and no header of its own. The
[window frame](../system/window-frame.md#groups) owns its look. Keep client
content rectangular.

With real Wayland clients on Stage, join two thumbnails and check that
selecting either member moves focus without moving the tiles. Minimize from
the frame and restore from the tray. Right-click the tray entry and check
that it opens the [card menu](use-preview-card-actions.md) for that member,
not a group toolbar. Verify that a compact output shows one member
and that widening it restores the layout. Capture
the viewport and matching rib crops in Flow and Stage at 100% and 150%
scale. Check that the metal runs across members without a seam and that the
light follows the focused member.
Check the minimize hit target and measure the rib between members.
In each layout, adjust a split and maximize one member using its frame.
Check that the group stays in place, its Minimize remains usable, and the
other members keep their sizes and tray entries. Use Restore and check the
original split. Repeat using client maximize requests, then select a
different member from the tray or Alt+Tab. Minimize and restore the group,
switch layouts, and close the maximized member to check the surviving tiles.

### F-VIEW-6

Focus an app in a named Node or Default Node in Flow. For a standalone
window, press **Meta + Shift + Left/Right** in horizontal Flow or
**Meta + Shift + Up/Down** in vertical Flow. Each press swaps with the
adjacent standalone Flow stop. A group boundary or the end of the strip
stops the move. Minimized, floating and maximized windows are ineligible.
Holding a key makes one move. A shell overlay that owns keyboard focus
keeps control of its keys.

Inside a group with visible splits, **Meta + Shift + Arrow** swaps with a neighbor in
that screen direction within the same group. The group keeps its place
and its tile geometry. Each window takes its destination tile's bounds.
The preview tiles swap inside the shared tray outline. In compact Flow,
where group members appear as individual windows, use the Flow axis and
swap only adjacent windows with the same group membership.

The WM commits one order for the desktop and preview tray without changing
membership, app focus or Alt+Tab history. The Node keeps this order when
reopened or switched to Stage and back. Temporarily unmapped windows keep
their position. A closed or reassigned window leaves the order. New members
join at the end. The [Node Panel](../system/home-panel.md#node-panel) defines
the synchronized swap motion.

Use three native Wayland windows of different sizes in a disposable nested
session. Focus B and start with A, B, C. Move B toward C and verify A, C, B
on both surfaces and that typing still goes to B. Reverse while moving,
hold the arrow, try both ends and repeat in vertical Flow and Default Node.
Open another Node and return, switch to Stage and back, and temporarily unmap
and remap a member. Verify focus, order and membership in each case.

Group B and C beside standalone A. Attempt to swap A into the group and
try an arrow pointing outside the group from B or C. Verify that both
surfaces keep their order. Swap B and C within the group. Verify that the
group stays in place, the windows trade tiles on both surfaces, and focus
follows the same window. Repeat with group members shown individually in
compact Flow and verify that group boundaries still stop swaps.

Record the desktop and tray in one capture at 100% and 150% scale, with
matching detail crops before, during and after a standalone and a group
swap. Repeat with a clipped preview, reduced motion and a window closing
mid-swap. Check that clicks follow the visible frame or card during motion
and that `+N` counts only hidden cards. Use a Wayland trace to verify that
the handled arrow does not reach the app. A standalone swap sends no new
client sizes. Within a group, send a final size only when the destination
tile requires it. Animation frames send no size requests. Record native
hardware frame pacing separately using the
[render runbook](../../runbooks/render-performance.md).

### F-VIEW-7

Press **Meta + Tab** in a Node or from Home.
The WM handles the chord unless an exclusive shell interaction owns input.
The Shell shows the [Vector Strip](../system/shell-design.md#node-switcher)
without taking keyboard focus from the current view.

Shell freezes the session's recent Node order at the start of the gesture.
An acknowledged entry moves that Node to the front for the next gesture.
Unvisited Nodes appear afterward in name order. Empty and unnumbered named
Nodes are included, as is Default Node when enabled. Home also opens the switcher.

The first press highlights the next Node after the current one, or the
first available Node when starting outside a Node. Further Tab presses
step through the order and wrap. Hold **Shift** to step backward. Releasing the
final **Meta** key closes the strip and commits at most one Node
activation. Releasing on the current Node simply closes the strip.
**Esc** or keyboard focus leaving the session cancels the gesture.

The Vector Strip uses the [Systems board unfold](control-devices.md#f-dev-1)
anchored at its own center. The horizontal clip opens in 120 ms and reverses
in 140 ms. Cycling keeps the current reveal running. A quick reversal starts
at the currently painted width. Motion Off applies the final state immediately.
Commit and cancel take effect as the strip begins to fold away. The drag-to-Node
strip appears and disappears immediately so its drop targets stay in sync.

On commit, Shell uses the existing [Connect or Home transition](use-command-center.md#f-command-3)
to request the destination, and the WM plays
[Dock and slip](../system/center-map-ui.md#dock-and-slip). A new gesture may
start and commit while that motion runs. desktopd resolves it and publishes the
selection after WM applies it. The WM restores the eligible focus in the
destination as in [F-VIEW-3](#f-view-3). A missing destination or stale
connection prevents activation.

With real native Wayland apps in two Nodes, switch back and forth with
quick taps, cycle to an unnumbered or empty Node, and verify that input
reaches the destination only after commit. Cancel with Esc and by leaving
the nested window. Verify the original view and focus, and repeat from Home.
Commit a second switch before the first motion ends and verify that the last
destination owns the windows and the keyboard. Check the bare Meta tap and window Alt+Tab
separately. If the parent reserves Meta+Tab, use a parent that delivers the
chord. Record a full viewport and matching strip crop at 100% and 150%.
Check intermediate frames on open and close, a rapid close and reopen, and a
repeat with Motion Off.
Check physical input separately in the
[native developer session](use-native-dev-session.md).

### F-VIEW-8

Drag the bottom-right corner of a standalone [window frame](../system/window-frame.md)
on the Flow strip or in Stage. The WM draws the proposed bounds while the app
keeps its current size. Release to apply a changed size and send one final
size to the app. Press **Esc** to discard the preview and keep the current size.

Flow keeps the window in its slot and reflows the strip in the same order
when the drag commits, then centers the viewport on the focused window.
Stage keeps the window in its work area. The proposed bounds grow from the
window's current top-left corner and give way inward at the work-area edge.
On release the window glides from those bounds back to the center over
350 ms on the same window spring as minimize and restore; with motion off
it re-centers at once. Each window keeps its Flow and
Stage sizes separately for the session.

At 100% and 150% scale, capture a real Wayland app before, during and after
the drag in each layout. Grow, shrink, and change the two axes in opposite
directions. Check that the stripes follow only the added and removed areas.
In the Wayland trace, verify that the requested size stays fixed through motion
and changes once after release. Check that the app redraws at the final size.
Repeat with a canceled drag and a release at the
original size. In horizontal and vertical Flow, pan the strip off center,
resize the focused window, and verify that it returns to center on release
with its neighbors in the same order. In Stage,
check the work-area limit and that only the active window presents. Switch
between layouts and verify that each size is restored.

In a tiled group, drag the rib between columns left or right to
redistribute width. With three windows, the rib between rows adjusts the two
stacked tiles on the right. With four, it adjusts both rows together. The
WM keeps the group in place and limits each split to its existing range
and tile size constraints. Show stripes between the old and proposed
divider. On release, apply the split to the group and send a final size to
each app whose tile changed. **Esc** discards the preview. Flow, Stage and
the preview tray use the same saved splits.

Verify both ribs in Flow and Stage at 100% and 150%. Test two, three,
and four members. Check that the rib stays at 6 logical pixels and the
drag changes only one axis. Verify that keyboard focus stays on the same
member and only affected clients receive a size after release. Repeat with
a canceled drag and a release back at the original divider. Switch layouts
and verify that the tray and tiled group reflect the saved split.

### F-VIEW-9

When a new app window maps and first appears in the active Flow or Stage
Node, the WM reveals its frame and live pixels with a centered horizontal
clip over 120 ms. When a visible window unmaps, retain its last drawable
frame and reverse the clip over 140 ms, starting at the painted width if
it was still opening. Send the app's close request on the usual input
path and hand off focus as soon as it unmaps. The retained image has no
input surface. In Stage, reveal the next presentation after the outgoing
standalone image finishes. Closing one member of a visible Stage group
applies the new tiling immediately.

Motion Off, a Node switch, and an unavailable capture settle immediately.
The clip changes only painting and pointer coverage. Layout owns all
client sizes. See the [approved preview](../system/node-window-motion-preview.html).

Open and close native Wayland clients in Flow and Stage at 100% and 150%.
Use the frame Close control, **Meta + Q**, and the client's own close action.
Observe that the app pixels keep their scale and the window folds inward
from both sides. Confirm keyboard focus moves to an eligible window at
unmap and the next Stage presentation appears only after the clip clears.
Repeat with motion disabled and while switching away during a clip.

### F-VIEW-10

An app that draws its own header inside a [bezel-only frame](../system/window-frame.md#app-decorations)
can start a move or resize from that header. A Float window follows the
drag as it does from a Mothership header and stays where it is released.
A resize from the lower or right edge grows or shrinks it from its
lower-right corner; other edges are ignored. Tiled Flow, Stage, maximized
and group windows ignore the request and keep their layout. The app
receives the pointer again after release.

In a private test session, drag a libadwaita window by its header while it
floats in Flow, then while tiled, in Stage, and as a group member. Verify in
the Wayland trace that only the Float drag changes placement and that no
pointer button stays pressed for the app after release. Press **Esc** during
a Float drag and check that the drag ends and the app takes input again.
