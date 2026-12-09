# Open boards from the Home readouts

**Superseded in part 2026-12-09:** where Comms can split the frame, CPU / RAM and `telemetry` open the [Load bay](watch-machine-load.md) instead of the History board below; the board remains for narrow outputs.

**Status:** Design approved by the owner 2026-11-30 ([Panel additions preview](../system/panel-additions-preview.html)); implemented in the working tree the same day (readout openers in `apps/panel/home-panel.c`, the Load and calendar boards in `apps/panel/readout-board.c`, the 60-sample ring and month pages in `apps/panel/readout_boards.go`, Slash `calendar` and `telemetry`). It passes `task mothership:candidate` and the headless native smoke; awaiting native acceptance.
Supports [Open boards from the Home readouts](../goals/use-home-fleet.md#open-boards-from-the-home-readouts).
Readouts: [Home Panel](../system/home-panel.md#actions-and-readouts).

Trigger and preconditions: the user is on focused Home and the Home telemetry
is painted.
Participants and outcome: the Panel only. The Network board keeps talking to
NetworkManager as in [Join Wi-Fi](control-wifi.md); the calendar uses the
local clock and the history uses the existing kernel counters. desktopd and
the WM take no part. The readouts, the boards and the Home-only scope follow
the [Systems board](control-devices.md): machine-wide views belong to Home,
not to a Node.
Local state: Panel session memory only. Nothing is saved.
Failure and recovery: without NetworkManager the Network module shows its own
message ([Join Wi-Fi](control-wifi.md)). A missing or warming counter is a
gap in the history and a dash in its text, as on the readout.

Today the Home telemetry is one drawing area with `gtk_widget_set_can_target(…, FALSE)`
(`apps/panel/home-panel.c:601`), and the Node readout is the same
(`home-panel.c:909`). The sampler ticks once a second
(`apps/panel/native_linux.go:658`); NET keeps only 20 samples in C
(`home-panel.c:27`).

## Steps

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Targets | Panel | Three flat analog targets lie over the painted columns: **CPU / RAM** (one target), **NET** and **time / date**. The Health lamp stays paint-only. Targets follow the painted layout: at full width each covers its column between the dividers; under 304 logical px, CPU / RAM covers its two rows, NET its row when painted (165 px and wider) and the clock its block; under 106 px only the clock target remains. At rest the readouts are unchanged: no tint, border or underline. Hover, keyboard focus, press and on use [Open Corners](../system/shell-design.md#open-corners-buttons), as the Now Playing artwork opener does. The readings and dividers never move. |
| Name | Panel | Each target is a button with an accessible name: **CPU and memory history**, **Network: open Wi-Fi**, **Calendar**. Its description carries the current reading and changes only with a sample: **CPU 12% · RAM 7.8 of 16 GiB**, **Down 1.2 · Up 0.3 Mb/s** (or **No network data**), **14:05, Monday 30 November**. The expanded state follows its board. |
| Keyboard | Panel | Tab on Home reaches the three targets, left to right, after the fleet's own focus cycle (planets and Wi-Fi beacons, `map_focus_next` in `apps/panel/map_hud.c`), then the dock buttons. Enter or Space activates. Slash on Home adds `calendar` and `telemetry`; NET already has `systems network`. No new single-key shortcut, and the Home keyboard guide is unchanged. |
| Network | Panel | Activating NET runs the `systems network` opener: the Systems board opens on Network, anchored above and unfolding from the Systems button, which latches as usual. It starts no scan. NET shows on while the board shows Network. |
| Calendar | Panel | A small analog glass board, styled like the [Notices board](show-notifications.md#reading), opens above the clock column and unfolds sideways from the target's center with the [Systems board unfold](control-devices.md) (120 ms open, 140 ms close, contents cached). It shows the month and year (Black Ops One), weekday initials starting Monday, and six rows of day numbers (Chakra Petch). Adjacent months' days are in muted ink; today has four small cyan corners. It always opens on the current month. **A / D** (or Left / Right) step one month and redraw at once, without a slide. A footer shows **A D Month** and **Esc Close** keycaps. Day cells are not focusable and do nothing. The board's accessible name is **Calendar, November 2026** and follows the month shown. When a sample changes the date, the today mark moves. |
| History | Panel | A board of the same family opens above the CPU / RAM column with the same unfold. Two strips, **CPU** (whole-host busy %) and **RAM** (used of total), each draw the last 60 one-second samples as a stepped line in signal ink, with **0** and **100%** marks, **60 s** and **now** at the ends, and the Health amber thresholds (95% CPU, 90% RAM) as faint dashed lines. Text beside each strip states **Now 12% · Peak 48% · Avg 20%** and **Now 7.8 GiB · Peak 8.1 GiB**. A missing sample is a gap. There is no hover, cursor, crosshair or tooltip. The board repaints only when a sample arrives (the line steps once); nothing scrolls between samples. Its accessible description is the same text. |
| Keep | Panel sampler | The one-second sampler appends CPU % and RAM used to a 60-entry ring in memory for the Panel session, so the board opens full. Opening a board changes no sampling cadence. |
| Close | Panel | Esc, activating the same readout again, a click outside or a view change closes the board; closing reverses the unfold. A readout board replaces the Systems board, Notices board, Mission Log and System Tray, and each other. Input works from the first frame and is released when closing starts. With GTK animations off, boards open and close at once. |
| Node | Panel | A Node has no readout targets. The Node telemetry stays paint-only with its **System telemetry** label. Node Slash has no `calendar` or `telemetry`. Entering a Node closes an open readout board. |

## Scenarios

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| <a id="f-readout-1"></a>F-READOUT-1 Network | Home, Wi-Fi connected | Click NET | The Systems board unfolds from the Systems button on Network with the connected network first; the Systems button latches. No scan starts. Click NET again: it closes. | G-HOME-READOUT-1 |
| <a id="f-readout-2"></a>F-READOUT-2 Calendar | Home on 30 November 2026 | Click the time; press D twice, then A three times | The calendar unfolds from the clock on November 2026 with 30 marked; it shows January 2027, then October 2026. Esc closes it. Reopening shows November again. | G-HOME-READOUT-2 |
| <a id="f-readout-3"></a>F-READOUT-3 History | Home after a minute of normal use, then a short compile | Click CPU | Both strips are full; the compile is a visible rise with its peak in the text. Moving the pointer over a strip changes nothing. With the board open and idle, the Panel repaints once a second and not between samples. Restart the Panel and open it at once: the strips fill from the right as samples arrive. | G-HOME-READOUT-3 |
| <a id="f-readout-4"></a>F-READOUT-4 Reachable | Home with a screen reader running | Tab past the fleet; then use Slash `calendar` and `telemetry` | Focus reaches CPU / RAM, NET and the clock in order, each with Open Corners focus marks, and the reader announces the name and current reading. Enter opens each board. Slash opens the same boards. At rest, a capture of the display matches today's. Under 106 px only the clock is a target. | G-HOME-READOUT-4 |
| <a id="f-readout-5"></a>F-READOUT-5 Home only | The calendar open on Home; Node telemetry on | Connect to Ops; click the Node readout; open Node Slash | The calendar closes on entry. Clicking the Node readout does nothing and Tab never stops on it. Node Slash lists no `calendar` or `telemetry`. | G-HOME-READOUT-5 |

## Proposed contract changes

- Home telemetry: three openers; the Health lamp and Node telemetry stay paint-only.
- Slash on Home: `calendar` and `telemetry` modules.
- Panel sampler: a 60-sample CPU and RAM ring in memory.

## Decisions

Resolved with the proposed option when implemented on 2026-11-30:

- NET's board unfolds from the Systems button, the same opener as
  `systems network`.
- The history board steps once per sample; it is not a snapshot.
- Weeks start on Monday.
- The calendar range is unlimited, with no **Today** key; reopening returns
  to the current month.
- CPU and RAM are one target.
- The open state uses the Open Corners **on** tint, as the Now Playing
  artwork opener does, not the preview's cyan corners. The boards use the
  Systems board unfold from this flow, not the preview's 250 ms slide.

Still unproved: whether Home Tab reaches the readout targets and dock
buttons after `map_focus_next` returns FALSE needs native acceptance.
