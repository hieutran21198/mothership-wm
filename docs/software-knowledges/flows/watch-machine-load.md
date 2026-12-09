# Watch what loads the machine from the Load board

**Status:** proposed 2026-12-09, not approved, not built.
Supports [See what loads the machine](../goals/use-home-fleet.md#see-what-loads-the-machine).
Design: [Load board processes preview](../system/load-board-processes-preview.html).
Extends the Load board of [Open boards from the Home readouts](open-readout-boards.md#steps);
its opener, unfold, close rules and Home-only scope stay as approved.

Trigger and preconditions: the user is on focused Home and opens the Load
board from the CPU / RAM readout or Slash `telemetry`.
Participants and outcome: the Panel reads process data from `/proc` and the
window list it already holds from desktopd (window PID and Node). The user
sees which apps or processes use CPU and memory now, and can open a terminal
monitor. The WM takes no new part; the terminal opens through the existing
Panel app launch.
Local state: Panel memory only, while the board is open. Nothing is saved.
Failure and recovery: a process that exits between reads disappears at the
next sample. A process the Panel may not read counts toward **System** with
no name. Without btop the terminal runs `top`; without Ghostty the button is
disabled and states **No terminal**.

## Steps

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Board | Panel | The Load board widens from 320 to 468 logical px, opening above the readout and clamped to the dock as today. The two 60 s strips stay, side by side, with their Peak / Avg text and amber guides. A list sits below them; a Terminal button sits in the header. |
| Sample | Panel sampler | While the board is open, each existing one-second tick also reads `/proc/<pid>/stat` and `statm` for every process. CPU is the share of the whole host since the last tick, so rows add up to the readout. RAM is resident memory (RSS, open decision). The tick does not change cadence and stops reading processes when the board closes. |
| Group | Panel | **Apps** groups each process under the nearest ancestor that owns a mapped window, using the window's PID. That row is named after the app and shows the window's Node, or **Inbox** for an unassigned window. Mothership's own processes are **Shell**. Every other process tree is **System**, named after its top process. **Processes** lists each process with its PID and owner app. |
| Sort | Panel | Rows sort by **CPU** or **RAM**, largest first. The sorted column header is marked ▾ in brighter ink. The 10 heaviest rows show; W / S scroll through the rest and a counter states **1–10 of 15**. A 2 px micro bar under each value is relative to the largest row in that column. |
| Live | Panel | Numbers update on each sample. To stay calm, a row passes the row above it only after leading by more than 10% for two samples, then slides 160 ms (open decision: re-sort every sample). Motion Off moves rows at once. Selection follows the row's process or app, not its position. Nothing else moves between samples. |
| Keyboard | Panel | W / S (or Up / Down) select a row; A / D (or Left / Right) switch the sort; Space toggles Apps and Processes; T opens the terminal; Tab reaches Terminal, the mode and the sort buttons; Esc closes. The footer shows those keycaps. Rows have no hover text. |
| Terminal | Panel → app launch | The Terminal button, an [Open Corners](../system/shell-design.md#open-corners-buttons) button, launches Ghostty through the Panel app launch with a command: option A runs `btop` (or `top`); option B runs `top -p` with the selected row's PIDs and falls back to A with no selection (open decision). The board closes. The window lands in the Home Inbox like any launch from Home ([Open native apps](open-native-apps.md)). |
| Node | Panel | No change: Node telemetry stays paint-only, Node Slash has no `telemetry`, and entering a Node closes the board. |

## Scenarios

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| <a id="f-proc-1"></a>F-PROC-1 Apps | Home; Firefox in Research, Ghostty in Dev, Files unassigned | Open the Load board | The list shows Firefox · Research, Ghostty · Dev and Files · Inbox with their process counts, and Mothership's processes as Shell. The CPU rows add up to within 1 point of the readout. | G-HOME-LOAD-1 |
| <a id="f-proc-2"></a>F-PROC-2 Sort | The board open on Apps by CPU | Press D, then Space, then A | The rows re-sort by RAM with RAM marked ▾; Space shows single processes with PIDs; A returns to CPU. Selection stays on the same app or process while it re-sorts. | G-HOME-LOAD-2 |
| <a id="f-proc-3"></a>F-PROC-3 Live and calm | The board open, idle | Start a compile in Dev for ten seconds, then leave it idle | Ghostty climbs to the top within about two samples and its CPU text rises each second; afterwards it falls back. Idle noise does not swap rows each second. With Motion Off rows jump. With the board closed, no `/proc/<pid>` reads happen. | G-HOME-LOAD-3 |
| <a id="f-proc-4"></a>F-PROC-4 Terminal | The board open, Firefox selected | Press T | The board closes and a Ghostty window running the chosen monitor (A: btop or top; B: top on Firefox's PIDs) appears in the Home Inbox. | G-HOME-LOAD-4 |
| <a id="f-proc-5"></a>F-PROC-5 Home only | The board open on Home | Connect to Ops; open Node Slash | The board closes; the Node readout and Node Slash offer no way to open it. | G-HOME-READOUT-5 |

## Proposed contract changes

- Load board: 468 px, list, mode, sort and Terminal button; strips kept.
- Panel sampler: per-process reads only while the Load board is open.
- Panel app launch: start Ghostty with a command (`ghostty -e …`); today it launches without arguments.

## Open decisions

- Terminal: A (system monitor) or B (scoped to the selected row).
- Re-rank: steady (two-sample lead) or every sample.
- RAM per app: RSS (cheap; shared pages counted per process) or PSS from `smaps_rollup` (accurate; more work per tick).
- CPU: share of the whole host or per core like `top`.

Not in this slice: ending or killing a process, per-app history, network or
disk per process, and a Node-scoped view.
