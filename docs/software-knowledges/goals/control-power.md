# Read and control power from the Systems board

**Status:** design approved by the owner 2026-12-02 (Night watch; no hull mark); implemented the same day, awaiting native acceptance. See the
[Main desktop gaps preview](../system/main-desktop-gaps-preview.html#power).

The desktop user on a laptop needs to see the battery, choose a power
profile, set the display brightness and turn on **Night watch** (night light) without
leaving Mothership, because a primary desktop that hides the battery or
needs a host tool for brightness cannot be used unplugged.
Today the only battery in the shell belongs to Bluetooth devices
([Control devices](control-devices.md)).

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-PWR-1 Read | On Home, a **PWR** readout shows the system battery as five cells and a percentage, with a charge or plug mark, only when the machine has a system battery. Opening it shows the Systems board on **Power** with the level, state, time to empty or full, and the last two hours of charge with a projection to empty, full or the critical action, as UPower reports them. | [F-PWR-1](../flows/control-power.md#f-pwr-1) |
| G-PWR-2 Warn | At 20% and 10% while discharging, Mothership posts one Mothership · System notice each; the readout turns amber at 20% or less. Plugging in clears the amber state. Mothership never suspends or powers off by itself. | [F-PWR-2](../flows/control-power.md#f-pwr-2) |
| G-PWR-3 Profile | **Power saver**, **Balanced** and **Performance** are chosen on the board; the selection shows only after power-profiles-daemon reports it. A missing daemon names itself and hides the control. | [F-PWR-3](../flows/control-power.md#f-pwr-3) |
| G-PWR-4 Brightness | The board level and the brightness keys change the built-in panel's backlight through logind, without root and without a helper. The level shown is the one the kernel reports. | [F-PWR-4](../flows/control-power.md#f-pwr-4) |
| G-PWR-5 Night watch | Night watch warms every managed output in the native session, on demand or on a fixed daily schedule, with a ramp. Screenshots and screen casts keep the true colors. In a nested session the control says the host desktop owns it. | [F-PWR-5](../flows/control-power.md#f-pwr-5) |
| G-PWR-6 Home only | Power is a Mothership-scope board like the rest of Systems: nothing in a Node opens it, and Node Slash has no `systems power`. | [F-PWR-6](../flows/control-power.md#f-pwr-6) |

Not in scope: suspend and lid policy (logind keeps them), screen lock before
sleep (a native-session gap of its own), external monitor brightness over
DDC/CI, and sunset times from a location.
