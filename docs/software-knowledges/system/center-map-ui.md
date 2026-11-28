# Home fleet UI contract

Home shows the fleet as soon as desktopd acknowledges Home. Keep the outer
frame over the wallpaper, with its painted bottom 16 logical px above the
[Home dock](home-panel.md). The frame has two thin parallel 45° contours
with a 5 logical px inset to the inner steel edge. Clear and Frosted both
show the session wallpaper. The interior has no grid or minimap.

Fit Mothership, every named ship and its label inside the current frame.
Reserve space for the Home keyboard guide. With Motion Off each ship keeps
its slot, and adding or removing a ship keeps the relative order of the
others. Resize recalculates ship centers, route endpoints, labels, Detail
placement and hit targets in logical coordinates. A long label can use an
ellipsis in a crowded slot. Detail shows the full Node name on one or two
lines. Dragging, scrolling and pressing M never move ships or the view.

### Roaming fleet

Owner-approved 2026-11-28. With motion enabled, once the opening radar has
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
- A newly created Node launches from Mothership: a ring opens on
  Mothership and the ship travels to a free spot with an ease-out (about
  1.6 s), growing to full size; its name fades in on arrival.
- A deleted Node flies back into Mothership (about 1.25 s, ease-in-out),
  shrinking as its name fades out, and a ring closes on Mothership as it
  docks. It takes no clicks on the way home.
- A change made away from Home, or while Home is paused, plays on the next
  focused Home. Focus loss, overlays that pause the route, the radar, Arcade
  and an occluded output freeze the fleet in place. Motion Off returns every
  ship to its slot at once, with no launch or docking.

Click a hull or its label to select it, open Detail and draw the named
Node's dashed route to Mothership. Escape or a blank click clears the
selection. Dragging across a ship cancels the click. Shell popups and the
dock take pointer priority over the map.

Open **Fleet Settings** from **Home Panel Settings** (comma). Keep the
chamfered settings panel and reachable footer. Changes to the border,
spacing, glass and motion preview on Home. Reset previews defaults, Cancel
or Escape rolls back, and Save writes the chosen values.

- Show the real Node name, optional description, Running time and Last active
  when available, and icons for identifiable mapped member apps in one opaque
  card with paired chamfered contours. Running time and Last active share one
  row with clock and pulse icons. Show “No windows open” only when live
  membership is known empty. Do not show dummy fields, agent slots, or
  notification and volume controls in the card. The one exception
  (owner-approved 2026-11-27) is the **Silent running** action: an analog
  Open Corners button with a crescent, 8 logical px left of Connect and the
  same size. On keeps the persistent tint and fills the crescent. Clicking
  it toggles that Node between Off and its last enabled mode and sends the
  command packet at once; see [Show ship status](../flows/show-ship-status.md).
- Anchor Detail to the right of the selected marker and its label. Fall back
  to the left, below, or above if the card does not fit. Keep its painted rim
  inside the Home frame. On small outputs the card can overlap its anchor.
  World content must not show through or receive card clicks. Hide Detail
  during the radar, Arcade, and Connect relay; Disconnect restores selection
  without opening it. Click the selected Node again to reopen it.

### Default Node detail

On Home, click the Mothership hull or label to open the existing
Detail card beside it when Default Node is enabled. Title the card
**Mothership** and identify its contents as **Default Node**. Use the live
[Inbox membership](../artifacts/domain.md) for the window count, mapped app icons and the
existing empty state. Show activity times only when available for Default Node.
Keep one Mothership marker at the route origin. Selecting it clears the named
Node route and keeps Home selected.

Connect and Enter use the existing Default Node entry, with the same outcome
as key 1. When Default Node is disabled, the Mothership marker still serves
as the route origin and does not open Detail.

