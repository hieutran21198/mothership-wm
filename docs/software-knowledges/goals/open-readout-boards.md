# Open boards from the Home readouts

**Status:** Design approved by the owner 2026-11-30 ([Panel additions preview](../system/panel-additions-preview.html)); implemented in the working tree the same day (readout openers in `apps/panel/home-panel.c`, the Load and calendar boards in `apps/panel/readout-board.c`, the 60-sample ring and month pages in `apps/panel/readout_boards.go`, Slash `calendar` and `telemetry`). It passes `task mothership:candidate` and the headless native smoke; awaiting native acceptance.

The desktop user needs to go from a Home telemetry reading to its detail in
one action: the network to Wi-Fi, the time to a calendar, the load to its
recent history. Today the readouts are paint-only and do not take input or
focus, so the user has to know `D`, the Network module or Slash instead.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-READOUT-1 Network | Activating NET on Home opens the Systems board on Network, the same board as `systems network`. | [F-READOUT-1](../flows/open-readout-boards.md#f-readout-1) |
| G-READOUT-2 Calendar | Activating the time or date opens a read-only month calendar on the current month with today marked. A / D step months. | [F-READOUT-2](../flows/open-readout-boards.md#f-readout-2) |
| G-READOUT-3 History | Activating CPU or RAM opens a still history of the last 60 seconds of whole-host CPU and RAM, with now, peak and average written out. Nothing depends on hover. | [F-READOUT-3](../flows/open-readout-boards.md#f-readout-3) |
| G-READOUT-4 Reachable | Each opener works with the pointer and the keyboard, and has an accessible name and its current reading. The readouts look unchanged at rest. | [F-READOUT-4](../flows/open-readout-boards.md#f-readout-4) |
| G-READOUT-5 Home only | In a Node the readouts stay paint-only and no readout board opens; entering a Node closes one that is open. | [F-READOUT-5](../flows/open-readout-boards.md#f-readout-5) |

Not in this slice: calendar events or agenda, other time zones, per-process
load, history longer than 60 s, a Health lamp action, hover tooltips and new
single-key Home shortcuts.
