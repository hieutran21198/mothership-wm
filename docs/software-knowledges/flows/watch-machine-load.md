# Watch what loads the machine from the Load bay

**Status:** design approved by the owner 2026-12-09 ([Load bay processes
preview](../system/load-board-processes-preview.html), right bay with the flange
outside); implemented in the working tree the same day (`apps/panel/load-bay.c`,
`apps/panel/load_bay.go`, `apps/panel/load_bay_native.go`, the fleet reserve in
`map_hud_viewport`). It passes the Panel Go tests, the native-tag tests, vet,
the theme lint and a Panel build; awaiting native acceptance in an approved
test session.
Supports [See what loads the machine](../goals/use-home-fleet.md#see-what-loads-the-machine).
Replaces the Load board of [Open boards from the Home readouts](open-readout-boards.md#steps)
and takes its layout from [Home Comms](work-with-agents.md#home-comms) and
the [Comms bay](../system/center-map-ui.md) contract.

Trigger and preconditions: the user is on focused Home and activates the
CPU / RAM readout or Slash `telemetry`.
Participants and outcome: the Panel reads process data from `/proc` and the
window list it already holds from desktopd (window PID and Node). The user
sees which apps or processes use CPU and memory, while the fleet stays usable
beside the bay, and can open a terminal monitor. The WM takes no new part;
the terminal opens through the existing Panel app launch.
Local state: Panel memory only, while the bay is open. Nothing is saved.
Failure and recovery: a process that exits between reads disappears at the
next sample. A process the Panel may not read counts toward **System** with
no name. Without btop the terminal runs `top`; without Ghostty the Terminal
key is disabled and states **No terminal**.

## Steps

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Bay | Panel | Activating the readout or Slash `telemetry` slides a **Load** case in from the right into a right bay at the top right of Home's opening. It sizes to its content within a cap (owner direction 2026-12-09): the width fits the longest shown name and Node, and the height fits the shown rows, at least three. The cap is 32% of the output (330–560 px) and the opening's height. The case grows at once and shrinks only after the smaller size has held for 5 s, so the fleet does not jump. Inside a narrow cap the Node column drops before a name falls under 96 px (the selection line then names the Node), and the view and sort controls wrap to two lines. The fleet fits the remaining frame and stays usable. Under the machined finish it is the Comms case mirrored: the grip flange and its fasteners sit on the outer right edge, and the large top cut and the › close key face the fleet. **Load** and **MOTHERSHIP** stay on the plate, reading from the left, and the display is recessed. Classic uses the Comms glass pane, mirrored. Comms keeps the left bay, so both can be open with the fleet between them (owner direction 2026-12-09). |
| History | Panel | The top of the display keeps the two 60 s whole-host strips, side by side, with their Peak / Avg text and the 95% CPU and 90% RAM guides. |
| Sample | Panel sampler | While the bay is open, each existing one-second tick also reads `/proc/<pid>/stat` and `statm` for every process. CPU is the share of the whole host since the last tick, so rows add up to the readout. RAM is resident memory (RSS). The tick does not change cadence and stops reading processes when the bay closes. |
| Group | Panel | **Apps** groups each process under the nearest ancestor that owns a mapped window, using the window's PID. That row is named after the app and shows the window's Node, or **Inbox** for an unassigned window. Mothership's own processes are **Shell**. Every other process tree is **System**, named after its top process. **Processes** lists each process with its PID and owner app. |
| Quiet | Panel | A row is quiet when its CPU is under the CPU threshold **and** its RAM is under the RAM threshold (defaults 0.5% and 100 MiB; Home Panel Settings → **Quiet below**, `home_panel.load_bay_min_cpu_percent` and `home_panel.load_bay_min_ram_mib`; 0 turns a check off, both 0 shows every row). Quiet rows are hidden; a shown row hides only after 5 quiet samples, and the selected row stays. A last line counts them (**54 quiet apps hidden · H shows them**); H or a click on it shows them until pressed again. |
| Sort | Panel | Rows sort by **CPU** or **RAM**, largest first. The sorted column header is marked ▾ in the accent ink. As many rows as the bay's height allows are visible; W / S scroll through the rest and a counter states **1–9 of 15**. A 2 px micro bar under each value is relative to the largest row in that column. |
| Live | Panel | Numbers update on each sample. To stay calm, a row passes the row above it only after leading by more than 10% for two samples, then slides 160 ms. Motion Off moves rows at once and opens the bay without the slide. Selection follows the row's process or app, not its position. Nothing else moves between samples. |
| Locate | Panel | Selecting an app row marks its Node's ship and dashed route on the fleet, as a Comms delegation row locates its ship. It does not connect or change focus. A Shell row marks Mothership; an Inbox row marks that window's marker; a System row marks nothing. |
| Terminal | Panel → app launch | Where Comms has its composer, the bottom row names the selection (**Firefox · 8 processes**) beside a primary **Terminal** key (key T). It launches Ghostty running `btop` (or `top` when btop is missing) through the Panel app launch, as the app grid's btop entry does. The window lands in the Home Inbox like any launch from Home ([Open native apps](open-native-apps.md)). The bay stays open. |
| Keyboard | Panel | With the bay focused: W / S (or Up / Down) select a row; A / D (or Left / Right) switch the sort; Space toggles Apps and Processes; T opens the terminal; H shows or hides quiet rows; Tab reaches the close key, mode, sort and Terminal; Esc clears a selection first, then closes. Rows have no hover text. |
| Close | Panel | The › key, Esc, the readout again or Slash `telemetry` close the bay and restore the fleet's full frame. A click on the fleet does not close it. Entering a Node closes it. |
| Always shown | Panel | Home Panel Settings → Layout → **Load bay** On keeps the bay open whenever Home has room for it (owner direction 2026-12-09). It opens without taking the keyboard and returns after a Node, Settings or Slash. The › key is hidden, and the CPU / RAM readout stays unlit (only a bay opened from it lights it; owner direction 2026-12-09). Esc hands the keyboard back to Comms or the fleet, and the readout, Slash `telemetry` or a click on the list gives it to the bay. Narrow outputs keep the floating board. Off closes the bay. |
| Narrow | Panel | Where Comms cannot split the frame (under 800 px, or a WM without comms-map support), CPU / RAM and `telemetry` open the floating History board of [Open boards from the Home readouts](open-readout-boards.md#steps) instead. |
| Node | Panel | No change: Node telemetry stays paint-only and Node Slash has no `telemetry`. |

## Scenarios

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| <a id="f-proc-1"></a>F-PROC-1 Apps | Home; Firefox in Research, Ghostty in Dev, Files unassigned | Click the CPU / RAM readout | The Load case slides into the right bay and the fleet reflows to its left. The list shows Firefox · Research, Ghostty · Dev and Files · Inbox with their process counts, and Mothership's processes as Shell. The CPU rows add up to within 1 point of the readout. | G-HOME-LOAD-1 |
| <a id="f-proc-2"></a>F-PROC-2 Sort | The bay open on Apps by CPU | Press D, then Space, then A | The rows re-sort by RAM with RAM marked ▾; Space shows single processes with PIDs; A returns to CPU. Selection stays on the same app or process while it re-sorts. | G-HOME-LOAD-2 |
| <a id="f-proc-3"></a>F-PROC-3 Live and calm | The bay open, idle | Start a compile in Dev for ten seconds, then leave it idle | Ghostty climbs to the top within about two samples and its CPU text rises each second; afterwards it falls back. Idle noise does not swap rows each second. With Motion Off rows jump. With the bay closed on Home, no `/proc/<pid>` reads happen; a shown Node has the [window status](show-window-status.md) reads instead. | G-HOME-LOAD-3 |
| <a id="f-proc-4"></a>F-PROC-4 Terminal | The bay open, Firefox selected | Press T | A Ghostty window running btop (or top) appears in the Home Inbox; the bay stays open. | G-HOME-LOAD-4 |
| <a id="f-proc-5"></a>F-PROC-5 Beside the fleet | The Load bay open on the right | Select the Ghostty row; click Research on the fleet; press C | Dev's ship and route are marked; clicking Research selects it and the bay stays open; Comms opens in the left bay and Load stays on the right, with the fleet between them. Closing either restores that side of the frame. | G-HOME-LOAD-5 |
| <a id="f-proc-7"></a>F-PROC-7 Always shown | Home Panel Settings | Set **Load bay** to On and Save; press Esc; enter Ops and return | The bay opens without the keyboard and the fleet keeps it; its › key is gone, the CPU / RAM readout stays unlit, and Esc leaves the bay open; it closes in Ops and is back on return. Setting Off closes it. | G-HOME-LOAD-6 |
| <a id="f-proc-8"></a>F-PROC-8 Quiet and fitted | The bay open on Apps with default thresholds; 60 apps, 8 above 0.5% CPU or 100 MiB | Look at the bay; press H; press H again; start a compile in an idle app | 8 rows show with **52 quiet apps hidden · H shows them**, and the case is only as tall and wide as those rows need. H shows all 60 and the case grows; H hides them again and the case shrinks about 5 s later. The compiling app appears at once. | G-HOME-LOAD-7 |
| <a id="f-proc-6"></a>F-PROC-6 Home only | The bay open on Home | Connect to Ops; open Node Slash | The bay closes; the Node readout and Node Slash offer no way to open it. | G-HOME-READOUT-5 |

## Proposed contract changes

- Home readouts: CPU / RAM and Slash `telemetry` open the Load bay instead of the floating Load board; Network and Calendar are unchanged.
- Home frame: a right bay for Load, mirrored from the Comms bay; Comms keeps the left bay.
- Panel sampler: per-process reads only while the Load bay is open.
- Panel app launch: the btop entry falls back to `top` when btop is missing.
- User config: `home_panel.pin_load_bay` (default false) keeps the bay open in Home; `home_panel.load_bay_min_cpu_percent` (0–100, default 0.5) and `home_panel.load_bay_min_ram_mib` (0–65536, default 100) set the quiet thresholds.
- Panel CSS: the Load case's inset is set by the Panel, above the pack, so an older installed pack snapshot cannot misplace it under the flange.

## Decisions

Taken with the preview's defaults when implemented on 2026-12-09; each can
change without touching the layout:

- Terminal opens the system monitor: Ghostty with `btop`, or `top` when
  btop is missing. It is not scoped to the selected row.
- Rows re-rank calmly (a 10% lead held for two samples).
- RAM is resident memory (RSS); shared pages count in each process.
- CPU is the share of the whole host.
- Both bays stay open together at any width where Comms splits the frame.
- The fleet link is kept: an app row in a Node marks its ship and route.
- On outputs too narrow for the split layout (under 800 px, or without the
  WM's comms-map support), CPU / RAM opens the floating History board
  instead of a compact pane.

Still unproved: the case geometry, slide, fleet reflow with both bays,
keyboard focus between Comms and Load, the pinned bay's keyboard hand-off, the
content-sized case and its 5 s shrink, the quiet line,
and the idle cost of reading `/proc`
each second all need native review.

Not in this slice: ending or killing a process, per-app history, network or
disk per process, and a Node-scoped view.
