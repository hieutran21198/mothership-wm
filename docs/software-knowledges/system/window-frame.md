# Flow window frame

**Status:** the **Display frame** was approved by the owner on 2026-12-24 in the
[concept](window-frame-display-preview.html), with the window actions on the
lower edge. Implemented the same day; awaiting native acceptance. On 2026-12-26
the owner chose to show the actions on every frame, also around an app that
draws its own header.

Flow and Stage frames are one slim, solid metal hull around the app, shaped
like the preview tray's cards. Leave app artwork to the client. See the
[shell design system](shell-design.md) for materials.

- The hull is an octagon with 10 px 45° cuts. Its sides and top are 6 px and
  its lower edge is 28 px (20 px until 2026-12-26, when the owner asked for
  larger text and more height). There is no title bar and no extra padding. Geometry
  is logical; the hull is drawn at the output scale and is never translucent.
- The app opening drops into a dark well. Small dark fillets sit behind the
  app's corners, so a rounded window never shows wallpaper through them.
- **Focus** is one 3 px bar of light along the bottom edge, between the cuts,
  over brighter metal. An unfocused frame is darker and has no bar. The bar
  uses the pack's focus color, or its metal focus color under the machined
  finish. Focus never changes the geometry or the app's size.
- The lower edge carries, from the left: the 16 px app icon and the app's own
  name in 13 px semibold, the window title in 13 px regular, then the pin,
  microphone, camera and capture marks. An app the Panel
  does not know shows its window title. Ellipsize the name before the actions.
- **Actions** sit at the right of the lower edge, in this order: **Float**,
  **Minimize**, **Maximize/Restore**, **Close**. Each target is 26 px wide and
  as tall as the edge. Offer only the ones the current layout supports: Stage
  has Minimize and Close, and a tiled member has Maximize/Restore and Close.
  Every frame shows them, also around an app that draws its own header.
  Float changes only this window's placement. Maximize overrides placement
  until Restore. Close sends the native app close request. The WM owns chrome
  hit targets; app areas keep their ordinary pointer events.
- Drag the lower or the upper edge to move a Float window.
- Mark each pinned window with three short amber 45° stripes after its name.
  Keep the mark across focus changes and clear it when the window is unpinned.
  See the [window pin flow](../flows/pin-comms-window.md).
- While a window is captured, show a lamp and **TX** after its name and light
  its two upper cuts in the reserve color. See
  [Transmit screen](../flows/transmit-screen.md).
- In a named Node or Default Node, **Meta + Q** requests the same close
  for the keyboard-focused window. Do not force-kill the app, close its
  other windows, or handle the shortcut while an overlay owns focus.
  A held key sends one request.