Verify with a mapped Inbox app, after assigning that app to a named Node,
and with Default Node disabled. Resize with Detail open and check the card
and its Connect action stay inside the frame.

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
45° cuts and short inset amber stripes. Fit the live window image inside
the tile at its source aspect ratio. A short click opens the pinned window
through the [pin flow](../flows/pin-comms-window.md). The image itself stays
read-only. Detail and shell overlays have pointer priority.

## Visual invariants

- Paint the frame, first-entry radar, activity zones, ships, annotations,
  routes and Detail in the fleet HUD. The Home guide and controls belong
  to the shell layer. Use the [original reference assets and reviewer
  checklist](center-map-references/README.md) for the contours, ship
  silhouettes, card and relay glyphs.
- Give each layer one render owner in each animation phase or backend.
  Retire the outgoing retained paint when switching owners, in the same
  state transition that enables the replacement. Stopping its updates is
  not retirement; the last snapshot can remain visible.
- Treat outer keyboard or pointer focus as input eligibility, not view
  selection. Cancel held actions when focus leaves; resume only fresh
  input when it returns, without restarting Home.
- Use the approved [fleet marker sheet](center-map-references/Mothership-fleet-markers-draft.png):
  Mothership has a broad dual-engine hull and the default Node a narrower,
  taller-proportioned single-engine hull. Both are viewed from above (the
  hull may turn toward its travel direction while roaming) and
  use angular cyan steel lines and dark filled planes without an idle ring
  or glow. Their proportions stay distinct at each supported output scale. A selected Node
  has a brighter label and a circular dashed ring. The dashes rotate clockwise
  while Home has focus and motion is enabled. They hold still when motion is
  paused, including during a relay. Custom Node SVGs keep their artwork and
  scaling inside the same ring. Check
  actual painted contours and retain idle contrast over light and dark wallpaper.
- **Unread badge** (owner-approved 2026-11-28, option A in the
  [Unread badge preview](notification-badge-preview.html)): a 15 logical
  px chamfered tag 6 px after the name, centred on the name's cap height.
  It has 3 px 45° cuts at top-left and bottom-right, a 1 px lavender
  `#B39DFF` edge on dark violet glass and an 11 px semibold shell-font count
  (above 99 reads 99+). It fits the label's 34 px badge reserve and adds
  no glow, motion or hit target.
- Two activity states are approved in addition to idle, unread and
  selected (see the [Fleet Ops preview, scene 1](fleet-ops-preview.html)
  and [Show ship status](../flows/show-ship-status.md)). **Comms**: three
  short arcs ahead of the bow while a member app plays audio; static with
  Motion Off, struck through when the Node is muted. **Cloaked**: Silent
  running dashes the hull outline and draws the planes at about 50%
  opacity. Neither adds an idle ring or glow, hit target or size change.
  Labels, the unread badge and the selection ring keep full contrast.
  A custom Node SVG is painted at half opacity when cloaked. A change
  made away from Home arrives as a cyan command packet from
  Mothership on return to Home; see
  [Show ship status](../flows/show-ship-status.md). Both states are
  implemented.
