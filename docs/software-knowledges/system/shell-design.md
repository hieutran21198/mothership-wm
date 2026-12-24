# Mothership shell design system

Mothership is a spacecraft interface over an ordinary Linux desktop. Its
hardware and display layers give the shell its identity without taking space
or focus from the apps or restyling them. The rules below define the approved
design direction. Use the [concept preview workflow](../../../.agents/skills/mothership-shell-design/SKILL.md#concept-previews)
to explore and review changes.

The [Home Panel](home-panel.md) owns the native dock and its controls.
The [Home fleet](center-map-ui.md) owns the frame, ships and their interactions.

## Theme ownership

A [theme pack](../../../themes/README.md) supplies a palette and a finish for the shell, and the GTK4 client appearance. The shell draws every frame, key, display and ship from that data. A pack does not supply pictures of shell parts, so each pack re-skins the whole shell, and native paint code takes its colors only from the palette. The compositor owns hit geometry and the Panel owns interaction and reduced-motion timing.

The `machined` finish draws opaque metal: a lathe sheen, a light top edge, a dark lower lip, slotted fasteners and engraved lettering, with displays recessed into it. Its 45° cuts follow the shared chamfer recipe at every size and output scale. Under this finish:

- The Home fleet frame is a plate around the map. Its header bar carries the scope label and seats the tray; map content lives in the opening.
- Each window has its own rim. The focused frame is the lit title metal with dark lettering, and an unfocused frame is the flat inactive tone. Focus marks are inlaid in the rim in the pack's metal focus color. In every pack, window focus marks are drawn only when the focused and unfocused frame tones match; when they differ, the tone change alone marks focus. A group is a plate around a recessed dark well.
- Keys are raised caps. A latched key sinks to the dark well and lights its glyph. Keys retain their edges at compact widths.
- Node Detail is a card with a header plate, a chart sheet and a dark register. Comms is a case around its display. Both keep the layout and rows of the glass finish.
- Ship labels are printed on the map with a leader. Analog displays stay glass.

The [Atlas preview](atlas-shell-preview.html) is the reviewed reference for the Atlas pack.

## Proposed direction: CNC re-frame

**Status: exploration, not approved.** This direction responds to the need for
stronger physical mass in Atlas. The existing component rules remain in force
until a functional-scale concept is reviewed and the affected contracts are
updated. The generated image studies convey material intent only; their layouts,
oversized corners, fictional data and dock placement are not design references.

### Material and construction

Make Atlas read as an assembled, precision-machined chassis. Use firm, planar
surfaces and crisp, straight 45° cuts, including on mechanical buttons. Depth
comes from a small hierarchy of surfaces: a structural plate, a raised shoulder
or fitted overlapping plate, a recessed wall, and the instrument or control
that occupies the recess. Light comes from the upper left. A short contact
shadow belongs where one part actually meets or overhangs another; it must not
become a continuous decorative outline. A face changes tone as a plane, rather
than gaining stacked bevel strokes. The visual result should read at normal
desktop size as well as in a magnified crop.

Keep the existing outer bounds, opening, client geometry and hit targets.
Use the available header, shoulders and inner edges for local relief. Do not
thicken the whole frame, introduce protruding pods, or cover the scene to make
depth visible. Fasteners, grain and engraved labels are subordinate to the
geometry and do not substitute for it. Analog surfaces remain distinct from
mechanical hardware; do not frame every overlay in metal. Classic keeps its
glass finish and interaction rules.

### Apply to actual surfaces

- **Fleet:** explore a fitted corner and header-to-rail junction in the existing
  machined plate. The map opening, tray, wallpaper and 16 logical px dock gap
  remain governed by [Home fleet](center-map-ui.md). Compare tray positions,
  compact widths and Comms open and closed.
- **Comms:** treat the existing case and display as an installed communication
  instrument. Show a fitted header, case shoulder and recessed conversation,
  while preserving the real conversation, composer, options and approval flows.
  Comms reflows the fleet; it is not a generic channel list.
- **Systems:** study the real sound, network, power and Bluetooth board layouts.
  Clarify hierarchy with an instrument face, readable gauges and controls; do
  not assume all modules have the same contents or wrap each readout in metal.
  Preserve adaptive sizing, keyboard focus and the board's existing unfold.
- **Window chrome:** explore the header, action pocket and client opening as
  related machined planes. Preserve the [window frame](window-frame.md)
  controls, focus inlays, footer, four-pixel client padding and client sizes.
  Check focused and unfocused windows and group members together. Never paint
  relief over app content.
- **Mechanical controls:** use sharp, role-sized chamfers and fitted surfaces,
  including compact buttons. Preserve focus, pressed, latched and disabled
  distinctions and fixed hit geometry. Analog Open Corners controls remain flat.

### Rendering and review

The current Fleet plate is painted in `apps/panel/map-intro.c`; Comms uses
`apps/panel/coordinator-preview.c`; Systems draws its board in
`apps/panel/systems-board.c`; and the WM draws window chrome in
`apps/wm/window-chrome.c`. `internal/shellpaint` already supplies palette-based
contours, bevels, metal, wells, inner shadows and key travel. First test how
those primitives compose at the real junctions. Add a shared procedural
primitive only when multiple real surfaces need the same construction. Keep
geometry in logical pixels, palette-derived colors and theme/scale cache
invalidation. No image-based shell frames or frame data over IPC.

GTK 4 can place Cairo drawing in its snapshot scene; invalidating a widget
discards its cached render node. Design static material so state changes do not
force unnecessary work, and measure the actual affected drawing path rather
than assuming a cache or a clip improves performance. See the
[GTK drawing model](https://docs.gtk.org/gtk4/drawing-model.html) and
[Cairo clipping FAQ](https://www.cairographics.org/FAQ/).

Before implementation, show a functional-scale procedural concept in the full
existing desktop and matched current/proposed crops of Fleet, Comms, Systems
and window chrome. Include compact and normal layouts, real controls, focus and
representative states, plus Atlas and Classic behavior. Identify simulated data
and any unmeasured geometry. Review cuts and fitted gaps using the shared
chamfer recipe. After approval, update only the affected owning contracts and
verify native captures at 100% and 150%, input, reduced motion, idle redraw and
performance in an authorized session. A concept does not establish native
acceptance.

## Foundations

Use these named roles across shell components rather than choosing a new
shape or palette for each piece.

| Role | Reusable rule |
| --- | --- |
| **Edge / shoulder** | Keep uncut corners square. Use the shared chamfer recipe for cuts on shell hardware, buttons, display bezels, and Map edges. Do not apply it to native app surfaces. |
| **Surface / metal** | Use one rigid matte graphite body. Express CNC-machined depth with one narrow light-catching top lip and a darker bevel face immediately below. Use the same contour for the lip and inset seam. Keep their light direction and weight consistent. No chrome on the top or sides, thick glow, rounded rails, separate pods or protruding keycaps. |
| **Surface / glass** | Use a darker tinted inset face for analog readouts and overlays. Share the angular edge language with the metal. Keep labels and guides sharp. The [Map background](center-map-ui.md) has its own wallpaper and color choices. |
| **Ink / text / signal** | Use high-contrast primary labels, quieter descriptions and a restrained cool accent for meaningful readouts and active states. Keep text and icons distinct from the edge treatments; don't rely on color alone to identify an action or status. |
| **Space / clearance** | Cut a recess only for a named receiving component. Size and position the pocket and occupant together, with a common orientation and axis as appropriate. Make the occupant visibly use its pocket. Keep positive, visually even clearance between independent contours so they never touch, join, or overlap. Preserve usable viewport space and readable controls. |

Use Black Ops One for shell screen and module titles and the displayed Node
identity (ship label and Detail heading). Use Chakra Petch for
body text, controls, shortcuts, telemetry, notification content and window
titles. Keep custom ship label fonts configurable.

Show essential text in the interface itself. Do not add hover tooltips to
Mothership controls. Keep accessible names on icon-only controls.

Keep two distinct surface families:

- **Mechanical hardware:** Home Panel, Home Panel Settings, and the outer
  bezel of Center Map. Use physical controls and continuous machined
  contours. Do not replace the hardware skin with projected glass.
- **Analog displays:** Map Settings, Slash, Node Switcher and notifications.
  Use cool glass
  and thin projected outlines or separated 45° corner marks as prescribed by each overlay. Keep foreground controls
  and type sharp. Do not add physical depth or a raised metal frame.

Share neutral primitives such as glyphs and chamfer geometry. Buttons,
borders, backgrounds, hover and focus treatments belong to their own
family. A mechanical bezel may enclose an analog display without sharing
its chrome.

Use mechanical buttons in the Home dock and Home Settings. Use one chamfered
face for square icon buttons and wider text buttons. Idle shows a shallow
lower face. Hover raises the contrast at the top edge. Press darkens the face
and lowers only the glyph or text by 1 logical pixel. The top lip recedes into a narrow inner
shadow; press settles in 60 ms and release in 105 ms. Respect reduced motion.
The outer contour, layout and hit target
do not move. A toggled control retains a cyan edge. Keyboard focus has a pale
inset outline. A primary action such as Save may have a cyan edge but does not
latch. Keep Map Settings and other analog buttons independent.

### Open Corners buttons

Use Open Corners for discrete buttons inside analog surfaces. Rest uses a
flat, faint blue-black tint with no border. Hover adds four short 45° corners.
Visible keyboard focus uses the same marks with a brighter stroke and
soft glow. Press changes only color. Keep the shape, icon, layout and
hit area fixed. On keeps a persistent tint and changed glyph or selected
control, without adding a border. Disabled lowers contrast and does not
react. Do not resample a blur for an individual button.

### Analog item highlights

Within the analog family, Slash results and Notices board entries share
one item treatment. Hover or selection shows local background blur with a
darker tint and four small, separated corners. Do not sink, scale, or shift
the item on press. Fade only the highlight opacity (150 ms in, 180 ms out)
with ease-in-out. Keep the blur radius fixed and respect reduced motion.
Hover does not change selection. The owning view controls content and actions.

### Slash prompt

Approved 2026-12-09 ([preview](slash-prompt-preview.html), direction B).
The prompt is one glass pane; the entry paints no box of its own. A fitted
well 6 px inside the pane holds the amber `/`; its cut is the parallel
inset of the pane corner. Chosen terms read as a path, `nodes › rename ›
alpha`, with no boxes: the first term in accent, the rest in display text,
each followed by an edge-colored chevron. The term Backspace removes next
takes the focus color and a 2 px underline. A seam separates the right
compartment, which shows the current scope (Home or the Node name) and an
Enter key that lights in focus only when Enter runs a command now. The
caret uses accent.

### Shell sizing and mounted modules

- Start from the shell's default size and the active bottom anchor. Content
  inside the shell, such as buttons and window previews, can raise the
  resting height of its own compartment to fit the content and padding.
  Do not raise adjacent compartments just to match it.
- A mounted module, such as Telemetry, aligns to its host but does not
  contribute to the host's size. It can project above the shell without
  moving the shell's contour or resizing its host compartment. A readout
  fitted inside an existing compartment may share that compartment with
  previews without changing its outer dimensions. On narrow
  viewports, compact or hide the module before it covers shell content.
  [Now Playing](home-panel.md#now-playing) adds an inline compartment when
  media is available in the active view. It can widen the rail within output clearance.
- Review at the same viewport and scale with the mounted module on and
  off. The base contour, bottom anchor, button bounds, and preview tray
  bounds must match for mounted modules that do not set the rail width. Check
  that the module clears both the controls and
  the expanded preview states. Verify a maximized client keeps the same
  bounds and receives clicks outside the shell in both cases. Measure the
  panel's resting geometry,
  not the bounds of the floating module or a hover animation.
- A maximized standalone Node window or the outer frame of a group with a
  maximized member meets the top edge of the resting rail. The dock uses
  [zero bottom gap](home-panel.md#home-panel-settings) in this state.
  With [standing tray cards](home-panel.md#preview-height) it stops at the
  cards' top edge instead, so they never cover it.
  Hover animations do not reserve workspace height.
  The Node keyboard guide is painted behind app windows. It is
  noninteractive and never covers an app, even if their bounds overlap.

### Responsive layout

**Status: proposed 2026-12-09, awaiting owner approval of the thresholds.**

Lay out every shell surface mobile first. Size classes come from the
output's width in logical px, after scaling:

| Class | Width | Layout |
| --- | --- | --- |
| Mobile | below 600 | The base layout: one column, full-width boards with a 12 px gutter, stacked controls and actions that wrap. |
| Tablet | 600–1023 | Adds columns or a side-by-side pane where content gains from them, such as 3-card grids. |
| Desktop | 1024 and up | Adds the widest arrangement, such as 4-card grids and split Comms, capped at the surface's maximum width. |

- Design and build the mobile layout first, then add to it at each larger
  class. Never squeeze a desktop layout down. Each step only adds columns,
  panes or width.
- On a short output (below 700 logical px tall), use the smaller class's
  vertical density. Scrolling content gives up rows first, and the title
  and footer actions stay visible.
- Every class keeps the same controls, keyboard paths and focus order. A
  smaller class may wrap, scroll, or collapse secondary text, but it never
  hides an action or requires horizontal scrolling.
- Concept previews and native review show all three classes. Reference
  viewports: 390 × 844 (mobile), 820 × 1180 (tablet) and 1280 × 800
  (desktop).
- Open decision: the 600 and 1024 thresholds. Current surfaces switch to a
  compact layout below 900 px wide or 700 px tall. They move to these
  classes when next changed.

### Shared chamfer recipe

1. Use one straight 45° diagonal with zero radius and sharp endpoints.
   Verify equal absolute x and y runs. Mirror counterpart cuts and their
   decoration. Round only when the owner expressly requests it.
2. Size local corner cuts deliberately and keep them small for their role.
   Match the angle across components, not their cut lengths. An exposed
   rail corner, a viewport edge, and the reflected center recess are
   different boundaries. A layout transition must not set the size of
   exposed terminal cuts or require cutting an uncut edge.
3. Build the inset by shifting each outer edge along its perpendicular
   by the same distance and intersecting adjacent shifted lines. This
   keeps the bevel parallel through the junctions. Use one thin seam or
   highlight with sharp endpoints, not layered strokes to patch a corner.
4. Stop a fitted seam where the two facing surfaces stop. Do not wrap
   around an exposed end or leave an overhanging spur. When there is no
   mating edge, trim the end cleanly or use its own short inward chamfer.

## Keyboard navigation

The [interaction model](interaction-model.md#rules) owns the keyboard
rules; this section applies rule IM-4 to shell-owned views.

- Directional navigation accepts both the arrow keys and **W / A / S / D**
  (up / left / down / right). Guides show W A S D.
- **Tab** goes to the next target, **Enter** does the main action,
  **Space** peeks or toggles, and **Backspace** removes. **Esc** closes one
  layer, and the key that opened a surface closes it.
- When an editable field has focus, let it receive **W / A / S / D** as text
  and let the arrow keys move the caret, navigate suggestions, or adjust the
  value as appropriate. Do not intercept either set of keys for shell
  navigation while typing or composing text. Meta + key still reaches the
  shell from a field.
- Apply these bindings only in the active shell view, not to client apps or
  as a global key grab.

## Components

### Panel rail and controls

- One continuous rail along the bottom edge, with two raised ends joined by a
  broad recessed center. Run the outer shoulders level to the screen edges;
  do not add unoccupied dips or ornamental cuts at the ends. Keep the metal
  itself clear of extra controls and readouts. The open space bounded by the rail and Map holds the separate
  CPU/RAM display. Let the planet and Map remain visible.
- The [Home Panel](home-panel.md#geometry) defines the controls in each wing.
  Use legible, nearly flush inset controls with recognizable icons and
  accessible labels. Show discernible keyboard focus and toggle state.

### Settings scales and switches

The [Home Panel Settings](home-panel.md#home-panel-settings) bay uses these
controls; other settings plates may adopt them.

- **Scale.** A recessed slot with ten engraved ticks, an amber fill from
  the start to the cap, and a raised cap with a grip line that shares the
  key bevel. Engraved end values sit under the slot. The exact value stays
  editable in a recessed readout to the right of the name, with the unit
  inside the well. A wheel over a scale scrolls the form and never changes
  the value. A disabled value dims the fill and the cap.
- **Slide switch.** One recessed well holds OFF and ON. The raised cap
  covers the word that does not apply, so the shown word is the state; ON
  shows lit in amber. The switch has the switch role and its checked state.
- **Rail.** Section keys sit in a recessed pocket and latch sunk with
  amber text while their section shows. Each carries its engraved number.
- The cap, readout and switch faces are drawn in code from the shared paint
  helpers on both finishes. The GTK widgets underneath keep the hit boxes,
  focus and accessible names.
- Keys follow the [settings scale exception](interaction-model.md#implementation-status).

### Telemetry

- Center one CPU/RAM display in the pocket formed by the mirrored rail
  and Map contours. Size it with the pocket so it visibly uses the space
  while leaving equal clearance at the straight and corresponding angled
  edges. Derive the pocket by moving the display bezel's outer edge lines
  outward by the same perpendicular distance and intersecting them. Keep
  the Map and rail reflected; the open side transitions need no sidewall.
  Keep paint, including strokes, inside the measured boundaries. The
  display stays on its own layer, not mounted in the metal. Use small straight corner
  cuts and a thin cool graphite seam. No rounded capsule, metal block,
  or extra controls.
- Show individual CPU core bars, a RAM used/total meter, and clear NET
  download and upload rates with units. Keep all three legible in the same
  bezel; omit miniature plots if they crowd the readouts. The eight bars,
  `7.8 / 16 GiB`, and NET rates are illustrative, not live values.

### Home fleet

Retain the outer bezel above the dock, with the wallpaper visible between
ships. The [Home fleet UI contract](center-map-ui.md) defines the native
contours, clearance, bounded placement and Node Detail.

### Native window frame

The [Flow window frame](window-frame.md) owns title, chrome, hit targets and visual review.

### Node callout

- Preserve three rows: title, short purpose description, and open-app icons.
  Show an empty state when no apps are open; do not invent app icons.
- Preview is read-only and never connects; Connect is an explicit view switch. Do
  not take app focus merely because an overlay or preview appears. The
  [Node layout](../flows/view-node-layouts.md) and [Command Center](../flows/use-command-center.md)
  flows own current behavior.

### Node switcher

Vector Strip uses one centered, cool translucent surface above the scene.
Use a single thin 45° contour. Keep the rail and app geometry fixed. The
strip is paint-only and does not change focus or intercept pointer input.

Use one horizontal row of [Node glyphs](center-map-ui.md#visual-invariants)
and names. Show `Current` and `Empty` where applicable. A cyan tint and
four small separated corners mark the highlighted destination. Keep its
position in the list visible and show its short description and live window
count below. On narrow outputs keep the highlighted Node in view. If the
tile truncates its name, use the readout to show the name and count.
Use a compact keyboard guide for next, back, switch and cancel. The
[Node switch flow](../flows/view-node-layouts.md#f-view-7) owns the gesture.

## Design inspiration

| Source | Borrow | Avoid |
| --- | --- | --- |
| [Rocinante screen graphics in Rhys Yorke's interview](https://www.pushing-pixels.org/2021/09/04/the-art-and-craft-of-screen-graphics-interview-with-rhys-yorke.html) | Keep the physical frame distinct from the display and the world behind it. | Do not copy screen readouts, fictional telemetry or exact artwork. |
| [NASA Discovery Flight Deck Panels](https://science.nasa.gov/3d-resources/discovery-flight-deck-panels/) | Make separate controls read as one installed assembly. | Do not borrow the control density, mechanical switches or legends. |
| [teenage engineering TX-6](https://teenage.engineering/products/tx-6) | Use the compact CNC aluminum construction as a reference for matte machined metal and a light-catching chamfer. | Do not copy the mixer layout, knobs, raised controls or branding. |

## Agent review

Review the proposed view against the component rules and the current shell.
For an overlay, compare open and closed states in the same viewport.

1. **Full viewport:** Check that the main scene still dominates. Confirm the
   wallpaper, independent layers and surrounding layout stay intact outside
   the requested change. On Home, verify the fleet stays inside the frame
   and the dock keeps its clearance when the output resizes.
2. **Detail crops:** Compare affected corners at the same zoom. Measure
   equal absolute x and y runs for 45° corners,
   small cut sizes for their roles, and constant perpendicular spacing
   through the inset. Check one clean line, sharp endpoints, and square
   uncut corners. Check equal break x coordinates and mirrored distances
   for the Map recess. Check that the named display uses the pocket and
   measure the same perpendicular painted-edge gap at the top, bottom and
   all four matching diagonals. Do not use bounding boxes or stroke
   centerlines as the measurement. Flag unavailable measurements.
3. **Controls and data:** Read the labels at viewport scale. Verify the
   controls against their component contract, along with data legibility
   and the Node empty state. Flag sample data and any design deviation.
4. **Native rendering:** Favor static shell-owned material and a
   preblurred shell backdrop over live app-surface blur or capture.
   Check idle redraw in the running shell.