- **Hold Meta** for 350 ms to raise a 28 px key tab from the lower edge of the
  focused window, over the app. It lists **Meta + Q Close** (with the configured
  close key), **Meta + P Pin**, the [tab](#tabs) keys, a deck's keys, then **Meta + Shift + Arrows
  Move** while the window can reorder in Flow. It rises in 140 ms and sinks in
  90 ms; with motion off it appears at once. A tap or a quick chord never shows
  it. Releasing Meta after the tab has shown does not open Home. The tab never
  takes the pointer or resizes the app. When it does not fit, drop whole
  instructions from the end instead of truncating a key. Use the shell guide
  keycaps (17 px chamfered cap, 10 px semibold Chakra Petch chord, plain action
  label after it), as in the notification and Mission Log guides.

### Status

The [window status flow](../flows/show-window-status.md) owns what appears and
when. At rest the edge shows the name, the title and, with room, two dim scales.

- **Scales.** CPU and RAM are an 11 px label and ten slanted ticks cut into
  the metal, left of the actions. The [steps](../flows/show-window-status.md)
  are finer at the low end: five lit ticks are 15% of the machine, eight are
  50%. Lit ticks are dim metal ink while quiet, the focus color when high and
  the warning color when hot. There are no numbers.
- **Room.** Quiet scales come and go as a pair and must leave 200 px for the
  name and title, about a 560 px frame. Beside a media deck they need 960 px.
  The rule does not follow the title's length, so a changing title never makes
  them blink.
- **This or all.** On a frame that several processes share, a switch stands left
  of CPU: two joined segments in a 54 × 19 px recess, one window and stacked
  windows. The one in use is filled with the metal ink. It shows only with both
  scales, needs 63 px more than they do, and leaves together with them. Its
  target is as tall as the lower edge. ([Compared styles](window-frame-load-switch-preview.html),
  style A, 2026-12-26.)
- **Note.** One short line after the name, behind a slanted warning lamp. It
  replaces the title: **Not responding 12 s** or **Claude needs you**.
- **Recording.** Small microphone and camera icons in the warning color follow
  the title or note.
- The warning color is amber on Classic and the pack's primary on machined
  metal, where amber does not carry. Lamps and icons keep it on an unfocused
  frame. Nothing here blinks, moves or takes the pointer.
- Beside a media deck the scales stack, the title is hidden, and a frame under
  960 px keeps only the note's lamp.
- When space runs out, drop quiet scales, then the lower high scale, then the
  other, then shorten the name. Keep the note, the icons and the actions.

### Tabs

The [tabs flow](../flows/group-app-windows-as-tabs.md) owns which windows share
a frame. A frame with one window looks as described above.

- The app icon and its short name appear once, then one 19 px plate per window
  with that window's title. Every plate is 160 px wide, whatever its title; a
  longer title ends in "…" (owner request, 2026-12-26). Leave out the app name that many apps repeat at the
  end of a title. Plates replace the frame's title.
- Closed plates are dark recesses cut into the metal, with chamfered corners.
  The open plate is filled with the focus color, or brighter metal on an
  unfocused frame. A closed plate that needs attention carries the slanted
  warning lamp.
- A titled plate ends in its own **Close**, a 22 px target that closes only that
  window without opening it. A numbered plate has none.
- **Room.** Narrow all plates equally first, then drop the app name, then show closed
  plates as their number, and last show one plate with the count. Beside a
  media deck, closed plates are always numbers. A deck too short for its title
  keeps only the play key.
- The plates reserve their room by their number, so a changing title never
  moves the load scales or makes them blink.
- A plate press opens the tab on release. A drag lifts a small ghost of the
  window, and four corners mark a frame that would accept it.
- A switch or a close changes the frame once. The app's old picture stays until
  the new window has redrawn with focus: normally two or three frames, at most
  160 ms. Keyboard input moves at once. The lower edge shows the new tab at once
  and is never covered by the old picture. A raised key tab stays up.
- Tabs of one process share its player, so its [deck](#media-deck) stays on the
  frame and the lower edge keeps its height and numbered plates. The WM hands
  the deck over with the switch. It drops the deck after about a second if the
  Panel does not confirm it.
- A picture that stands in for a window, here and while a window flies, grows or
  closes, is always a full-size copy. The small tray preview would flash blurred.
- A frame that takes a new tab, or opens another one, keeps its bounds, state
  and place in a group.

### Groups

- A group is cut from one hull. Each member draws its part of the metal, so
  only the group's outer corners are cut. A 6 px rib separates side-by-side
  members; a lower member starts under the lower edge of the one above.
- The whole hull brightens when any member has focus. The light runs under the
  focused member only.
- The last member, at the hull's lower right, also carries **Group N** and one
  Minimize for the whole group. A maximized member fills the hull and carries
  that plate while the others are hidden.
- A group whose windows have different processes shows one pair of load scales
  with its switch on the member that carries the plate. The other members show
  only a high scale of their own. If that member has no room for the pair and
  the switch, every member shows its own load as usual.
- Drag a rib to change its split. The whole rib is the target; three small
  cyan dots mark it. Center the column grip in the upper segment of a 2×2 grid
  so it clears the row grip. The target stays clear of client content. Show the
  [split preview](../flows/view-node-layouts.md#f-view-8) as stripes across the
  space between the old and proposed rib.

### Resize, motion and return

- Use the marked lower-right corner as the resize target for standalone Flow and
  Stage windows. Draw four thin projected corners at the proposed bounds during
  the [resize gesture](../flows/view-node-layouts.md#f-view-8). Use subtle,
  translucent diagonal stripes across the area added or removed, measured
  from the bounds at the start of the drag. Leave the shared area clear.
- Retain the frame separately from app pixels. Crop it with the workspace
  reveal; do not resize the app for animation frames. Geometry is logical
  and chrome is rasterized at the output scale. Client-drawn UI stays intact.
- Show a compact preview card in the visible Flow slot of an unfocused
  maximized strip member. Use a muted chamfered outline, a thumbnail fitted
  inside its recess, then the window title and **Return to maximized**.
  Brighten only the outline on hover. The whole painted card is clickable.
  Keep it below live windows and inside its slot and the work area above
  the rail. A missing thumbnail keeps the title and action available.


Every pack draws the same shape from its own palette. Under the machined finish the hull is light metal with engraved lettering. [Shell design](shell-design.md#theme-ownership)

## Media deck

**Status:** Layout A approved by the owner on 2026-12-11 in the
[concept](window-frame-media-preview.html). It moved into the Display frame's
lower edge on 2026-12-24. The [Now Playing flow](../flows/control-media-playback.md#f-media-6)
owns which window gets a player.

- While a window's player is playing or paused, its lower edge deepens from
  28 to 48 px. The outer frame keeps its bounds; the client gets one smaller
  size when the deck appears and one larger size when the player stops or
  exits. Pausing never resizes it.
- The edge slides between the two depths: 180 ms up and 140 ms down, version B
  of the [edge motion concept](window-frame-edge-motion-preview.html), approved
  on 2026-12-26. The deck fades with it. Tabs narrow to their numbers, or widen
  back to titles, in step. The client's new size follows the rise and comes
  before the sink, so the edge always covers the difference. A tab switch, a
  layout change and reduced motion show the resting edge at once.
- Seat a 32 px analog glass deck in a milled pocket between the name and the
  actions, centered in the frame when there is room and at most 640 px wide.
  Left to right: 24 px artwork (a disc without art), track and artist,
  previous, play or pause in cyan, next, then elapsed and total time. A seek
  line runs along the lower edge from the start of the labels with a 45°
  diamond playhead. The light bar stays on the bottom edge below it.
- Narrow frames shorten the app name, then hide it. Narrow decks drop the time, then the artwork, artist and skip keys,
  then the title. Play or pause always stays. Unavailable controls are
  dimmed and inert; a player without seeking shows the progress line only.
- The faint spectrum paints behind the labels, brighter before the
  playhead, while the metered source plays. Bars keep a fixed pitch and
  spread the bands across the deck, so a wide window gets more bars, not
  wider gaps. It settles on pause and stays
  still with reduced motion. The deck repaints on its own buffer, so the
  clock and spectrum never redraw the frame metal.
- Deck extras, approved 2026-12-11 in the
  [extras concept](window-frame-media-extras-preview.html):
  - Vivid artwork mixes about 14% of its main colour into the glass and
    colours the bars before the playhead. The seek line and keys keep the
    signal colour; dull or missing artwork leaves the glass plain.
  - Sub-bass lights the floor of the glass and each kick lifts the low bars,
    with the tray's timing. Reduced motion shows no glow.
  - Hovering the seek line shows a tick and a time chip above the pointer.
    A press scrubs: the playhead and chip follow the pointer, and the
    release seeks once.
  - Each wheel notch over the deck changes that player's volume by 5%; the
    time readout shows `VOL 64%` (or `MUTED`) with a short level line for
    1.2 s. Players without a known audio stream leave the wheel to the
    layout.
  - The key tab of a frame with a deck lists **Meta + .** Play/Pause and
    **Meta + [ ]** Track before Move. Those chords and the
    keyboard's play, previous and next keys act on the focused deck and
    briefly light its key. Without a deck, the keyboard keys control the
    Panel's selected player and the Meta chords reach the app.
- Show the deck on focused and unfocused frames, for both decoration modes, in
  Flow and Stage. A frame too short for a useful client keeps its plain
  lower edge. Deck presses go to that window's player and do not move focus.
- The WM draws the deck from what the Panel sends; the Panel owns players,
  artwork loading and audio levels. See the
  [frame media boundary](../../architecture/README.md#frame-media-decks).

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
   Verify that the light bar and the brighter metal follow the focused app.
   Check the name, actions and clearance at 100% and 150%. In a group, check
   that the light identifies the focused member and that the metal has no seam.
   Check a rounded and a translucent app at the corners of the opening.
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
6. Hold Meta at 100% and 150% on a wide frame, a narrow frame and a group
   member. Verify that the tab belongs to the focused window, that the client
   keeps its size, that a changed close key appears, that a tap still opens
   Home, and that releasing a hold does not. Click through the raised tab.
7. Play media in a Flow window beside another app at 100% and 150%.
   Record the client's configure sizes as the deck appears, as you pause
   and resume, and when the player stops. Check each deck control, a seek,
   a narrow frame, an app without artwork or seeking, and that Now Playing
   hides only while the deck window has focus. Check the artwork tint, the
   bass glow, a hover and a drag on the seek line, wheel volume, and
   **Meta + .**, **Meta + [**, **Meta + ]** and the keyboard media keys with
   and without a deck in focus.
8. Capture the maximized return preview beside a real focused app at 100%
   and 150%. Compare its chamfers, outline and readable labels at matched
   zoom. Verify that the thumbnail stays within its recess and that
   overlapping floating windows keep their own input.

See [Node layouts](../flows/view-node-layouts.md#f-view-2) for input routing
and compatibility behavior. See the [resize scenario](../flows/view-node-layouts.md#f-view-8)
for pointer and client configure checks. Record runtime evidence separately
from the spec.


## App decorations

Choose the decoration mode from what the client negotiates. The Mothership
actions stay in one place on every window, so an app that keeps its own header
shows its own buttons as well. The [earlier concept](window-frame-decorations-preview.html)
records the negotiation; its look is replaced by the Display frame.

| Client in Flow or Stage | Decoration mode | Frame |
| --- | --- | --- |
| Negotiates xdg-decoration and does not request client-side mode | Server-side | **Full frame**: the Display frame replaces the app's header |
| Requests client-side mode, or never negotiates decorations | Client-side | **Bezel-only frame**: the same hull and actions around the app's own header |
| Any client in Tiling, Stack, Float layout, Home, or a dialog | Client-side | No Mothership frame |

Both frames have the same shape, size and actions. A GTK4 app can drop its
second set of buttons with the [Framed theme variant](../flows/use-gtk-application-theme.md).
A frame that is too small for its metal draws no frame.

When a client creates, changes or destroys its decoration object, place
the window again with the matching frame and size. Do not crop client
pixels, alter application settings, or hide in-app controls and toolbars.

Clients that keep client-side decorations can ask to move or resize from
their own header. Honor these requests where the WM already offers the
same gesture: a Float window moves, and resizes from its lower or right
edge. Ignore them for tiled Flow, Stage, maximized and
group windows; layout owns their placement.

In a private test session, run each client with `WAYLAND_DEBUG=1` and
record what it negotiates. Check a client that negotiates server-side mode,
a libadwaita client that never negotiates, and a client that requests
client-side mode. Verify the Mothership actions on each window, working client
controls where the app keeps them, its own toolbar and menu, and stable configure sizes when focus
changes. Switch between Tiling, Flow and Stage. Drag a Float window by the
client header. Repeat in a group at 100% and 150%.

## Default Node

The internal [Default Node](../flows/use-home-inbox.md) uses the same
Flow and Stage frames as named Nodes. It retains Inbox membership and
starts in Flow. Its Layout row, focus controls and maximize/restore rules
are the same as a named Node in the same layout. Review both projections
at 100% and 150%.
