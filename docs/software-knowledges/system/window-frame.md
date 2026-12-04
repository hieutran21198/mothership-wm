# Flow window frame

Use the approved analog **Open Corners** variant for individual Flow and
Stage frames. Draw the chrome around the client surface and leave app artwork
to the client. See the [shell design system](shell-design.md) for the analog
material.

- Show four short 45° corner marks over a dark translucent bezel. For the
  focused app, brighten and thicken the corners and add short cyan dashes along the
  straight edges. Center the dashes on each edge and leave a gap at each
  corner arm. Focus keeps the frame geometry and app size fixed. Group
  members use shorter, quieter marks so the group shell stays legible.
- Blur the live scene behind standalone bezels. Group members use clear
  bezels over the shared Group blur. Keep the client area and frame ink sharp.
- Mark each pinned window with short amber 45° stripes inset along the
  upper-left header edge. Keep the mark visible across focus changes and
  clear it when that window is unpinned. See the
  [window pin flow](../flows/pin-comms-window.md).
- Left-align the title on the flat header. Ellipsize it before the action
  icons. Do not draw placeholder agent badges.
- Reuse the existing **Float**, **Maximize/Restore**, **Minimize** and
  **Close** actions where the current layout supports them. Keep the
  header controls flat and keep their hit areas clear of the app.
  Float changes only this window's placement. Maximize overrides placement
  until Restore. Close sends the native app close request. The WM owns
  chrome hit targets; app areas keep their ordinary pointer events.
  Tiled members show **Maximize/Restore** and **Close**. The maximized member
  takes the interior below the Group header, with the same frame padding
  as a tile. The outer group frame meets the rail while that member is focused.
- In a named Node or Default Node, **Meta + Q** requests the same close
  for the keyboard-focused window. Do not force-kill the app, close its
  other windows, or handle the shortcut while an overlay owns focus.
  A held key sends one request.
- Give every frame a flat footer band that mirrors the header separator.
  Only the keyboard-focused frame lists its window chords there, left-aligned:
  **Meta + Q Close** (with the configured close key), **Meta + P Pin**, and
  **Meta + Shift + Arrows Move** while the window can reorder in Flow. Use
  the shell guide keycaps (17px chamfered cap, 10px semibold Chakra Petch
  chord, plain action label after it), as in the notification and Mission
  Log guides. Center the caps between the footer separator and the outline
  with even clearance. Unfocused frames keep the same empty footer, so focus never resizes
  an app. When the footer is too narrow, drop whole instructions from the
  end instead of truncating a key. Keep the resize corner clear.
- Use the bottom-right bezel as the resize target for standalone Flow and
  Stage windows. Draw four thin projected corners at the proposed bounds during
  the [resize gesture](../flows/view-node-layouts.md#f-view-8). Use subtle,
  translucent diagonal stripes across the area added or removed, measured
  from the bounds at the start of the drag. Leave the shared area clear.
- Mark each resizable group divider with three small cyan dots along the
  gutter. Center the column grip in the upper segment of a 2×2 grid so
  it clears the row grip. The hit area stays clear of client content.
  Show the [split preview](../flows/view-node-layouts.md#f-view-8)
  as stripes across the space between the old and proposed divider.
- Keep four logical pixels of frame-owned padding between the chrome
  and client content on every edge. Use the resulting inner rectangle
  for the client's requested size, placement and clip, including during
  Maximize and Restore. The separator and controls never paint over
  the client area or intercept input inside it.
- Retain the frame separately from app pixels. Crop it with the workspace
  reveal; do not resize the app for animation frames. Geometry is logical
  and chrome is rasterized at the output scale. Client-drawn UI stays intact.
- Show a compact preview card in the visible Flow slot of an unfocused
  maximized strip member. Use a muted chamfered outline, a thumbnail fitted
  inside its recess, then the window title and **Return to maximized**.
  Brighten only the outline on hover. The whole painted card is clickable.
  Keep it below live windows and inside its slot and the work area above
  the rail. A missing thumbnail keeps the title and action available.


Under the machined finish the group has a recessed dark well and each member has an opaque rim and title bar. Focus changes the title surface and lettering and adds the inlaid corner and edge marks. The frame is drawn from geometry, so its cuts and edges keep their logical size at every window size and output scale. [Shell design](shell-design.md#theme-ownership)

## Picture-in-picture frame

Use the compact Open Corners bezel from the [PiP preview](pip-preview.html).
Keep app artwork and playback controls inside the frame. The title strip
has Close and, when the origin is available, Return to source. In Nodes,
the title is a move handle and the inner lower corner holds the resize grip.
Home uses a fixed frame with the same client controls. Follow the
[picture-in-picture flow](../flows/use-picture-in-picture.md) for review.

## Review

1. Capture at least two real native clients in one Flow Node, one focused
   and one unfocused. Switch focus and compare both frames at matched zoom.
   Verify that the brighter 45° corners and separated edge dashes follow
   the focused app. Check title position, flat controls and clearance at
   100% and 150%. In a group, check that the dashes identify the focused member.
2. Record each client's actual configure sizes. Scroll the strip and use
   Next or nested Alt+Tab; these actions may translate the strip or raise
   Float, but must not send new sizes or leak the shortcut to the app.
3. Float one window, move and resize it, attach or close another window,
   then return the float. Check live membership, its original order,
   absence of a slot gap, unwrapped axis, Maximize/Restore and Close.
4. Compare landscape, square and portrait with auto axis, plus a manual
   override. Leave and re-enter the Node. Verify that hidden Nodes never
   receive input and report separately if the parent owns Alt+Tab.
5. In Flow, Stage and Default Node, use **Meta + Q** with a disposable app
   focused. Verify that only that window receives the close request. With
   Slash focused, the same chord must not close the app underneath.
6. Check the footer hints at 100% and 150% on a wide frame, a narrow
   frame and a group member. Verify that they follow keyboard focus,
   that the client keeps its size when focus changes, and that a changed
   close key appears without reopening the window.
7. Capture the maximized return preview beside a real focused app at 100%
   and 150%. Compare its chamfers, outline and readable labels at matched
   zoom. Verify that the thumbnail stays within its recess and that
   overlapping floating windows keep their own input.

See [Node layouts](../flows/view-node-layouts.md#f-view-2) for input routing
and compatibility behavior. See the [resize scenario](../flows/view-node-layouts.md#f-view-8)
for pointer and client configure checks. Record runtime evidence separately
from the spec.


## App decorations

When a Wayland client negotiates xdg-decoration and Mothership draws the
outer Flow or Stage frame, select server-side decorations so the client
can remove its duplicate window border and window controls. If Mothership
does not draw a frame, keep client-side decorations. Do not crop client
pixels, alter application settings, or hide in-app controls and toolbars.
A client that does not negotiate decorations, or puts its title bar inside
its content, can still draw that header.

In a private test session, open a client that negotiates decorations and
verify that the outer controls work, while its own toolbar or menu still
does. Verify the no-frame fallback and an application that draws its own
header without protocol negotiation.

## Default Node

The internal [Default Node](../flows/use-home-inbox.md) uses the same
Flow and Stage frames as named Nodes. It retains Inbox membership and
starts in Flow. Its Layout row, focus controls and maximize/restore rules
are the same as a named Node in the same layout. Review both projections
at 100% and 150%.
