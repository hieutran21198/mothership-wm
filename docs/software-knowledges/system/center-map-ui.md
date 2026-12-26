# Home fleet UI contract

Home shows the fleet as soon as desktopd acknowledges Home. Keep the outer
frame over the wallpaper, with its painted bottom 16 logical px above the
[Home dock](home-panel.md). The frame has two thin parallel 45° contours
with a 5 logical px inset to the inner steel edge. The shell theme supplies
both strokes. Transparent shows the session wallpaper, Blur softens the
wallpaper and adds the HUD scrim (see [HUD language](#hud-language)), and
Color fills the interior with a solid user-selected color.
Blur is the default. The map backdrop has no glass tint, grid or minimap.

## HUD language

Owner-approved 2026-11-30 in the [Home map system preview](home-map-system-preview.html),
option B of the [Music spectrum preview](music-spectrum-preview.html) and the
[Home entity events preview](home-entity-events-preview.html). Where earlier
previews disagree on labels, badges, colors or idle motion, these rules win.

- **Backdrop:** Blur also lays a light dark scrim (about 26%) and a vignette
  that darkens the frame edges (to about 55%) and the lower band (about 50%),
  so the HUD reads over a detailed wallpaper. Transparent and Color are
  unchanged.
- **Glass tags:** every map name sits in one glass tag: dark glass about 80%
  opaque, a 1 logical px contour, 5 px 45° cuts at top-left and bottom-right,
  24 px tall with 7 px side padding, 9 px after the marker's painted reach and
  centred on it. Ship names use the Map font at 15 px; device, network and
  bubble names use the shell font at 12 px semibold. The contour carries the
  entity's color: steel cyan for ships (brighter when hovered or selected),
  purple for Bluetooth, green for Wi-Fi, amber while it needs attention.
  Secondary facts sit in joined compartments at the right end, each behind a
  1 px seam: unread count, attention mark, battery level, signal bars,
  offline mark, reactor load, Cryosleep time. The whole tag is the name's hit target. The active Node (the
  most recently connected) shows a 2.5 px focus bar inside the tag's left edge.
- **Color roles.** The shell pack supplies tag faces, ink and signals. Use
  its focus colors for the fleet, routes, selection, the active Node bar and
  commands. The unread compartment uses the focus color on glass and a
  focus-tinted metal face on the machined chart. A Wi-Fi lock on a metal tag
  uses its ink color. Reserve amber for attention and warnings, green for
  Wi-Fi signal, purple for Bluetooth, crimson for the Void and the pack's
  `ice` role for Cryosleep.
- **Motion tiers:** ambient motion is roaming and thrust only. States are drawn
  still: selection ring, route dashes, comms arcs, cloak, planets and beacons.
  Events play once and settle: packets, notice pulses, burst rings, music
  kicks, jumps, sonar while a scan runs and the entity events below. Nothing
  circles or loops on an idle map; the Void and the Wi-Fi connect relay move
  only during their own gesture or connection.
- **Entity events.** Motion Off or disabled GTK animations show each end
  state at once.
  - *Appear and leave:* tags and cards unfold from the tag's left edge (about
    220 ms, cubic ease-out) and fold back (about 180 ms).
  - *Arrival:* anything delivered to an entity (a window, a command, a
    connection) ends in the command packet's closing ring (about 320 ms).
  - *Information change:* only its compartment moves. The unread count rolls
    up (240 ms) and the compartment flashes once (500 ms); a new compartment
    unfolds (180 ms); signal bars step (250 ms); a battery arc runs to its
    new level (600 ms on connect, 400 ms on change).
  - *Attention:* one amber sweep crosses the tag (700 ms); the amber contour
    and a `!` compartment then hold until the state clears.
  - *Ship hover:* one cyan trace runs once around the tag contour (480 ms)
    and the hull edge and tag brighten while hovered.
  - *Select:* thrust fades as the ship brakes and two short RCS puffs leave
    the bow (350 ms); the dashed ring draws in clockwise from the top
    (260 ms); the route draws out from Mothership (300 ms); Detail then
    unfolds from the tag, width first and then height (220 ms). Clearing the
    selection folds Detail (160 ms), erases the ring (200 ms) and the route
    (150 ms).
  - *Window docked:* after the approved fly-in, the closing ring and one hull
    edge flash (450 ms).
  - *Needs attention:* a System Tray item in NeedsAttention whose process
    belongs to exactly one Node's live members, by the
    [Node Volume](home-panel.md#node-volume) ownership rule. An item that
    resolves to no single Node marks none. A Node where an
    [agent waits for the person](../flows/work-with-agents.md#what-the-person-sees)
    is marked the same way (implemented 2026-11-30, awaiting owner review).
  - *Planet:* connecting fades the planet in (300 ms), runs its battery arc
    from empty and then sends the landing pulse. Crossing to 20% or less turns
    the arc and compartment amber and sends one amber ring out (900 ms).
  - *Wi-Fi:* losing internet dims the relay core, turns its rim and tag
    contour amber and unfolds a `!` compartment (300 ms); recovery reverses it.
  - *Window marker:* a new marker grows from 70% (260 ms) and traces its
    contour once; a closed one shrinks to 60% and fades (200 ms).

Fit Mothership, every named ship and its label inside the current frame.
Reserve space for the Home keyboard guide. In Freely mode with Motion Off,
ships use slots, and adding or removing a ship keeps the relative order of
the others. Resize recalculates ship centers, route endpoints, labels, Detail
placement and hit targets in logical coordinates. A long label can use an
ellipsis in a crowded slot. Detail shows the full Node name on one or two
lines. Dragging, scrolling and pressing M never move ships or the view.

### Roaming fleet

Owner-approved 2026-11-28. In Freely mode with motion enabled, once the opening radar has
revealed the fleet, Mothership and every named ship cruise independently
between random waypoints across the whole frame. They start from their
slots, keep their hull, label, badge and pinned-preview row clear of each
other and of an open Detail card, and stay inside the frame and above the
Home guide. The hull turns smoothly toward its direction of travel; the
label stays horizontal to its right, and comms arcs stay ahead of the bow.
Custom Node SVGs keep their upright artwork. Ships cruise at roughly 15–30
logical px/s (Mothership slower), scaled down on compact outputs.
A Node playing music (not muted) cruises faster with its bass
(owner-approved 2026-11-28, effect 5 of the [Music bass preview](music-bass-preview.html)):
the bass level, rising fast and falling over about 0.6 s, plus a surge on
each kick that fades in about 0.35 s, up to three times its cruise. It
still keeps clear of the others and brakes when selected.

- Selecting a ship brakes it and Mothership to a stop within about half a
  second, so Detail, its Connect action and the route hold still. The other
  ships keep moving. Clearing the selection resumes cruising.
- Mothership is the commander's flagship; it leads the fleet and has no
  hangar (owner-approved 2026-11-29, see the [Ship hull preview](ship-hull-preview.html)).
  A newly created Node is summoned: it jumps in at full size just inside the
  nearest top, left or right edge of the roam area, never the bottom where
  the dock and Home guide sit. It glides to a free spot fast then slowing
  (about 1.9 s, cubic ease-out), bending its path around other ships, and
  its tag unfolds over the last fifth.
- A deleted Node is dismissed: its tag folds over the first third, then it
  turns to the nearest top, left or right edge, speeds up (about 1.7 s,
  cubic ease-in) and jumps out. It takes no clicks on the way out.
- Each jump leaves one streak at the jump point, reaching out past the
  edge along the travel axis with a short cross flash, fading over 0.6 s.
  As a ship is summoned or dismissed, Mothership sends one comms pulse
  toward it: three short arcs that travel out about 18 logical px and fade
  over 0.9 s. Neither repeats and neither takes clicks.
- A change made away from Home, or while Home is paused, plays on the next
  focused Home. Focus loss, overlays that pause the route, the radar, Arcade
  and an occluded output freeze the fleet in place. In Freely mode, Motion
  Off returns the ships to their slots at once, with no jump, streak or pulse.
- Switching from Freely to Docked holds each live ship at its last painted
  position. Its heading eases to bow-up and its engine thrust fades over
  about 450 ms. Switching back starts at those same positions and eases
  into cruising. With motion disabled the mode change settles immediately.
  A new Node in Docked mode appears in a free spot and a deleted Node
  disappears. Other Home effects still follow Motion.

**C** opens Comms in the left bay inside Home's frame
at normal desktop widths. The fleet fits the remaining frame on the right
and keeps its hull and label contacts while the composer has keyboard focus.
A delegation row locates its actual ship. Select a ship to open its Detail,
with delegated work and exact approval actions when available. Close Comms
to restore the fleet's full frame. The draft stays in the composer.
On narrow outputs, Comms uses its compact layout. See
[Home Comms](../flows/work-with-agents.md#home-comms).

The CPU / RAM readout or `telemetry` opens **Load** in the right bay, a
mirrored Comms case with the grip flange on the outer edge. The case sizes
to its shown rows and names within a cap, and hides quiet rows. The fleet fits
between the bays and stays usable; both bays can be open. Selecting an app
row marks its ship and route without Detail. See
[Watch what loads the machine](../flows/watch-machine-load.md).

### Goals on the fleet

A goal appears above the fleet when desktopd has recorded work. Its title
and current step remain visible with Comms closed. Open the title to see
the participating ships and their tasks, or choose **Goals** to switch goals.
When work needs attention, the control shows the number waiting on the
current page and opens the requests. Older goals and tasks remain reachable
from the list. On focused Home, **O** focuses the goal title. Tab moves
between its controls and Escape closes the expanded list.

Each participating ship carries its latest task state for the selected goal
in a joined compartment. The compartment uses a short mark when the full
state does not fit. Select the ship or open the goal title to read the task
and state. A new Node with the same name starts without the old ship's state.

A new recorded handoff sends one packet between the two known ship positions.
The status keeps both endpoint names after the packet arrives. Motion Off
shows the same status immediately. Reopening Home shows the saved state.
Select a task to inspect that ship and attempt, or open the whole goal in
Comms to read its report and respond. See the
[Home Comms flow](../flows/work-with-agents.md#home-comms).

Click a hull or its label to select it, open Detail and draw the named
Node's dashed route to Mothership. Escape or a blank click clears the
selection. Dragging across a ship cancels the click. Shell popups and the
dock take pointer priority over the map.

On focused Home, **Tab** walks the fleet (implemented 2026-12-03, awaiting
native acceptance): ships in shortcut-number order, then ships without a
number, then the Bluetooth planets and Wi-Fi beacons, then the dock's
controls; **Shift + Tab** walks back. A walked ship gets the same ring and
route as a click but no Detail. **Space** opens or folds Detail for the
selected ship and **Enter** connects. While a dock control has focus, Tab
belongs to the dock. Unassigned window markers do not join the ring yet.

Open **Fleet Settings** from **Home Panel Settings** (comma). Keep the
chamfered settings panel and reachable footer. Fleet groups Ship mode, Fleet
size and Motion. Display groups Max FPS, Background, its conditional color
field and Show Render FPS. Frame groups spacing and System Tray position.
The single Fleet size slider scales both hull types and their attached effects
from 50% to 150%, fitted to the available frame. Selection and docking rings,
music fans, comms arcs, jump effects, relay packets and
ship transponder marks use that same fitted scale. Flight and animation
timing, the map-wide sonar sweep, tags and ship name font follow their own rules.
Fleet size defaults to 130%. Mothership's hull is drawn at 1.5 times the
named ship's hull scale. Max FPS defaults to Display
refresh, with caps of 15, 30, 60 and 120. Changes preview on Home. Reset
previews defaults, Cancel or Escape rolls back, and Save writes the values.

- Show the real Node name, optional description, Running time and Last active
  when available, and icons for identifiable mapped member apps in one opaque
  card with paired chamfered contours. Running time and Last active share one
  row with clock and pulse icons. Show “No windows open” in a separate row
  below the readings when live membership is known empty. Do not show dummy fields or placeholder agent
  slots, or notification and volume controls in the card. The exception for ship status
  (owner-approved 2026-11-27) is the **Silent running** action: an analog
  Open Corners button with a crescent, 8 logical px left of Connect and the
  same size. On keeps the persistent tint and fills the crescent. Clicking
  it toggles that Node between Off and its last enabled mode and sends the
  command packet at once; see [Show ship status](../flows/show-ship-status.md).
- For a named Node with known empty live membership, show **Turn back** as
  an amber return arrow in a chamfered analog button. Match the size of
  Silent running and place it 8 logical px to its left. Keep the empty
  state above the action row. See [Turn back an empty Node](../flows/show-center-map.md#f-map-7).
- Anchor Detail to the right of the selected marker and its label. Fall back
  to the left, below, or above if the card does not fit. Keep its painted rim
  inside the Home frame. On small outputs the card can overlap its anchor.
  World content must not show through or receive card clicks. Hide Detail
  during the radar, Arcade, and Connect relay; returning Home restores selection
  without opening it. Click the selected Node again to reopen it.

## System Tray

On settled Home with registered apps, mount a 34 logical px high analog
strip in the selected corner of the frame. Top right is the default. Fit
one straight 45° shoulder to its inboard edge and carry both frame strokes
through the recess. Mirror the cuts and put the disclosure button at the
outside end. Keep the dock anchor and the rest of the frame in place.

Show up to two app buttons and a separate disclosure button. When more
apps are registered, place the remaining count on the disclosure button
and give attention items priority for the visible slots. Give a flagged
slot a thin amber edge and a small warning triangle. A new attention state
sweeps the strip once when motion is enabled.

Open one opaque analog card inward from the strip, with clearance from
the inner frame. Keep the icon and name aligned on one row. Put the amber
warning triangle at the trailing end of the app action, with a separate
space for the menu button. Keep the same row height, text color and hover
state for flagged apps. Each action has visible keyboard focus. Hide the
strip while the frame is too small or picture-in-picture occupies the
chosen corner. The [System Tray flow](../flows/use-system-tray.md) owns
actions and settings.

## Home window markers

Place each unassigned mapped window at a stable point in open space on Home.
Its position is independent of Mothership and the roaming ships. Use the
owner-approved [Signal Trace preview](home-window-marker-preview.html): a
compact cool glass tile with two opposing 45° cuts and one thin steel-blue
contour. Use the window's installed application icon at its original colors
when available, with a generic window glyph as fallback.

Brighten the contour while hovered. On pointer entry, send one short cyan
trace clockwise along the contour over about 480 ms. Cancel it on pointer
exit, press, focus loss or when the marker is hidden. Selection holds two
thin inset marks parallel to the cut corners. Hovering and selecting keep
the icon and hit area fixed. Motion Off and disabled GTK animations retain
the static hover and selection feedback.

Show a read-only preview beside a hovered or selected marker. Once a drag
starts, draw a dashed cyan line from the marker to the pointer. When the
pointer reaches an eligible named ship or its label, highlight the ship and
end the line just outside the highlight ring. Clear the line on release or
cancellation, including when Motion is Off. Click-to-assign highlights the
eligible ships. After acknowledgement, the same icon flies into the ship
over 1.25 seconds with cubic ease-in-out. It shrinks and fades out at the end.
With motion off, the icon disappears on acknowledgement. The assigned window is
available inside its Node. Keep the preview and icon inside the frame and
give the existing Detail and shell overlays priority.

### Window grab feedback

When a window-marker drag crosses the existing movement threshold, brake
the cruising fleet in about 150 ms. Hold the ship positions until release
or cancellation. Hold a summon or dismissal in place during the gesture
and resume its travel when the gesture ends. Local animation continues
with motion enabled, including ship activity, jump streaks already in
flight, radio orbits and the Void.

Brighten the hull edges and labels of eligible named Nodes and add four
thin cyan, chamfered corners. Replace the corners on the aimed Node with
the existing dashed ring and a short release hint where it fits. Keep the
grabbed marker bright. Dim the interior backdrop, flagship, other map
markers and activity layers. Keep the Void on its own red cue. With Motion
Off the same drop cues appear at the stationary fleet positions. See the
[window grab preview](window-grab-preview.html).

### Void drop target

Reveal the Void at the start of a window-marker drag. Place it in open space
toward the lower right of the Home frame and keep its position fixed for
that drag. Keep the painted aperture clear of markers, ship
targets, Detail and the Home guide. Give shell overlays priority.

Use a near-black aperture with a thin crimson rim and a dim red orbital
stream. When the pointer enters the aperture, brighten the rim, show
short 45° warning corners and snap the beam to the rim in red. The Void
has no text. Use the aperture itself as the drop area and keep its hit
geometry fixed throughout the drag.

With motion on, open the aperture in about 290 ms. A thin orbital stream
circles the dark center and speeds up when the Void is armed. On arming,
give the aperture one brief shudder of about 2 logical px while the hit
area stays steady. Clear the beam and warning corners on release. Once the WM
reports the window unmapped, accelerate its icon into a tight spiral over
about 760 ms. Keep the icon visible on approach and shrink and fade it near
the center. Speed up the existing orbital stream during the pull. When the
icon disappears, collapse the rim and stream around their fixed center over
about 260 ms. Use only the existing rim and orbital stream throughout the
pull and collapse. See the [approved Void pull preview](void-pull-preview.html).

On cancel or if the window stays open, collapse the aperture in about 200 ms
with the icon in place. With Motion Off, show the target and clear it
immediately at the same interaction points. The close request never waits
on an animation.

## Pinned window previews

On settled Home, place a short row of up to three pinned window thumbnails
below their ship's hull and label. The row moves with a roaming ship. Keep each row inside the frame and clear
of ships, labels, badges, routes and the keyboard guide. Move the row
beside its ship when Detail occupies that space. Keep the ship and Detail
positions independent of preview placement. Use one tile on a compact
output. If the pins exceed the space for thumbnails, show a passive `+N`
count for the additional pins, where it fits. A ship without eligible pins
has no row.

Give each tile a dark analog frame with one thin cool contour, small
45° cuts and short inset steel-cyan stripes. Fit the live window image inside
the tile at its source aspect ratio. A short click opens the pinned window
through the [pin flow](../flows/pin-comms-window.md). The image itself stays
read-only. Detail and shell overlays have pointer priority.

## Picture-in-picture

Keep the live player inside the lower-right frame with clearance from its
contour and the Home guide. Fit fleet contacts above the player's footprint.
Keep the player fixed on Home and preserve the user's corner and size in
Nodes. An overlapping Detail card and shell overlays take priority.
See the [approved interaction](pip-preview.html) and
[acceptance flow](../flows/use-picture-in-picture.md).

## Visual invariants

- Paint the frame, first-entry radar, activity zones, ships, annotations,
  routes and Detail in the fleet HUD. The Home guide and controls belong
  to the shell layer.
- Give each layer one render owner in each animation phase or backend.
  Retire the outgoing retained paint when switching owners, in the same
  state transition that enables the replacement. Stopping its updates is
  not retirement; the last snapshot can remain visible.
- Treat outer keyboard or pointer focus as input eligibility, not view
  selection. Cancel held actions when focus leaves; resume only fresh
  input when it returns, without restarting Home.
- Mothership has a broad dual-engine hull and named Nodes have a narrower,
  taller-proportioned single-engine hull. Both are viewed from above (the
  hull may turn toward its travel direction while roaming) and
  use angular cyan steel lines and dark filled planes without an idle ring
  or glow. **Hulls** (owner-approved 2026-11-29, Sentinel and Cutter in the
  [Ship hull preview](ship-hull-preview.html)): military-realism plating
  with a chamfered armour band inside the outline, raised and recessed deck
  plates whose edges are lit from starboard-forward (fixed to the hull),
  panel seams, seeded surface detail and engine bells with dark throats.
  Mothership is the larger Sentinel command ship: a slim
  spine with the command block and bridge forward, a recessed sensor array
  amidships, a sensor mast, one static forward turret and two drives on
  outrigger nacelles. Nodes are the Cutter: one bell, ribbed radiator flanks
  and a bridge amidships. The hull edge is 1.1 logical px. No window
  lights. **Thrust** is the approved exception for engines: a steady cone
  with a white-hot core behind each nozzle whose length follows cruise
  speed; it is gone when the ship is stopped, selected or Motion Off, never
  flickers and adds no hit target. Their proportions stay distinct at each supported output scale. A selected Node
  has a brighter tag contour and a circular dashed ring that holds still once
  drawn (see [HUD language](#hud-language)). Custom Node SVGs keep their artwork and
  scaling inside the same ring. Check
  actual painted contours and retain idle contrast over light and dark wallpaper.
- **Unread compartment** (owner-approved 2026-11-30; replaces the separate
  lavender badge of the [Unread badge preview](notification-badge-preview.html)):
  a joined compartment at the right end of the ship's tag, at least 22 logical
  px wide, filled solid bright cyan behind a pale seam, with a dark 12 px
  semibold shell-font count (above 99 reads 99+). It adds no glow or separate
  hit target; it changes only by the information-change events.
- Two activity states are approved in addition to idle, unread and
  selected (see the [Fleet Ops preview, scene 1](fleet-ops-preview.html)
  and [Show ship status](../flows/show-ship-status.md)). **Comms**: three
  short still arcs ahead of the bow while a member app plays audio, struck
  through when the Node is muted. **Cloaked**: Silent
  running dashes the hull outline and draws the planes at about 50%
  opacity. Neither adds an idle ring or glow, hit target or size change.
  Tags, the unread compartment and the selection ring keep full contrast.
  A custom Node SVG is painted at half opacity when cloaked.
- **Reactor** and **Cryo** (owner-approved 2026-12-02; options A and B of the
  [Node ship systems preview](node-ship-systems-preview.html); see
  [Cryosleep](../flows/run-node-reactor-and-cryosleep.md)). A Node at 15% or
  more of host CPU or RAM for 10 s unfolds a 72 px reactor compartment: a
  level bar and `CPU 41%` or `RAM 28%`, focus on steel, amber with one flash
  at 50%, changing at most every 5 s. A sleeping Node stops roaming and
  loses its thrust; its hull dims under a dark and ice tint inside four
  still ice corner brackets at the hull reach plus 5 px, in screen
  orientation and without a hit target. Its tag gains a 52 px `❄ 42m`
  compartment in place of the reactor and an ice contour; the name keeps
  full contrast. Sleep closes the brackets from 16 px outside (400 ms) and
  one ice ring (320 ms); wake opens them outward (300 ms) and sends one ring
  out (500 ms). Motion Off shows the end state. Reactor mark seen natively by
  the owner; Cryo reviewed by the owner in a nested session 2026-12-02. A change
  made away from Home arrives as a cyan command packet from
  Mothership on return to Home; see
  [Show ship status](../flows/show-ship-status.md). Both states are
  implemented.
- **Music** (owner-approved 2026-11-27; redesigned 2026-11-30 as option B of
  the [Music spectrum preview](music-spectrum-preview.html), replacing the
  zone of the [Music bass preview](music-bass-preview.html))
  replaces comms arcs for music streams; calls and other audio keep the
  arcs. It is the one approved exception to “no ring, glow or size
  change”: a 13-bar spectrum fan behind the stern (bass in the middle,
  treble at both sides, spread ±60°) that turns with the hull, an engine
  plume that follows the track's sub-bass, and one thin circular wave per
  kick. There is no zone tint, dashed edge, echo or tick halo. It is limited
  to music, paints under every ship, tag, route and compartment, keeps 3 px
  clear of its own Node's tag, adds no hit target and never moves the
  marker, tag or route endpoints. Bars and waves move only with motion;
  muted shows no fan and a struck plume-less stern. Details are in
  [Show ship status](../flows/show-ship-status.md#f-ship-4).
- **Bluetooth devices** are the second approved exception (owner-approved
  2026-11-28, see [Bluetooth on the map](#bluetooth-devices)).
- **Wi-Fi networks** are the third (owner-approved 2026-11-28, awaiting
  native acceptance; see [Wi-Fi networks](#wi-fi-networks)).
- Use the same [shell typeface and role weights](../../../internal/shellfonts/fonts/chakra-petch/README.md)
  across Mothership-owned text; external applications keep their own fonts.
  Mothership, numbered Node names and unnumbered Node names share the
  configured Map font and baseline. Capitalize the first character of each
  ship label's name. Display single-digit ship numbers with a leading zero,
  as in `02 Dev`. Focus can change ink or weight while preserving font size.
  Keep ship names on one line and bound their ink and hit targets to their slots.
- Keep a visible route gap to the real painted endpoint contours, including
  the focus stroke. Intersect the route ray with the padded ship hull or
  custom focus contour, accounting for line/stroke widths and diagonal
  approaches. Use the same endpoints for dashed and returning-solid
  segments; the relay glyphs must not cover the endpoint markers.
- Review the full viewport and a matching Detail crop on a normal and a
  compact output. Verify the 16 px dock clearance, fixed fleet on drag and
  wheel, label clicks, card clicks, and the return from a real workspace.
  Include a pinned preview row in the crop when reviewing window pins.

## Bluetooth devices

Owner-approved 2026-11-28; see the [Bluetooth map preview](bluetooth-map-preview.html)
and [Control devices](../flows/control-devices.md#f-dev-4) for timing.
Devices are machine state, so they appear on Home only.

- **Sonar scan:** only while the Panel's own discovery runs. Every 2.4 s
  a thin ring leaves Mothership and runs across the whole frame at
  360 logical px/s, fading with distance; four still transponder ticks mark
  the hull. The leading edge has a purple center and a dark rim so the
  ring stays legible over light and dark backgrounds. Rings use GPU
  borders and take precedence over any Mothership music effect
  (Mothership has no Music zone today).
- **Nearby bubbles:** a bubble pops up at a random free spot when a sonar
  ring reaches it, and stays still. Named bubbles carry the class
  glyph and a purple tag with the name; unnamed ones are small and empty. They burst when the
  scan ends.
- **Planets:** connected paired devices stay visible on Home. Show
  disconnected paired devices during Mothership's Bluetooth scan and
  dismiss their cards when their planets leave. Each planet has an 18 logical
  px radius at 1×, a
  tilted orbit ring for the battery level (amber at 20% or less), its
  glyph and a purple tag with the name and a battery compartment. A
  connected planet holds still (owner-approved 2026-11-30: no turning
  surface and no moon). A pulse runs between it and Mothership on a dotted
  link that shows only while the pulse runs, fading in and out, and only on
  a real event: connecting, a battery level change, or the device becoming
  the default audio output. A landing pulse kicks the
  planet about 8% larger on a damped spring, wobbles its ring and sends a
  small wave out; sending one back squeezes it slightly. On disconnect the
  pulses end.
  Outside a scan the planet leaves the map. Dotted, never dashed, so the link does
  not read as the selected route.
- Rings, bubbles, planets and links paint under every ship, label, route
  and badge. The paired planet body and name can be selected. Effects and
  Nearby bubbles leave the current selection alone. A random spot keeps clear of ships, labels, other devices,
  the open Systems board and the Home guide. Roaming ships steer around
  bubbles and planets as they do around an open Detail card.
- Motion follows the roaming fleet: focus loss, pausing overlays, the
  radar, Arcade and the relay freeze it, and Motion Off shows every state
  at once with no pulse.

### Bluetooth planet detail

Select a paired planet or its visible name to open a compact card on Home.
Use Tab to focus a planet and Enter to open its card.
Use four small cyan corner marks to identify the selected planet. Match the
dark navy surface and 45° cuts of Node Detail. Show the device name, kind,
connection state, and the battery percentage when BlueZ reports it. A
reported level of 20% or less uses amber. Omit the battery row when the
level is unavailable.

Give the card one connection button whose label is **Connect** or
**Disconnect**, a separate **Forget…** button, and a close control. Fit it
beside the planet, flipping sides or placing it above or below on compact
outputs. Keep it within the fleet frame and clear of the Home guide. Choose a
spot clear of markers, their labels and the Systems board when there is room.
In a crowded frame, keep the controls inside the frame and minimize overlap,
giving priority to keeping the selected planet visible. Only one Map detail
card is open at a time.

The [interactive preview](bluetooth-map-preview.html) shows the
card and simulated device states. The [device flow](../flows/control-devices.md#f-dev-5)
owns the actions and confirmation.

## Wi-Fi networks

Owner-approved 2026-11-28, implemented in `apps/panel/map-wifi.c` and awaiting native acceptance; see the [Wi-Fi map preview](wifi-map-preview.html)
and [Join Wi-Fi](../flows/control-wifi.md) for timing. Networks are machine
state, so they appear on Home only.

- **Color:** Wi-Fi signals are green; Bluetooth map signals are purple
  (owner decision the same day, implemented in `map-devices.c`). Selection
  marks stay cyan and warnings amber.
- **Sonar scan:** the Bluetooth sonar in green at Wi-Fi speed (a ring every
  6.9 s at 126 logical px/s), only while the Panel's own Wi-Fi scan runs, with
  transponder ticks a little wider than Bluetooth's so both can run together.
- **Beacons:** each named network is a small diamond at a random free spot
  (the same placement rules as Bluetooth bubbles, also clear of the channel
  ruler), with a still light and a green tag holding the lock, SSID (ellipsized
  past 150 logical px), ×N access points and a signal-bar compartment. A saved network appears dim as soon as the scan lists
  it and brightens when a ring reaches it. Disconnected saved networks
  leave when the sonar ends and their cards close. Unsaved networks appear
  when a ring reaches them and can remain for 30 s after the scan. Hidden
  networks are small dim diamonds without a hit target.
- **Channel ruler:** only when the frame is at least 480 logical px tall,
  along the bottom edge during a scan and while beacons show.
- **Relay beacon:** the connected network grows in place into a larger
  diamond with a core light. Nothing links it to Mothership and nothing
  circles; traffic bursts send burst rings. A relay satellite carries the
  connection out and docks into it.
- All of it paints under ships, labels, routes and badges, follows the Fleet
  motion setting and freezes with the fleet.

## Connect and return Home

- Mothership occupies the fleet's first slot and supplies the origin of
  every route. The dashed line and both relay glyphs use the same endpoints
  as the painted ships. The dashes hold still; selecting draws the route out
  from Mothership and clearing erases it (see [HUD language](#hud-language)).
- Animated Connect asks the WM to prepare without projecting the target or
  changing focus. Send a signal glyph with two arcs above a dot. After the
  WM acknowledges preparation, send a monitor glyph back and draw the solid
  route behind it. After it returns, the workspace opens from the ship under
  [Dock and slip](#dock-and-slip). Keep the wallpaper still; late clients
  join normally when they map.
- Home returns with the most recently connected Node selected and the route dashed again. The workspace
  closes into that ship; no separate icon flies.
- Switching directly from Node A to B uses the same acknowledgement.
  A rejected switch leaves A selected. If WM fails to acknowledge or
  disconnects, the result is unknown; do not render B as connected.
- Named Node keys 2–9 match their labels. The key is the saved named-Node slot
  plus one; saved records do not change. Named Nodes beyond the first
  eight shortcut slots remain available on Home and in the command
  palette. Deleting another Node does not shift assigned keys.
- On focused Home, unmodified top-row keys 2–9 use these same numbers. Empty
  slots do nothing. Unmodified numbers in applications and editable shell fields remain ordinary input.
- In a focused Mothership session, [Meta + 1 returns to Home](../flows/use-home-inbox.md#f-home-3).
  **Meta + 2–9** jumps to the numbered Node from Home or an app. With
  function keys selected, **Meta + F1** also returns to Home and
  **Meta + F2–F9** jumps to Nodes. A missing Node slot keeps the view and
  focus and records a System notification. Its toast follows the notification
  settings. An outer compositor can reserve a chord before it reaches Mothership.

The outbound signal takes about 150 ms, then waits without redrawing if
preparation is late. The monitor returns in about 180 ms. The WM
acknowledges selection after committing the first clipped output state.
A failed prepare, stale ticket or cancellation before reveal keeps Home
selected. After reveal, the acknowledged projection is authoritative.
Number keys skip the relay and go straight to the opening. Motion Off skips
both. Preview remains separate and read-only.

### Dock and slip

The owner approved this motion on 2026-12-24 as variant A of the
[Node switch preview](node-switch-motion-preview.html). Going between Home
and a Node is a move in depth, through that Node's ship. Going between two
Nodes is a move sideways. Both last about 260 ms, in step with the
[shared dock](home-panel.md#shared-dock-motion).

| Switch | Motion |
| --- | --- |
| Home to a Node | The live workspace opens from the Node's painted ship to the full output while the fleet fades in place. A thin cut-corner contour in the focus color leads the edge and fades over the last quarter. |
| Node to Home | The workspace closes into its ship while the fleet fades in. The ship then takes one closing ring (320 ms). |
| Node to Node | The old windows slide at most 64 px (8% of a narrow output) and fade in 150 ms. The new windows slide in from the other side above them. A higher key number arrives from the right and a lower one from the left; unnumbered Nodes follow the numbered ones. |

- The wallpaper and dock stay put. Windows keep their pixel scale and
  receive no new size for animation frames.
- Keyboard focus moves to the destination at once. Apps receive no pointer
  input until the motion ends.
- Another switch redirects from what is drawn; switches never queue.
- Motion Off, disabled GTK animations, a new output size and a replaced
  Panel show the destination at once.
- Default Node opens from and closes into Mothership, without the ring.
- If the Panel does not place the ship within 50 ms, a workspace opens from
  the output center, closes into the ship it opened from, or, between two
  Nodes, fades across in place.

## Fleet arcade trial

- Bare **G** starts the arcade on focused Home. **Escape** restores the
  fleet and its selection. The dock and frame keep their positions. The
  game owns the inner playfield and its movement keys until it closes.
- **WASD** moves the fleet in screen axes. The pointer aims through 360°
  and all three ships turn together, keeping their wing mounts in formation.
  Aim follows the latest pointer inside the arcade, never a global pointer
  stream or mouse grab. Leaving the frame hides the reticle and retains the
  last heading; keyboard focus loss pauses the game and clears held inputs.
- **Q** fires both wing weapons on each ship; **E** fires one wide, brief
  pulse from Mothership only. Holding **left click** also fires the six
  wing weapons; pressing **right click** fires plasma. These buttons
  only act inside the focused arcade field and do not intercept normal
  ship clicks or other apps. Keyboard and mouse holds are independent;
  leaving the field ends mouse firing. The plasma meter displays the existing
  cooldown and each struck enemy counts once. Hull damage tints only
  Mothership; gentle banking does not alter the aim vector.
- Edge chevrons warn of enemies entering from all four sides. Chickens
  drop temporary yolk patches that make steering slippery; pigs lob slow
  mud that briefly reduces speed on contact; dogs throw a bone that
  returns to its owner and can damage only once per throw. Defeating the
  wave advances the counter. Q starts over after game over. Nothing is
  saved or sent to desktopd.
- Draw suited animal enemies in warm tones and the three player ships in
  cyan. Mark aim with a reticle and use a violet pulse for plasma.

See [Home fleet flow](../flows/show-center-map.md) for focus and view changes.

## Native review

Record the candidate, renderer, logical dimensions, output scale, wallpaper
and motion setting. Check a full Home capture and a readable Detail crop
against this contract. Use matched zoom for geometry comparisons.

| Exercise | Expected result |
| --- | --- |
| Start on Home and return from a Node | One pair of 45° frame contours, wallpaper visible, 16 logical px above the dock. The first-entry radar hands off once. Return shows the settled fleet. |
| Enter two Nodes from Home, switch between them both ways, return Home, and switch again before each motion ends. Repeat with Motion Off | The workspace opens from and closes into the right ship, and Nodes slip by key order. A redirect continues from the drawn state. The first key pressed reaches the destination. Motion Off cuts. |
| Resize with several ships, including an unnumbered Node and a long name | Every ship stays inside the frame. The same hull and visible name select that Node at both 100% and 150%. |
| Drag and scroll in empty space and over a hull | Neither gesture moves the view or repositions ships. A drag ending on a ship does not select it. |
| Select, Connect and return Home | One opaque Detail card opens and the dashed route stops short of both hulls. Connect waits for the WM. Returning Home restores selection with Detail closed. |
| Walk the fleet with Tab | Each press selects the next ship in number order with its ring and route and no Detail, then the planets and beacons, then the dock. Space opens and folds Detail, Enter connects, Escape clears. The Home guide switches between the fleet keys and the selected ship's keys. |
| Turn back an empty Node at 100% and 150% | The amber return arrow clears the empty-state label, crescent and rocket. Confirm and observe the dismiss motion: the ship jumps out at the nearest edge. Follow [F-MAP-7](../flows/show-center-map.md#f-map-7) for eligibility and recovery. |
| Select a Bluetooth planet and use its actions | The card clears the planet and Home guide. Both actions wait for BlueZ. Outside a scan, disconnect removes the planet and closes its card. Forget starts on Cancel and removes the planet after confirmation from BlueZ. Check the [device flow](../flows/control-devices.md#f-dev-5) at 100% and 150%. |
| Start and finish a Bluetooth or Wi-Fi scan | Read the purple and green ring fronts over light and dark map backgrounds, including with Motion Off. Connected markers remain. Disconnected paired planets and saved beacons appear during their radio's scan, leave when it ends, and clear any open card and keyboard focus. |
| Pin windows in two Nodes, select a ship and resize | Tiles stay by their ships and clear of Detail, fleet labels, the guide and the frame. The small tile cuts are 45° and the steel-cyan pin stripes stay inset. Compare the full Home fleet and matching crops at 100% and 150%. Follow the [pin acceptance flow](../flows/pin-comms-window.md#f-pin-3). |
| Hover, select and dock an unassigned window, then minimize it | Compare the full map and marker crops at 100% and 150%. Check the installed icon and fallback. With motion on the rim traces once per pointer entry, and Motion Off draws the static rim and selection marks. The window preview is read-only. The dashed line follows the pointer, snaps to the highlighted ship, and clears on release or cancel. The acknowledged drop sends the same icon into the ship. Minimize returns to Home and the window remains in its Node. |
| Hold a window-marker drag over open space, then aim at a ship or its name | Eligible Nodes brighten and settle in about 150 ms. Their hull and label hit positions hold while local activity and the Void orbit continue. A full Node stays dim. The aimed Node shows its ring. Release, Escape and focus loss clear the cues and let the fleet resume. Repeat with Motion Off. |
| Drop a marker into the Void | Check the text-free aperture, fixed drop area, warning corners and shudder at 100% and 150%. Only the grabbed window gets a close request. After unmap, its icon spirals fully into the center before the rim and orbit collapse in place. Check cancellation and Motion Off. See [F-HOME-4](../flows/use-home-inbox.md#f-home-4). |
| Open four concurrent ship requests, including two attempts on the same ship | All four remain individually reachable. Open a row and check the exact task and attempt. Repeat using the keyboard with Comms initially closed. |
| Transfer work from one ship to another, open its goal, then turn Motion Off | The handoff plays once while Home is visible. The step and both endpoint names persist. Compare full Home and the selected Detail at 100% and 150%, including a compact frame and a long goal title. Reconnecting shows the current state. |
| Open Slash, Settings and arcade | Each owns its keys. Dismissal restores Home. The arcade keeps its own movement and aim within the playfield. |
| Preview Atlas from Classic with an active Node, unread count and secured Wi-Fi beacon | The active bar and unread count follow the draft's focus colors. Attention remains distinct, the lock reads on the tag face, and cancel restores the active pack's colors. |
| Open the System Tray in each frame corner | Compare full Home and detail crops at 100% and 150%. The shoulder and tip cuts line up with the pocket, and the card clears the inner frame. Follow [F-TRAY-1](../flows/use-system-tray.md#f-tray-1) for input and dismissal. |
| Exercise Fleet Settings at 100% and 150% output scale | Slide Fleet size from 50% to 150% and verify attached rings and effects follow the hulls. Check the label hit targets and route clearance at both ends of the slider. Toggle Docked and Freely while moving and verify the same anchors throughout settling and departure. Check Transparent, Blur and Color, a 15 FPS cap while roaming, and Save, Reset and Cancel. |
| Exercise the HUD language at 100% and 150% over the bundled wallpaper, Blur and Color | Every name is a tag with the approved cuts and compartments. Hover, select and clear a ship; dock a window; deliver a notice; raise and clear a tray attention item owned by one Node; connect a headset and drop its battery below 20%; lose and regain internet; open and close a window. Each event plays once and settles, nothing loops on the idle map, and Motion Off shows each end state at once. Compare against the [entity events preview](home-entity-events-preview.html). |
| Inspect activity and background blur | Live status, custom icons, motion settings, the relay and both radar backends follow the [visual invariants](#visual-invariants). Check actual frames for each effect under review. |
