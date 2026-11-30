# Switch the input method from the Panel

**Status:** Design approved by the owner 2026-11-30 ([Panel additions preview](../system/panel-additions-preview.html)); not implemented. Approved with its prerequisite: Fcitx 5 text input in the WM ([Compose text with Fcitx 5](use-fcitx-input-method.md)) is in scope.
Supports [See and switch the input method from the Panel](../goals/switch-input-method.md).
Builds on [Compose text with Fcitx 5](use-fcitx-input-method.md) (draft).

Trigger and preconditions: Fcitx 5 runs on the Mothership application bus,
started by the session launcher as in step 1 of the
[Fcitx flow](use-fcitx-input-method.md). Composition in apps needs the WM
input-method relay from that flow. Neither exists yet.
Participants and outcome: the Panel reads and changes Fcitx's current
input method over D-Bus; the label shows the result.
Local transaction or state change: Fcitx owns input-method state. The
Panel keeps only the last label Fcitx reported. desktopd and the WM take
no part; the WM keeps routing keys as the Fcitx flow describes.
Failure and recovery: a rejected or unanswered request leaves the label
unchanged; the next Fcitx report corrects it.

Fcitx applies controller requests to the most recently focused input
context. With Fcitx's default per-field state, the label and a switch
follow the field the user typed in last, even from Home.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Watch | Panel → Fcitx | The Panel watches the `org.fcitx.Fcitx5` name on the application bus, as it watches MPRIS players. When it appears, read the current group's methods (`InputMethodGroupInfo` of `CurrentInputMethodGroup`) and their short labels and names (`AvailableInputMethods`). Reread when Fcitx signals `InputMethodGroupsChanged`. |
| Read | Panel → Fcitx | Read `CurrentInputMethod` when the name appears, after each Panel switch, when the focused window changes, and when Fcitx's status item reports a new icon or title on the bus. Coalesce reads for 120 ms. No timer samples it. |
| Show | Panel | Paint the method's short label, upper case and at most three letters (**EN**, **VI**), beside the time in the telemetry. Use the method's full name, such as **Vietnamese (Unikey)**, as the accessible name, with **Switch input method** as the action. No tooltip. With one method in the group, show the label without the switch action. |
| Switch | Panel → Fcitx | Click the label: request `SetCurrentIM` for the next method in group order, wrapping. The label is an Open Corners button that does not take focus on click, so the app keeps keyboard focus and its field stays current in Fcitx. The label changes only when the next read reports the new method; there is no optimistic update and no animation. |
| Keys | Fcitx, WM | Inside apps, Fcitx's own trigger key switches methods; the WM passes it to Fcitx and the Panel adds no grab. A Panel-owned key is an open decision. |
| Gone | Panel | When the name disappears, hide the label and return its space to the clock column. When Fcitx comes back, show it again. |

## Scenarios

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| F-IMS-1 | Fcitx runs with English and Unikey in one group; a GTK4 text field in Node Ops was focused last with English | Open Home | The label reads **EN** next to the time. A screen reader reads **English**. | G-IMS-1 |
| F-IMS-2 | As F-IMS-1, with the text field focused in Ops and telemetry visible | Click the label, then type `viet` | The label reads **VI** after Fcitx reports it. The field keeps focus and composes Vietnamese. Click again: **EN**, and plain letters are typed. | G-IMS-2 |
| F-IMS-3 | Two text fields in different windows; Fcitx keeps state per field | Switch one field to Unikey with the Fcitx shortcut, then focus the other field | The label shows **VI** after the shortcut and **EN** after focusing the other field. | G-IMS-1, G-IMS-3 |
| F-IMS-4 | No Fcitx on the application bus | Open Home, then start Fcitx, then stop it | The label is absent and the clock column is unchanged; it appears when Fcitx starts and goes when it stops. | G-IMS-4 |

## Open decisions

- **New goal or extension.** This draft adds a Panel-owned goal. The
  alternative is a G-IME-4 row in the [Fcitx goal](../goals/use-fcitx-input-method.md).
- **Change signal.** Fcitx's controller has no signal for a method change.
  The draft rereads on focus changes and on Fcitx's status item signals,
  which need the session's StatusNotifier watcher. Polling once a second
  is the fallback. Using the kimpanel interface would replace Fcitx's own
  candidate popup, so it is not proposed.
- **Placement.** In a Node with telemetry off (the default) there is no
  time readout. Hide the label there, or mount it at the start of the
  preview lane.
- **Gesture.** Click only, or also a Home key (for example **I**) and a
  Node chord. A Home key switches the last field in another Node, which
  may surprise. Shell navigation stays on W / A / S / D either way.
- **Cycle or toggle.** Next method in the group (draft), or Fcitx's
  `Toggle` between the first method and the last active one.
- **Tray duplicate.** Fcitx also registers a tray item; keep it or hide
  it from the System Tray.
