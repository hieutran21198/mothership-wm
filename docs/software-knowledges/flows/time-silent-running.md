# Time a silent run in a Node

**Status:** Parked by the owner 2026-11-30; not scheduled.
Extends [Run silent in a Node](run-silent.md) and supports
[Work in a Node without interruptions](../goals/work-in-nodes.md#work-in-a-node-without-interruptions) through the
proposed criterion G-NODE-SILENT-5 below. The period is recorded in the
[Mission Log](review-mission-log.md).

Trigger and preconditions: the user sets Silent running for a Node with a
duration, from Node Panel Settings or the wing toggle.
Participants and outcome: the Panel owns the run and its deadline; desktopd
only stores the finished period. The run ends by itself, quietly, and the
Mission Log shows when the Node ran silent.
Local state: the deadline is saved next to the existing per-Node preference
in the shared user config, so it survives a Panel restart. desktopd commits
the finished period to its Mission Log day file. The two writes are separate;
neither waits for the other.
Failure and recovery: see below the steps.

## Who owns the timer

Silent running is already Panel state. The mode is a per-Node preference in
the shared user config (`nodes.<name>.silent_running`, read in
`apps/panel/silent_running.go` `loadSilentRunning`, written by
`saveSilentRunning`), and the hold lives on the GTK thread
(`apps/panel/silent_running_native.go`). desktopd has no silent state and, by
the [notification rule](show-notifications.md#reading), sees no notice text.
A deadline saved beside the mode survives a Panel restart without moving
notification or audio policy into desktopd. desktopd owns Mission Log storage
(`services/desktopd/internal/adapter/missionlog/log.go`), so it receives only
the closed period: a Node name and two Unix times, which keeps
[G-NODE-MISSION-3](../goals/work-in-nodes.md#see-where-the-day-went).

## Steps

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Choose | Panel | Node Panel Settings adds **For: 25 min / 45 min / 90 min / Until off** under the Silent running row, default **Until off**, disabled while the mode is Off. Save writes `silent_since` (the run's start, Unix seconds) and, for a timed run, `silent_until` (the deadline) in the same Node object as `silent_running` (`default_node` for the Default Node). Saving another duration during a run keeps `silent_since` and counts the new duration from Save. The wing **Silent running** toggle turns on with the last mode and duration chosen in this Panel session (Notices and Until off at first). Node Detail's crescent turns on Until off, as today. |
| Count | Panel | The deadline is wall-clock: it counts whether or not the Node is in view, like the mode itself. The Panel arms one GLib timeout for the next whole-minute boundary before the deadline and one for the deadline. No frame clock or animation tick drives it. If the wall clock moves back, the remaining time never exceeds the chosen duration. |
| Show | Panel | While the current Node has a timed run, the Node display shows a small tag at its left inset: the crescent and the whole minutes left, rounded up (**25m** … **1m**), in label ink. It changes only at a minute boundary: no seconds, blink, sweep or progress ring. The preview lane starts after the tag. An Until-off run shows no tag. The tag is paint-only; its accessible name is **Silent running, 24 minutes left**. Home Node Detail adds **24 min left** beside its crescent. |
| Expire | Panel | At the deadline the Panel saves Off for that Node (removing `silent_running`, `silent_since` and `silent_until`) and ends the hold exactly as **Leave** in [Run silent](run-silent.md): restore the streams it muted, then one digest if notices were held. In that Node, the tag goes and the wing button's cyan edge brightens once and releases (about 300 ms; none with GTK animations off). On Home with the fleet shown, the existing decloak command packet and ring from [Show ship status](show-ship-status.md) is the pulse. Elsewhere, the decloak waits for the return to Home, as any Silent running change does. |
| Record | Panel → desktopd | When a run with a stored `silent_since` ends (deadline, Off in Settings, wing toggle or Node Detail), the Panel sends `missions.silent` with the Node name or the Default Node flag, the start and the end. desktopd appends a silent record to the day file, split at local midnight and dropped under 5 s, and replies `{}`. |
| Review | Panel → desktopd | `missions.get` adds `silent: [[lane, start, end], …]`. The Mission Log draws a thin crescent-ink band under that lane's bars where the run overlaps them and appends **· silent 45m** to the lane total. The running period is drawn from the Panel's own `silent_since`; it is not polled. **Clear history** deletes silent records too. |
| Restart | Panel | At start-up the Panel reads the deadlines. A run whose deadline passed while the Panel was down ends at its deadline: saved Off and recorded with that end, without a pulse or digest (the held count was in memory). A future deadline resumes counting. The existing `mothership-silent-audio` marker check still reports **Check app audio**. |

Failure and recovery: if desktopd is unavailable or rejects `missions.silent`,
the Panel keeps the period in memory and sends it once after the next
reconnect; if the Panel exits first, the period is lost and the failure is
logged once. If the config write at expiry fails, the hold still ends in
memory, the Node Panel shows **Could not save Silent running: …**, and the
Panel retries at the next minute. A deleted Node's keys are ignored on load,
as today; its period is not recorded after deletion.

## Scenarios

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| <a id="f-silent-timer-1"></a>F-SILENT-TIMER-1 Count | In Node Research with Node telemetry off | Choose **Notices**, **For 25 min**, Save | The wing button latches; the display shows the crescent and **25m**; a minute later **24m**, and the tag does not repaint in between. On Home, Research is cloaked and its Detail reads **24 min left**. | G-NODE-SILENT-4, G-NODE-SILENT-5 |
| <a id="f-silent-timer-2"></a>F-SILENT-TIMER-2 Expire in the Node | A 25 min **Notices + audio** run in Research, three notices held, Ops playing muted | The deadline passes while Research is in view | The tag goes, the wing edge pulses once and releases, one digest **Silent running ended · 3 notices held**, Ops audio resumes. The config keys are gone. The Mission Log shows a 25 min silent band on Research. | G-NODE-SILENT-2, G-NODE-SILENT-3, G-NODE-SILENT-5 |
| <a id="f-silent-timer-3"></a>F-SILENT-TIMER-3 Expire away | A timed run in Research | It ends while on Home with the fleet shown; repeat while in Node Ops | On Home, the command packet flies and Research decloaks. In Ops nothing shows; Research decloaks on the next return Home. | G-NODE-SILENT-5 |
| <a id="f-silent-timer-4"></a>F-SILENT-TIMER-4 Restart | A 25 min run with 10 min left | Restart the Panel; then stop it and restart after the deadline | After the first restart the tag reads **10m** (or **9m**) and counts on. After the second, Silent running is Off, the band ends at the deadline, and no digest appears. | G-NODE-SILENT-5 |
| <a id="f-silent-timer-5"></a>F-SILENT-TIMER-5 Until off and change | An Until-off run, then a 25 min run | Turn the first Off after 10 min; change the second to 90 min with 20 min left | The Until-off run shows no tag and records a 10 min band. The second shows **90m** from Save and records one band from its original start. | G-NODE-SILENT-5 |

## Proposed contract changes

- Shared user config: `silent_since` and `silent_until` (Unix seconds) beside
  `silent_running` in a `nodes.<name>` or `default_node` object; removed with it.
- desktopd: `missions.silent` `{"node":"Research","start":…,"end":…}` or
  `{"default_node":true,…}` → `{}`; `missions.get` gains `silent`. Update
  [desktopd client IPC](../../architecture/desktopd-client-ipc.md) on approval.
- Node display: the timed-run tag. Mission Log: the silent band and total.

## Open decisions

- Count wall-clock time (proposed) or only time with the Node in view.
- Record every run with a stored start (proposed) or only timed runs.
- Tag placement in the Node display; it shifts the preview lane while shown.
  Needs an HTML concept preview before native work.
- Whether the last duration is remembered per session (proposed) or saved.