- **Music** (owner-approved 2026-11-27; redesigned 2026-11-28, see the
  [Music bass preview](music-bass-preview.html) at maximum intensity)
  replaces comms arcs for music streams; calls and other audio keep the
  arcs. It is the one approved exception to “no ring, glow or size
  change”: a fixed 52 logical px circular zone at 1× with a faint tint, an
  engine plume that follows the track's sub-bass, one circular wave per
  kick and a 32-tick VU halo that turns with the hull. It is limited to music,
  paints under every ship, label, route and badge, keeps 3 px clear of
  its own Node's name, adds no hit target and never moves the marker,
  label or route endpoints. Waves move only with motion; muted is still
  and struck. Details are in [Show ship status](../flows/show-ship-status.md#f-ship-4).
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
  360 logical px/s, fading with distance; four transponder ticks circle the
  hull. Rings are drawn as GPU borders, never as a frame-sized Cairo
  surface, and take precedence over any Mothership music effect
  (Mothership has no Music zone today).
- **Nearby bubbles:** a bubble pops up at a random free spot when a sonar
  ring reaches it, and stays still. Named bubbles carry the class
  glyph and name; unnamed ones are small and empty. They burst when the
  scan ends.
- **Planets:** connected paired devices stay visible on Home. Show
  disconnected paired devices during Mothership's Bluetooth scan and
  dismiss their cards when their planets leave. Each planet has an 18 logical
  px radius at 1×, a
  tilted orbit ring for the battery level (amber at 20% or less), its
  glyph and name. A connected planet is alive: surface spots drift across
  the disc (8 s a turn) and a small moon circles on a wider tilted orbit
  (5.5 s a turn), hidden behind the disc on the far half. Every 3 s a
  pulse runs between it and Mothership on a dotted link that shows only
  while the pulse runs, fading in and out. A landing pulse kicks the
  planet about 8% larger on a damped spring, wobbles its ring and sends a
  small wave out; sending one back squeezes it slightly. On disconnect the
  pulses end. During a scan the planet stops turning and its moon fades.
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
  ruler), with a lock, SSID, signal bars and ×N access points; its light blinks
  at its band's rate. A saved network appears dim as soon as the scan lists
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

## Connect and Disconnect

- Mothership occupies the fleet's first slot and supplies the origin of
  every route. The dashed line and both relay glyphs use the same endpoints
  as the painted ships. With motion enabled the dashes move toward the
  selected Node. Focus loss pauses the phase. Deselecting, leaving Home
  or starting a relay stops the dashed animation.
- Animated Connect asks the WM to prepare without projecting the target or
  changing focus. Draw the signal outward. The monitor returns and the line
  becomes solid only after preparation is acknowledged. After it returns,
  retract the Home fleet around viewport center as the WM expands a
  centered clip over the real workspace. Do not capture the workspace or
  reconfigure clients for animation frames. Keep the wallpaper still; late clients join normally when they map.
- Disconnect returns to Home with the most recently connected Node selected and the route dashed again. Do not animate a
  flying icon when returning.
- Switching directly from Node A to B uses the same acknowledgement.
  A rejected switch leaves A selected. If WM fails to acknowledge or
  disconnects, the result is unknown; do not render B as connected.
- Key 1 is reserved for Default Node, represented by the Mothership marker. Named
  Node keys 2–9 match their labels. The key is the saved named-Node slot
  plus one; saved records do not change. Named Nodes beyond the first
  eight shortcut slots remain available on Home and in the command
  palette. Deleting another Node does not shift assigned keys.
- On focused Home, unmodified top-row keys use these same numbers. Empty
  slots do nothing. Unmodified numbers in applications and editable shell fields remain ordinary input.
- In a focused Mothership session, Win + top-row 1–9 jumps to the same
  numbered Node from Home or an app. A missing slot (including
  Win+1 when Default Node is disabled) keeps the view and focus unchanged and records a System notification for the
  current view. Its toast follows the notification settings. An outer
  compositor can reserve the chord before it reaches Mothership.

The outbound signal takes about 150 ms, then waits without redrawing if
preparation is late. The monitor returns in about 180 ms. The WM
acknowledges selection after committing the first clipped output state.
The approximately 200 ms reveal does not scale app buffers. The WM
blocks input to apps until the clip is fully open. A failed prepare,
stale ticket or cancellation before reveal keeps Home selected. After reveal,
the acknowledged projection is authoritative. Motion Off and number keys
use the direct path. Preview remains separate and read-only.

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
- Use the [Space Ops draft](center-map-references/Mothership-Space-Ops-draft.png)
  for the suited-animal silhouette, four-sided warnings, and aim cue. The
  concept's right-side profile, arrows, and illustrated counters are not
  game UI. The [Q/E draft](center-map-references/Mothership-Fleet-Arcade-QE-draft.png)
  still owns the three-ship weapon roles.


See [Home fleet flow](../flows/show-center-map.md) for focus and view changes.
