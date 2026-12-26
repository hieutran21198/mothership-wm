# Home Panel

One GTK dock with a bottom-centered display serves Home and the active
[Node Panel](#node-panel). It shares Mothership's existing shell window and
is not a separate window manager or application. The shell retains only the visible dock and open-control input
regions; the rest of the desktop remains available to its current view.

## Geometry

The Panel sets the dock width from the logical output and the active view.
Center the display on the output. Size each wing to its own controls, so
the rail extends farther on the side with more buttons. Both modes use the
same 62 logical px height, bottom anchor and housing. Leave at least 12
logical px of output clearance on either side.

Home fits a 492 logical px telemetry bay, including a 7 px inset at each
side. The fitted wings make the base rail 736 logical px wide.
On a narrow output, reduce the bay before compacting the buttons, gaps and
insets equally. Keep every control reachable.

| Part | Normal-width recipe |
| --- | --- |
| Rail | The Node Panel silhouette: one opaque graphite outline with paired, parallel thin strokes that climbs from each wing into the raised center display with one 45° shoulder. Each cut has equal horizontal and vertical runs. Keep the positive end and seam gaps from the [shell design system](shell-design.md). |
| Actions | Reload sits on the left. Systems, Lock and Notices sit on the right. Each button face is 44 × 36 logical px at full size. Leave 13 px at both ends of each wing and 8 px between its buttons. |
| Readout | 51 px high, painted directly in the recessed display with no box of its own, at the same vertical offset as the Node telemetry. Quiet ink. Separate Health, CPU, RAM, NET, and time/date. On Home, CPU / RAM, NET and the time are [readout openers](#actions-and-readouts); the Health lamp and Node telemetry stay paint-only and never take focus. |
| Frame gap | The Home fleet frame ends 16 logical px above the painted top of the panel at every supported width. The frame follows the saved Panel gap. |

### Shared dock motion

Entering or leaving a Node reshapes the shared dock. Over 260 ms with one
ease-in-out curve, the rail, display edges and telemetry move between the
two shapes around the fixed center of the display. The bottom anchor and painted top
stay put unless the gap differs. Wing faces hang from the outer edges and ride them. A face that
changes sinks 8 px into the rail and fades during the first half; its
replacement rises during the second half. The bell keeps the outer right
slot in both modes and does not sink. Without a Node readout, telemetry
fades in place during the first half. The Node preview lane, `+N`, launch
offer, keyboard guide and telemetry layer appear only after the shape
settles, and leave as soon as the dock starts back toward Home. When only the
rail's width changes inside a Node, as Now Playing comes or goes, the
preview lane stays and rides with the rail; its thumbnails never reload.
When the [panel gap](#home-panel-settings) changes in a Node, as focus moves to or
from a maximized window, the whole dock glides to its new height over the same
time and curve. The preview lane, telemetry, keyboard guide, toasts and open
popups ride with it, and Now Playing stays shown. Home applies a new gap at once.
The Home key guide likewise waits for the Home shape to settle. Another
switch reverses from the drawn state. A new output size, or disabled GTK
animations, applies the shape immediately. Input follows the drawn dock.

Use accessible button labels. The [System Tray](../flows/use-system-tray.md)
opens from the [Home fleet frame](center-map-ui.md#system-tray). The fleet frame stays aligned with the output when
the dock width changes. Dock controls and open overlays take input above it.

## Now Playing

[Now Playing](../flows/control-media-playback.md) adds a section at the right
end of the analog tray when the view has an eligible source. Expand the rail
into available output space before sharing the existing bay. The full section is
424 logical px and grows by up to 40 px on wide outputs. The track opens the
expanded player, which offers a source chooser when several players are
available. When the last eligible source clears, the rail returns to its base
width. Source windows stay in their Nodes and appear in the normal preview lane.
While the focused window shows its own [media deck](window-frame.md#media-deck),
Now Playing is hidden and the rail keeps its base width.

The section fills the 51 px display height. Use the Ambient design
(owner-approved 2026-11-30):

- One row holds 36 px artwork with the track and artist, then previous,
  play or pause, and next, then elapsed and total time. Play keeps a cyan
  glyph. The artwork opener and transport rest bare on the glass, without
  the analog tint; hover, focus, press and on keep [Open Corners](shell-design.md#open-corners-buttons).
- A full-width seek strip runs along the lower edge from the start of the
  labels. It marks the playhead with a 45° diamond.
- The spectrum paints faintly behind the glass over the same span. Bars
  before the playhead are brighter. Sub-bass lights the floor of the glass,
  and each kick briefly lifts the bars, with the low bands highest.
- On a narrow output, the compact section keeps the artwork, labels and play
  with a progress line under the labels. Drop the labels, then play, before
  the section covers telemetry or the Node preview lane.

## Home Panel Settings

Center the double-chamfered popup above the live telemetry with a 16
logical px gap. Match the readout width. When the readout is narrower
than the plate minimum, keep the form at that minimum, capped by the
logical viewport: 720 logical px on desktop, 680 on tablet and 312 on
mobile. The contents may scroll on a short output while the footer
remains available. The approved [concept preview](home-panel-settings-preview.html?style=2&sec=load)
shows the layout (direction A with the Scales bay, approved 2026-12-09).

The plate is an indexed plate. A recessed rail of section keys sits
beside one section bay: Layout, Load bay, Wallpaper and Toasts, each
numbered, then **Shortcuts ↗**, **Window Rules ↗** and **Display ↗**.
Display is last so that its absence outside native mode leaves no gap.
On mobile the rail becomes a 3-column key grid above the bay. Only the lit
section shows in the bay, under one engraved caption line. Settings opens
on Layout. The link keys open their own pages, as below.

- **Layout:** Keyboard guide, **Cursor size** and **Panel gap**.
- **Load bay:** Keep open, then **Quiet below** CPU and RAM. A row hides
  only when it is under both limits; 0 turns that limit off.
- **Wallpaper:** the active wallpaper summary, **Wallpaper & Slideshow ↗**
  and Video wallpaper.
- **Toasts:** Current Node, All Nodes or Off, with one line that says what
  the choice does.

Each on/off setting is a slide switch. Each number is a machined scale
with engraved end values and an editable readout. CPU and RAM scales are
logarithmic, so small limits stay usable on the wide range. The
[shell design](shell-design.md#settings-scales-and-switches) owns how
they look and the keys they take. Panel gap sets the space
between the dock and the bottom of the output in Home and in Nodes. It
accepts 0–64 logical px and defaults to 22. Save applies
`home_panel.dock_gap` immediately. When the active window or a group member
is maximized, the dock sits against the bottom of the output and the window
or outer group frame meets the top of the dock. Restoring or focusing a
regular window brings back the saved gap. Cursor size ranges
from 16 to 64 logical px (default 24). Save updates the Mothership
pointer immediately and keeps the value for the next session; Cancel
leaves it unchanged. The cursor theme may use its closest image size.
This does not change the host desktop or mouse sensitivity. Settings owns shell input while open. **Fleet Settings** opens the frame and
ship appearance controls.
Slide up on every open and down on every close, with a 250 ms ease-in-out.
Skip motion when GTK animations are disabled. The tray and dock stay put.
Save applies the draft; Cancel or Escape rolls back unsaved changes. The
Show toasts choices are inline controls and do not open a separate menu.
The **Display ↗** rail key appears only in native mode. It opens a compact board
above the same telemetry tray with monitor identity, Resolution, Refresh
rate, Scale, Cancel and Apply. See the [native Display flow](../flows/use-native-dev-session.md#change-one-native-display).

### Keyboard Shortcuts

Open **Shortcuts ↗** from the Settings rail. The editor changes the
Meta key bindings for Close focused window and Node Settings, and switches the Node group between 1–9 and F1–F9. These use
physical key positions. Single-key Home controls, Alt+Tab, and
session recovery keys do not change. Defaults only edits the draft.

**Save** sends the new table to desktopd. It rejects conflicts, waits for
WM to apply the entire table, and then writes `shortcuts` in the shared
configuration. It restores the prior table if saving fails. No logout
is needed between edits. Cancel discards the unsaved draft. The Node key
guide reads the saved Node Settings binding.

### Window Rules

**Window Rules ↗** is a rail key in Home Panel Settings and a link in
Node Panel Settings. It replaces the Settings body with a
list of [float rules](../flows/float-windows-by-rule.md): app ID, a title
condition latch (Any, Contains, Starts with, Is) and title text. **Pick
window** works only in a Node; it hides the plate while the WM picks.
Delete removes the focused rule. Cancel or Escape returns to Settings
without saving; Save writes `window_rules.float`, sends the table to the
WM and closes Settings. Rules never pass through desktopd.

### Node Volume

The Node speaker button opens an analog glass board above that button,
styled like the Notices board. Each app in this Node with an
identifiable playback stream has one row: app name, volume, and a mute
button. Shared or unidentifiable streams are excluded rather than
changing their audio in another Node. Home's output-volume readout is
separate. Escape, the close button, clicking outside, or leaving the
Node closes the board.

The icon by the Node name toggles temporary mute for that Node. It does
not change any volume level. When toggled off, restore only streams the
toggle muted, and keep pre-muted apps muted. Per-app mute editing is
disabled while the Node is muted. Scope uses the current desktopd
membership and the playback process; it never changes the default sink.
The controls require a local PulseAudio-compatible playback server
(for example PipeWire Pulse) and `pactl`.

## Theme switcher

Open with **T** on focused Home, or `theme` in Slash. Center the analog glass board at least 16
logical px above the dock with 8 px clearance inside the fleet frame. Use the
active pack's glass, ink, edge and focus roles, one
thin 45° contour, and Open Corners on the actions and cards. Keep **Current**
and **Previewing** distinct. Classic and Atlas appear first, followed by
installed packs. Keep both actions reachable at narrow widths. The
[design preview](theme-switcher-preview.html) shows the board in context.
The [theme flow](../flows/use-gtk-application-theme.md#switch-the-shell-theme-from-home)
owns preview, persistence and recovery.

## Wallpaper picker

Open with **B** on focused Home, `wallpaper` in Slash, or **Wallpaper &
Slideshow ↗** in Home Panel Settings. Center the analog glass board at least
16 logical px above the dock with 8 px clearance inside the fleet frame, using
the active pack's glass, well, ink, edge and focus roles, one thin 12 px 45°
contour, and Open Corners on the mode controls, folder actions and 16:9 cards.
Browse thumbnails with **W / A / S / D**, arrow keys or click while live-previewing
on Home; while the Folder path field has focus, **B** and **W / A / S / D**
enter literal text and arrows move the caret. Keep **✓ Current** and
**Previewing** distinct. The [design preview](wallpaper-picker-preview.html)
shows the board and Home Panel Settings summary in context, and the
[wallpaper flow](../flows/choose-wallpaper-and-slideshow.md) owns folder
scanning, sparse persistence, 240 ms static slide transitions and rotation.

## Home keyboard guide

Show a small, noninteractive key strip inside the fleet frame above the
left side of the dock. It lists what applies now (approved 2026-12-03 with
the [interaction model](interaction-model.md); the strip itself was approved
2026-11-30 in the [Home map system preview](home-map-system-preview.html)).
With nothing selected: **/** Slash, **Tab** Fleet, **2–9** Connect and
**?** Keys. With a ship selected:
**↵** Connect, **Space** Detail, **/** Slash and **Esc** Clear. **,**, **N**,
**D**, **L**, **T**, **B**, **R** and **G** keep working; Slash and **?** list them
beside their commands. Use one glass strip in the map tag shape, 26
logical px tall, with 18 px keycaps that widen to fit a longer legend and
12 px shell-font captions. Wrap at
narrow widths, and hide it when arcade, Settings, Slash, the Mission
Log, Command Center, the theme switcher or the wallpaper picker is open. The guide is on by default. Save **Keyboard guide** under
`home_panel.show_keyboard_guide`; Cancel leaves the old value. This setting
never changes the actual shortcuts or the guides in other views.
Save **Load bay** On under `home_panel.pin_load_bay` (default false) to keep
the [Load bay](../flows/watch-machine-load.md#steps) open whenever Home has
room for it; the kept-open bay leaves the CPU / RAM readout unlit. **Quiet below** sets the CPU % and RAM MiB under which a Load
row is hidden (`home_panel.load_bay_min_cpu_percent`, default 0.5, and
`home_panel.load_bay_min_ram_mib`, default 100; 0 turns one off).

## Actions and readouts

| Action | Expected behavior |
| --- | --- |
| Reload | Same explicit validation as Home **R**. No filesystem watcher. It is unavailable outside Home. |
| Systems / `D` | Open the [Systems board](../flows/control-devices.md) for sound and Bluetooth devices. The button shows small struck marks while the default output or microphone is muted. |
| Panel Settings | Use the contextual comma shortcut. Turning **Video wallpaper** off uses the bundled image and keeps the selected MP4 path. Fleet Settings opens from here. |
| Lock | Request lock for the shell's active local Wayland login, only when the same login can be validated. Report success only if logind acknowledges `LockedHint`. If it is not available or confirmed, say so; no in-app imitation. |
| `,` | Toggles Panel Settings on focused Home. Editable fields keep the literal comma. |
| `N` | Toggle the Notices board on focused Home. Retain normal typing in Slash. |
| `L` | Toggle the [Mission Log](../flows/review-mission-log.md) on focused Home. It and the Notices board replace each other. |
| `T` | Open the [theme switcher](#theme-switcher) on focused Home. |
| `B` | Open the [wallpaper picker](#wallpaper-picker) on focused Home. |
| `/` | Open the Slash palette on focused Home. It is not a terminal. |
| `?` | Open Slash on `help`: every command of this view with its key. |
| Meta + `/`, `?`, `N`, `,`, `C` | The same actions with Meta held. They also work while a shell field is being typed in, and the chord that opened a surface closes it. In a Node the same chords work over an app. See the [key map](interaction-model.md#keys). |
| Readouts | On Home, CPU / RAM opens the [Load bay](../flows/watch-machine-load.md) at normal widths (the Load history board on narrow outputs), NET the Systems board on Network (as `systems network`), PWR (only with a system battery, at full telemetry width) the Systems board on [Power](../flows/control-power.md) (as `systems power`) and the time a read-only calendar. Flat analog openers over the unchanged readings, with Open Corners on hover, focus, press and on; Tab reaches them before the dock buttons. See [Open boards from the Home readouts](../flows/open-readout-boards.md). |

## Slash palette

The same palette opens in a Node with **Meta + /**. See the
[Node command scope](../flows/use-command-center.md#slash-in-a-node).

Center the input and analog dropdown together above the dock, with the same
width up to 480 logical px. Open the dropdown upward. Use spacious 48 px
rows, app icons, and smaller analog corners on the selected row. Show no
heading or redundant caption. Keep **↑**, **↓**, **Tab**, **Enter** and
**Esc** as bare keycaps in a separate footer. Scroll the bounded list with
the wheel or move the selection with the arrow keys.

On Home and in a Node, project both panes sideways from their shared center
using the [Systems board unfold](../flows/control-devices.md#control-devices-from-the-systems-board).
Keep the pane geometry fixed. Accept input from the start of opening and
release it when closing starts. A menu capture clears the projection before
sampling the display.

- An empty prompt lists the first word of every command available in the
  view, such as `apps`, `nodes`, `windows`, `notices` and `settings`.
  Complete a module to show its available commands. The
  [interaction model](interaction-model.md#slash) owns the planned
  contextual prompt. `windows <query>` searches live windows in every Node, also
  from a Node; see [Search windows](../flows/search-windows.md).
- `apps <query>` searches the installed catalog and uses the [installed app launch rules](app-launch.md); `apps` alone lists the catalog. It never runs
  arbitrary shell text.
- `nodes launch [name]` starts the missing apps of a Node's
  [loadout](../flows/launch-node-loadout.md) without changing the view, and
  `nodes silent [mode] [name]` sets [Silent running](../flows/run-silent.md).
  Both act on the Node you are in unless you name another; on Home they
  need the name.
- `nodes connect <name-or-number>` connects to a Node from any view, and
  `nodes <name-or-number>` is the same command. A number is the Node's
  shortcut number; a name wins over a number, and 1 is Home.
- On Home, `nodes new <name>` creates a Node and leaves Home selected.
  [Rename](../flows/use-command-center.md#rename-a-node) uses
  `nodes rename <old-name> <new-name>`. `nodes delete <name>` and `nodes
  force-delete <name>` show confirmation before submission and report the
  service result. Force delete returns open windows to the Home map.
- `agents <id>` goes to the window that hosts a connected
  [agent](../flows/work-with-agents.md). `agents approve`, `deny` and
  `answer <id> <text>` settle its open request; `agents tell <id> <text>`,
  `stop` and `resume` steer it; `agents attach <id> <node>`, `detach`
  and `disconnect` manage its place. They work in every view. Agent rows
  read **Name · Node · state · activity** with the ID at the right.
- On Home, `calendar` and `telemetry` open the [readout boards](../flows/open-readout-boards.md); `telemetry` toggles the [Load bay](../flows/watch-machine-load.md) where Home can split the frame.
- Use `notices` to open the Notices board, `screenshot` to open the capture
  tool and, on Home, `theme` to open the theme
  switcher or `wallpaper` to open the wallpaper picker (`wallpaper next`,
  `previous`, `pause` and `resume` steer an active folder slideshow in any
  view). In a Node, `layout <mode>` changes the layout, `volume` opens
  Node Volume and `windows next` focuses the next window. `settings`, `settings display`,
  `settings shortcuts` and `settings rules` open the same panes as their Home controls without
  changing or saving a setting. Display controls require a native session;
  nested Display shows this restriction and keeps controls disabled.
- A command's row shows the key that runs it in this view, and `help`
  shows it for every command. In a Node, typing finds Home-only commands
  too, marked **Returns Home**: Enter returns Home, waits for that view,
  then runs the command there. They stay out of a Node's empty prompt.
  `back` returns to the previous view.
- Click or Tab completes only. Enter on `notices`, `screenshot` or
  `settings` opens it; Enter on `apps`, `nodes` or an
  incomplete command fills the next stage. Enter on an app or Node result launches or connects;
  Enter on a selected view command opens it. While Connect, New or Rename is in
  progress, keep the command visible and ignore repeated submissions.
  Close after desktopd confirms the change or acknowledges the Node selection. On failure, show the
  desktop service error and keep the typed command editable. Esc dismisses
  the palette without cancelling a submitted request. Clicking outside both
  the entry and dropdown also dismisses it without activating the dock or
  background underneath. Leave key handling to the input method while it
  composes text.
- Each term chosen from the list (click, Tab, or Enter on a stage) becomes
  one chamfered chip before the typed text, for example `nodes` `rename`
  `alpha`. App and window names stay one chip. Typing a term that exactly
  matches a list term, then Space, makes the same chip. When the typed text is
  empty, the last chip is marked and Backspace removes only that chip.
  The key guide lists this as `⌫ Term`. See the
  [concept preview](slash-chip-preview.html).

Sample physical CPU cores (combine SMT siblings when topology is available)
and RAM from kernel counters once per second. Display
RAM as total less available. NET is traffic in decimal Mb/s on the physical
IPv4 default interface with the lowest metric, not capacity or per-app
internet usage. Show unavailable or warming counters as a dash, and keep zero
a valid sample. Show local 24-hour time and day/month below it. Refresh only
the telemetry widget from samples, never use animation ticks for readings. The
sampler also keeps the last 60 CPU and RAM samples in memory for the Load
board; nothing is saved.

### Health

Put an unmarked 26 px ring with a glowing center before CPU. It fits the
existing telemetry height. Hide the lamp if the telemetry area is narrower
than 156 logical px.
Slash opens above the tray; the lamp stays visible and keeps its state. Keep the wing positions and remaining readouts unchanged
except for giving up horizontal space inside the telemetry tray.

Health summarizes host CPU/RAM load, not system faults, storage, NET or GPU.
Use raw aggregate CPU counter deltas across approximately 10 seconds and
RAM used divided by total, where used excludes available memory. Initial
thresholds are 95%/99% CPU for amber/red, and 90%/97% RAM sustained for
five seconds. Either source can raise the level; red takes precedence.
Only show green if both readings are known and no warning qualifies.
Otherwise, when there is no qualifying warning and either reading is
missing or warming up, use gray. Expose the status and readings to assistive technology without a tooltip.

The ring stays fixed. The center pulses twice per cycle at 2.10 s green,
1.50 s amber or 1.05 s red regardless of the source. Gray is static.
Sampling keeps the existing one-second cadence; only the lamp widget is
invalidated by animation. Stop animation when hidden or when GTK animations
are disabled.

### Privacy lamp

The [privacy lamp](../flows/show-privacy-lamp.md) lives in the **Status
slot**, an 84 px column at the left of the display's inner area, closed by
an inset divider (108 px in all). The slot exists only while an app
captures the microphone or a camera, so the resting dock is unchanged.
While it shows, Home telemetry takes the remaining width and the Node
telemetry and preview lane start after it; the rail, wings and buttons
stay put. Where the display cannot keep the telemetry's 106 px compact
minimum (Home) or the 208 px preview minimum (Node), the slot shows the
lamps alone in 30 px; telemetry gives way first in a Node.

Each item is a steady filled amber lamp, its kind (**MIC**, **CAM** or
**MIC + CAM**) and the app's name, newest first. Two items stack; a third
app and beyond collapse into **+N apps**. A newly capturing app sends one
amber ring from the lamp (650 ms, as in the
[preview](panel-additions-preview.html)); none with GTK animations off.
No blinking or idle redraw. The slot goes at once when the last capture
ends.

On Home the slot is a flat analog opener, before the readouts in Tab
order, that toggles the [Systems board](../flows/control-devices.md) on
Sound. Its accessible name is, for example, **Microphone in use by
Browser. Open Systems.** Sound's **Input** heading then reads **In use by
Browser (microphone)**, or names why the camera watch cannot run. In a
Node the slot is paint-only: no pointer input, focus or action, read as
**Microphone in use by Browser.**

### Input method

While Fcitx 5 reports a method, a 28 × 20 keycap with 4 px cuts sits in
its own column between NET and the time, with the usual dividers, as in the
[preview](panel-additions-preview.html). It shows Fcitx's short label
(**EN**, **VI**) in 11 px bold. Reduce the column gutters on tighter
readouts to give CPU, RAM and NET room. The clock keeps its own width.
The keycap appears only in the full-width telemetry:
on Home from 304 px, and in a Node with Telemetry on at 380 px. On settled
Home and in a settled Node the keycap is a flat analog button with Open
Corners that switches to the next method and never takes focus on click;
on Home Tab reaches it between NET and the time. One cyan ring pulses when
a read reports a different method. See [Switch the input method from the
Panel](../flows/switch-input-method-from-panel.md).

## Visual review

Use the dock geometry above and the [Home fleet contract](center-map-ui.md)
to review the dock in its full viewport.

Compare Home and Node on compact, standard and wide outputs at 100% and
150% scale. Measure the 16 logical px frame clearance and check the fitted
wings, button targets and display center. Toggle Node telemetry and change
the window count. Verify the rail and buttons stay in place. Capture
Slash under focus and test Escape, actual name selection and app typing.
Verify Save, restart and Home R preserve unrelated config. Test lock handling
with a fixture or explicitly approved login; do not lock a working desktop
just for automated evidence.

## Node Panel

A named Node or the active Default Node uses the same rail height as Home
and follows the [Panel gap](#home-panel-settings). The left wing fits three
mechanical controls. The
right wing fits Volume and Notices. The centered bay targets 716
logical px where space permits. On wider outputs, use 70% of the output
for the bay and wing allowance, plus 98 px for the wider readout. Window
count and Telemetry do not set the rail width. The outer panel is
mechanical hardware; the preview tray and controls inside it are one small
analog screen. Use display ink and tint inside, not mechanical button depth. The outer double contour climbs from each wing directly
into the raised center with one 45° shoulder; do not put a V-notch or
independent tray outline at the join. Keep the 45° corner cuts. Use
a soft, low-contrast shadow inside all four edges and around their
chamfers. Use a near-black blue base for the recessed display. The upper
shadow is only slightly stronger. Keep the bottom
reflection faint and do not trace the cavity with an extra outline or
move the existing outer seam. Home uses this housing for its telemetry
display but does not host the preview strip.

The compositor owns preview pixels. It uses only the active Node's mapped
windows and their existing top-level buffers, without requesting new sizes
or repainting hidden apps for the strip. A missing buffer uses a neutral
placeholder. Thumbnails start at the left inset of the preview area and use stable
horizontal cells with visible clearance above the rim and below the
baseline. Unused space stays on the right.
When the fixed-size row exceeds its lane, clip it at the lane edges.
Wheel or trackpad scroll over the preview lane moves only that row
horizontally. App content, telemetry, and the rail do not move. A new
Node starts at the left edge.

Hovering a card does not move or resize any card (owner decision,
2026-12-24). It shows the hovered window in the
[Alt+Tab projection](#alt-tab-projection) above the rail, at the same
**Preview zoom**. The preview opens after the pointer rests on the tray for
100 ms, pans when it moves to another card, and fades over 120 ms when it
leaves. A click dismisses it until the pointer leaves that card. It stays
closed while a card menu, the `+N` grid, a drag or a Stage switch is active.
Hover is tracked only over the lane and uses stable cells; clicks follow
the clipped, painted preview, not empty gaps.
The rail never moves, and the compositor stops scheduling
extra frames when the transition settles. Click focuses that window using
the Node's normal focus policy. Clicking the already focused window's card
minimizes it, or its whole group when it is a group member; the card stays
in the tray and a later click restores it. Minimize shrinks the window into
its card and restore grows it from the card, each over 350 ms on a
macOS-like critically damped spring (most of the travel early, settling
without overshoot). In Flow the other windows slide from where they are
drawn to their new places on the same spring instead of jumping. A toggle
mid-flight reverses from the drawn size. With motion off, both are immediate. Hover alone does not acquire keyboard focus. On focus change, scroll only
enough to reveal the selected preview; leave its position in the order
unchanged.

In [Stage](node-stage.md), keep every window in the tray, including the
presenting window or group. The focus marker moves between the existing
cells as focus changes. Apply the usual clipping and `+N` rules.

During a [Flow reorder](../flows/view-node-layouts.md#f-view-6), slide the
desktop frames and tray cards on the same compositor frames, easing over
about 190 ms. The tray stays horizontal in both Flow orientations. Keep the
focus corners and lit bar attached to the moving card. Within a group,
swap the member previews inside the shared outline. Keep the rail fixed
and scroll the tray only enough to keep the focused card visible.
Use the clipped, painted card positions for clicks and overflow throughout
the move. A new swap starts from the positions currently drawn. With reduced
motion, apply both positions immediately.

When some windows are outside the preview lane, show a `+N` button
at its right end, centered on the resting preview row. Use a flat analog
button with a high-contrast label, not a mechanical press. Use one soft
shadow around its edge for focus or the open state. Count windows with no visible thumbnail and only show
those windows in the thumbnail grid. Do not duplicate even a partially
visible thumbnail. Use up to three columns in the available width.
Show only window previews without headers or visible text; preserve the
window title as an accessible name. Click a preview to focus it. Use
W/A/S/D to move between cells or Enter to focus. Click outside or press
Escape to dismiss without activating the underlying window.

[Card actions](../flows/use-preview-card-actions.md) act on a window
without focusing it. Middle-click a card or `+N` tile to send the normal
close request. Right-click it, press **Meta + M** for the focused window,
or press **M**, **Menu** or **Shift + F10** on a selected grid tile, to open
a small analog menu centered over the card, 16 logical px above the dock:
**Move to Node…**, **Pin to Home** or **Unpin**, and **Close**, with the
[analog item highlight](shell-design.md#analog-item-highlights) and a
W/S, Enter and Esc key guide. The card's edge stays lit while its menu is open.
A pinned card shows a small cyan 45° diamond in its lower-right corner.
When a window leaves the Node, its card sinks 4 px and fades over 300 ms
(ease-in) from its last thumbnail, then the remaining cards close the gap
over 475 ms. When a window joins, the cards open its gap over 475 ms; from
300 ms the new card fades in and rises 6 px to the baseline over 400 ms
(ease-out). The first window of an empty Node appears at once. With reduced
motion, cards appear, leave and move at once.

A window that [asks for attention](../flows/mark-window-attention.md)
without receiving focus shows a solid amber 45° corner in its card's
top-right. A hidden window puts the same corner on `+N` and on its grid
tile; `+N` is described as, for example, **3 more windows, 1 needs
attention**. A new mark sweeps once, then holds still; Motion Off and a
silent Node show only the mark. Focusing the window clears it.

<a id="alt-tab-projection"></a>
Use the level projection during held Alt+Tab and for a hovered card. A quick swap does not start it.
On further Tab presses while holding Alt, scroll the carousel only
far enough to reveal the selection. Project a straight, read-only copy of
the selected preview above the rail, including when its window already
occupies Stage. For a shared group tile, project the group and mark the
selected member. The compositor draws the projection directly from the
source thumbnail buffers without resizing the app or reading pixels back.
Use four softly shaded faces joining the corresponding four corners.
The frame edges stay level and are limited to the output. Open the light
and fade the image in over about 150 ms. Allow about 120 ms for a selection
change, from the last painted position, with no animation queue.
Only start the projection when the source thumbnail is visible.
**Preview zoom** in Node Panel Settings sets 100–300% (default 150%).
Save it under `node_panel.preview_zoom_percent`. At 100% leave only the
selection marker, and show nothing on hover. With system motion off, place the preview immediately.
Ending the gesture clears all projection paint before focus changes.
Escape or loss of parent focus restores the prior carousel offset.
Use the **Baseline shelf** (owner-approved 2026-12-09, from the
[tray concept](node-preview-tray-preview.html), at 2.5× its proposed
durations; the owner removed its shelf line and asked for taller cards on
2026-12-24). A resting card is 66 × 40 logical px by default, centered
vertically in the bay; [Preview height](#preview-height) changes it. Card
feet share a baseline, but no line is drawn along the lane. Each card has
the well as backing and a thin 1 px edge, halfway from the well to the member
edge, so dark windows separate from the bay; the edge brightens while the
card's menu is open. Cards that stand above the rail use a
[plate](#preview-height) instead. A group
tile has a faint shared member-edge outline. Mark the focused preview in the
active pack’s focus color with four short corners (5 px legs) and a lit
2 px bar under the card, as wide as the card. On a focus change the marker travels from where it is drawn
to the new card over 450 ms with `cubic-bezier(.2,.7,.2,1)`, interpolating
position and width; new input retargets from the drawn position. When the
jump is more than three cards or the source card is clipped, crossfade the
markers on the cards over 375 ms instead. Clip markers to the same horizontal
bounds as previews. If animations are disabled, the same state change is
immediate.

### Card icons

Every tray card shows its window's app icon in the lower-left corner, 3 px
in from both edges, over the live preview (owner request, 2026-12-24). The
icon is two fifths of the card height, 12–24 logical px (16 px on the
default card). Each member of a group has its own icon, which shrinks to fit
a narrow tile. It clips, fades and moves with its card.

The icon comes from the installed app and the icon theme, like Home window
markers. An app without one uses the theme's generic application icon, as in
the Node callout. The Panel looks icons up and draws them at the output's
scale; the WM asks once per card and again when the app ID, size, scale or
icon theme changes (private shell protocol v49). An older Panel or WM shows
no icons. The [window frame](window-frame.md) uses the same icon beside the
app's installed name, which the Panel sends with it (v50).

### Minimized windows

A minimized window's card keeps its size, place and frame, but its live
preview goes away and its app icon stands alone in the center (**Parked
icon**, owner choice, 2026-12-24). The parked icon is three fifths of the
card height, 16–40 logical px (24 px on the default card), and shrinks to
fit a narrow group tile. When a group is minimized, each member shows its
own parked icon.

After Minimize, once the window has mostly landed in its card (150 ms), the
preview fades out over 250 ms while the icon moves from the corner to the
center. Restore plays this back at once. A toggle partway reverses from the
drawn state. With motion off the change is immediate. Hovering the card
still shows the full window, and the pin and attention marks stay. Without
an icon (an older Panel), the card keeps its preview.

The `+N` grid shows a minimized window the same way: only its parked icon,
centered in the tile, up to 40 logical px (owner request, 2026-12-24).

A frame that holds [several windows as tabs](window-frame.md#tabs) has one card,
with the open window's picture and a small count plate in the upper left
corner. The card keeps its place when another tab opens.

### Group windows by app

**Group windows by app** in Node Panel Settings is a paired **Off / On** control
for every app, saved under `node_panel.group_by_app` (default off). Save applies
it at once in every Node. See the
[tabs flow](../flows/group-app-windows-as-tabs.md).

### Preview height

**Preview height** in Node Panel Settings sets the resting height of the tray
cards, 28–96 logical px (default 40), saved under
`node_panel.preview_height`. Save applies it at once. Cards keep their
1.65:1 shape, so taller cards are also wider and fewer fit before `+N`.

- The rail stays 62 px high at every size, with its outline, buttons and
  readouts unchanged.
- Above 40 px the cards use the **Standing cards** form (owner choice,
  2026-12-24, from the [concept](../../explorations/node-dock-raised/README.md)).
  They keep the 40 px card's baseline and rise past the rail's top edge. Each
  stands in a well-colored plate, 4 px larger on every side, with one 1 px
  edge. A group shares one plate. A plate cut by the end of the lane keeps a
  closing edge there.
- The Node work area, the keyboard guide and the boards above the dock move
  up by the amount the cards exceed 40 px, so cards never cover a window in
  Flow or Stage. Home keeps the normal clearance.
- Tiling still fills the output and runs under the dock, so standing cards
  cover more of its lowest window.
- On a short output the card is limited to one eighth of the output height,
  but never below 40 px by that rule. The saved value does not change.
- Above the rail only the span of the cards takes input. The rest passes
  through to the windows and wallpaper behind it.

The Panel and the WM derive the size from the same rule in
`internal/wayland/map-frame.h`. With a WM that lacks the setting, the row is
disabled and cards use the default.

The left wing's fourth control, **Silent running**, latches with the
toggled cyan edge while the current Node runs silent. Node Panel Settings
adds a **Silent running: Off / Notices / Notices + audio** row. See
[Run silent in a Node](../flows/run-silent.md). In a named Node it also
shows **Loadout** with the saved count, **Save current apps**, **Clear**
and **Launch on entry**, and the preview lane can offer **Launch sequence**; see
[Save and launch a Node loadout](../flows/launch-node-loadout.md).

Node Panel Settings exposes the same **Flow / Stage** layout row in Default
Node and in a named Node. The compositor applies the choice before desktopd
confirms it. Each active projection retains its own choice for the live
session; changing Default Node does not change any named Node.

Node Panel Settings saves the independent preference
`node_panel.show_keyboard_guide` (default true). The guide displays `Meta`,
`Alt + Tab`, `Meta + Tab`, `Meta + /`, `Meta + N`, and `Meta + ,`, one
keycap per action. **Meta + ?** opens Slash on
`help`; the guide does not list it yet. [Meta + Tab](../flows/view-node-layouts.md#f-view-7)
opens the Node switcher. **Meta + /** opens Slash in the active Node without
requiring pointer focus on the panel. **Meta + N** opens the
[Notices board](../flows/show-notifications.md#reading) for that Node.
A bare Meta tap returns to Home. Hide it when Node Settings or
Slash is open. The guide does not create bindings or receive input. Use **Meta + ,** to
open Node Panel Settings from the focused app. Plain comma remains app
input in a Node. Use the same paired mechanical **Off / On** controls
as Home for Keyboard guide and Telemetry.

The recessed display shows no Node name or ship glyph; the preview lane
runs to the mechanical Volume and notification buttons. Keep the readouts vertically centered without a name row.

Telemetry in Node Panel Settings defaults off and is saved under
`node_panel.show_telemetry`. The readout shares the Home sampler.
The [shell sizing rule](shell-design.md#shell-sizing-and-mounted-modules)
applies. Give Telemetry up to 478 logical px on the left and reserve at
least 208 px for previews on the right where they fit. Now Playing uses
spare output width before sharing the bay and keeps the fitted readout
and preview minimum clear. On narrow outputs, compact or hide Telemetry
as the preview lane needs room. Turning Telemetry off gives its space to
previews.
Opening Node Panel Settings hides the interactive previews, but keeps the
enabled telemetry readout in its usual position and at its usual width.
It still follows the normal narrow-width rule.
An inset divider separates the two displays. Do not add a floating frame
or a support foot. The outer rail, controls, and client area stay fixed. The Node bell starts Notices board on the current Node filter,
including an empty Node; Home opens it on All. Default Node windows use
their own notification category, separate from Home system notices.
