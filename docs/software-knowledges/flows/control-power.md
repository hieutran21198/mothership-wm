# Control power from the Systems board

**Status:** design approved by the owner 2026-12-02 (the name **Night watch**; no hull mark); implemented in the working tree the same day (`apps/panel/systems-power.c`, the Power module in `systems-board.c`, the PWR column in `home-panel.c`, `night_watch.go`, `apps/wm/night-watch.h` and map-pointer protocol v42). Awaiting native acceptance.
Supports [Read and control power from the Systems board](../goals/control-system-from-panel.md#read-and-control-power-from-the-systems-board).
Design: [Main desktop gaps preview, Power](../system/main-desktop-gaps-preview.html#power).

Trigger and preconditions: the user is on focused Home. Battery and profile
need UPower and power-profiles-daemon on the system bus; brightness needs a
logind session that owns the seat; night light needs the native session.
Participants and outcome: the Panel talks to UPower, power-profiles-daemon
and logind directly, as the [Systems board](control-devices.md) does with
BlueZ. The WM applies night light. desktopd takes no part: power is machine
state, not Node state.
Local state: the night light setting and schedule persist in the
[user configuration](../../../apps/panel/CENTER_MAP.md#user-configuration);
everything else is read back from its service.
Failure and recovery: each service is optional. Without a system battery the cells read full with a plug and **AC**, and the history keeps its frame with **No battery history · this machine runs on AC power**; nothing is drawn as data that UPower did not report. A missing one names itself
on its own row and the rest of Power works. A machine without a system
battery shows no PWR readout.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Readout | Panel | When UPower's `DisplayDevice` is a present battery, Home telemetry adds a **PWR** column after NET: five cells lit by level, the percentage, a bolt while charging and a plug when full on AC. At 20% or less while discharging the cells and number take the pack's reserve color (Classic `warn`; Atlas a deeper orange, since its readings are already amber). It is a flat analog opener like NET ([readouts](open-readout-boards.md)); activating it opens Systems on **Power**. It shows only at full telemetry width (304 logical px and wider); the compact rows keep CPU, RAM, NET and the clock. The Node telemetry paints the same number with no target. |
| Watch | Panel → UPower | One GDBus watch on `DisplayDevice` `PropertiesChanged` for the Panel session. No timer; the readout repaints only on a change. |
| Layout | Panel | **Power** joins the module rail after Network with a one-line status (**64% · 2 h 10 m left**, **Charging · full in 40 m**, **On AC power**). Slash `systems power` opens it. Rows: **Cells** (a stack of ten, the percentage, time left or to full, health and cycle count when reported) beside **Last 2 h** (charge from `Device.GetHistory("charge", 7200, 120)` with a dashed projection to empty, full or the critical action, labelled with its clock time), then **Profile**, **Brightness** and **Night watch**. Where the output has room (a board of at least 760 logical px), Power opens wide, up to 860 px, in the preview's two columns: cells and the profile dial on the left; the history, Brightness and Night watch on the right. On a smaller output it keeps the standard 560 px board in one column: cells beside a shorter history, the dial centred, then Brightness and Night watch. Other modules keep the standard width. Switching to or from Power on an open board eases the frame to the new width and height in 200 ms (ease-out; at once with animations off) and fades the new module in once the size settles. **W / S**, **A / D**, **Enter** and **Space** work as on Sound. |
| Warn | Panel | Crossing 20% (**Reserve power · 20%**) and 10% (**Battery at 10%**) while discharging posts one Mothership · System notice each with the time left, and the 10% notice also sends one ring in the reserve colour from the cells (650 ms; none with animations off). Charging or rising above 22% arms them again. UPower and logind keep the critical action; the 10% notice names it from `GetCriticalAction` (**UPower will hibernate at the critical level.**). |
| Profile | Panel → power-profiles-daemon | A three-detent dial, **Saver · Balanced · Performance**, writes `ActiveProfile` on `org.freedesktop.UPower.PowerProfiles`. A pending choice shows a dashed needle and **Switching…** until the property changes; the solid needle then eases to the new detent (220 ms ease-out, at once with animations off); Power rows show the focus highlight only after a key moves in the module, so the board opens as plain as the preview, and the Profile highlight encloses the dial, its three labels and the status line; an unavailable profile is disabled with its reason (**Performance degraded: high temperature** from `PerformanceDegraded`). |
| Brightness | Panel → logind | The level reads `/sys/class/backlight/<dev>/brightness` and `max_brightness` for the first `raw` or `firmware` device, and writes through `org.freedesktop.login1.Session.SetBrightness("backlight", dev, value)` on the Panel's own session. The level is a ladder of 20 steps of 5% with a floor of 1 raw unit, never 0. The WM sends XF86MonBrightnessUp and Down to the watched Panel (`brightness_key`, map-pointer protocol v42) instead of to clients; each press is one step, and the PWR column shows **LIGHT** with the level for 1.2 s. Without a backlight the row reads **No built-in display backlight**. |
| Night watch | Panel → WM | **Off / On / Watch** (scheduled), a warmth ladder from 6500 K to 3400 K (default 4200 K) and a 24-hour band that shades the watch period (default 20:00 → 07:00) with a mark at the current time. The Panel sends the target temperature with `set_night_watch` (protocol v42) over its authenticated Wayland connection, as the theme apply does. The WM sets a 3×1D LUT colour transform on the native output (`wlr_output_state_set_color_transform`) and ramps over 3 s (at once with animations off), committing only visible steps. While **Watch** is selected the Panel checks the clock once a minute, which also survives suspend, and sends only when the target changes. Choices are saved sparsely as `night_watch.mode` (`off`, `on`, `watch`) and `night_watch.kelvin`; `night_watch.start` and `night_watch.end` (`"20:00"`, `"07:00"`) are read from the file. |
| True color | WM | Night watch is an output gamma setting, not a scene change, so screenshots and screen casts read unwarmed pixels. |
| Nested | Panel | The WM reports `night_watch_available` 0 in a nested session or when the output has no gamma table; in a nested session the Night watch row then reads **Set night light in the host desktop** and has no control. In the native session the WM first commits the table alone (no buffer, so direct scan-out and explicit sync take no part) and only then with a frame; if the output refuses both, the WM restores true colour, logs the temperature and reports 0. The row then reads **The display refused the Night watch table** with **Try again**, or **This display has no gamma table** when the output reports no gamma ramp. Brightness and profile act on the machine as in the native session. |
| Scope | Panel | Power is Home-only like the rest of Systems. Entering a Node closes the board. |

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| <a id="f-pwr-1"></a>F-PWR-1 Read | Native session on a laptop at 64%, unplugged | Look at Home; click PWR | PWR reads 64% with no arrow. Systems unfolds on Power with **64% · 2 h 10 m left**. Plug in: the arrow appears and the status becomes **Charging · full in …** after UPower reports it. On a desktop without a battery there is no PWR column. | G-PANEL-PWR-1 |
| <a id="f-pwr-2"></a>F-PWR-2 Warn | Discharging at 21% | Wait to 20%, then to 10% | One notice at each crossing; PWR turns amber at 20%; one amber ring at 10% and no repeated animation. Plug in: amber clears. Nothing suspends unless UPower's own policy does. | G-PANEL-PWR-2 |
| <a id="f-pwr-3"></a>F-PWR-3 Profile | power-profiles-daemon running on Balanced | Choose Saver | Saver shows a dashed edge, then latches when `ActiveProfile` changes. `powerprofilesctl get` reads `power-saver`. Stop the daemon: the row reads **Power profiles unavailable** and the keys hide. | G-PANEL-PWR-3 |
| <a id="f-pwr-4"></a>F-PWR-4 Brightness | Native session with `intel_backlight` | Press the brightness-down key four times; then drag the level to 100% | The panel dims in four steps and PWR shows the level briefly; `brightnessctl get` matches. The level never reaches 0. | G-PANEL-PWR-4 |
| <a id="f-pwr-5"></a>F-PWR-5 Night watch | Native session, two outputs | Turn Night watch on at 4000 K; take a screenshot; set Scheduled 20:00–07:00 at 19:59 | Both outputs warm over 3 s; the saved PNG has neutral whites. At 20:00 they warm again without input. In a nested session the row shows the host message. | G-PANEL-PWR-5 |
| <a id="f-pwr-6"></a>F-PWR-6 Home only | Power open on Home | Enter a Node; open Node Slash | The board closes on entry; Node Slash has no `systems power`. The Node readout shows the percentage but is not a target. | G-PANEL-PWR-6 |

## Decisions

- Approved 2026-12-02: PWR as a fourth Home readout; no mark on the
  Mothership hull.
- Approved 2026-12-02: the label **Night watch**.
- Proposed: night light in the WM through `wlr_output_state_set_gamma_lut`
  rather than exposing `wlr-gamma-control` to an external tool such as
  wlsunset, so no extra daemon and no gamma access for other clients.
- Open: sunrise and sunset times need a location source (GeoClue); fixed
  times ship first.
- Open: whether Meta + F-key profile cycling is wanted.
