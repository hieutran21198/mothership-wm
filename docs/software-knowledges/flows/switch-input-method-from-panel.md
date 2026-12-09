# Switch the input method from the Panel

**Status:** Design approved by the owner 2026-11-30 ([Panel additions preview](../system/panel-additions-preview.html)).
Implemented as described below ([Panel keycap](../system/home-panel.md#input-method)):
reads come from Fcitx's controller and status item signals, with no timer.
Headless evidence only: the Panel reread 120 ms after Fcitx's status item
signalled a switch. F-IMS-1 to F-IMS-4 are not yet accepted in a session.
Supports [See and switch the input method from the Panel](../goals/use-apps-and-input.md#see-and-switch-the-input-method-from-the-panel).
Builds on [Compose text with Fcitx 5](use-fcitx-input-method.md).

Trigger and preconditions: Fcitx 5 runs on the Mothership application bus,
started by the session launcher as in step 1 of the
[Fcitx flow](use-fcitx-input-method.md). Composition in apps uses the WM
input-method relay from that flow.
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
| Watch | Panel → Fcitx | The Panel watches the `org.fcitx.Fcitx5` name on the application bus, as it watches MPRIS players. When it appears, read the current group's methods in order with their short labels and names (`FullInputMethodGroupInfo`). Reread when Fcitx signals `InputMethodGroupsChanged`. |
| Read | Panel → Fcitx | Read `CurrentInputMethod` with the group when the name appears, after each Panel switch, and when any status item signals on the bus. Fcitx's own item signals on a switch and when another field gains focus. Coalesce reads for 120 ms. No timer samples it. |
| Show | Panel | Paint the method's short label, upper case and at most three letters (**EN**, **VI**), beside the time in the telemetry. Use the method's full name in the accessible name, as in the preview: **Input method: Vietnamese (Unikey). Activate to switch.** No tooltip. With one method in the group, show the label without the switch action. When a read reports a different method, send one cyan pulse from the keycap (650 ms), none with GTK animations off. |
| Switch | Panel → Fcitx | Click the label: request `SetCurrentIM` for the next method in group order, wrapping. The label is an Open Corners button that does not take focus on click, so the app keeps keyboard focus and its field stays current in Fcitx. The label changes only when the next read reports the new method; there is no optimistic update. |
| Keys | Fcitx, WM | Inside apps, Fcitx's own trigger key switches methods; the WM passes it to Fcitx and the Panel adds no grab or key. |
| Gone | Panel | When the name disappears, hide the label and return its space to the clock column. When Fcitx comes back, show it again. |

## Scenarios

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| F-IMS-1 | Fcitx runs with English and Unikey in one group; a GTK4 text field in Node Ops was focused last with English | Open Home | The label reads **EN** next to the time. A screen reader reads **English**. | G-APP-IMS-1 |
| F-IMS-2 | As F-IMS-1, with the text field focused in Ops and telemetry visible | Click the label, then type `viet` | The label reads **VI** after Fcitx reports it. The field keeps focus and composes Vietnamese. Click again: **EN**, and plain letters are typed. | G-APP-IMS-2 |
| F-IMS-3 | Two text fields in different windows; Fcitx keeps state per field | Switch one field to Unikey with the Fcitx shortcut, then focus the other field | The label shows **VI** after the shortcut and **EN** after focusing the other field. | G-APP-IMS-1, G-APP-IMS-3 |
| F-IMS-4 | No Fcitx on the application bus | Open Home, then start Fcitx, then stop it | The label is absent and the clock column is unchanged; it appears when Fcitx starts and goes when it stops. | G-APP-IMS-4 |

## Decisions at implementation

- **Goal.** The Panel-owned goal stays; the Fcitx goal is unchanged.
- **Change signal.** Status item signals, which Fcitx sends once the
  session's StatusNotifier watcher (desktopd) is present. No poll. Without
  Fcitx's item the label still follows Panel switches and group changes.
  The kimpanel interface is not used.
- **Placement.** Hidden in a Node with telemetry off, and wherever the
  telemetry uses its compact layout (Home below 304 px, a Node below
  380 px).
- **Gesture.** Click only; no Home key or Node chord.
- **Cycle or toggle.** Next method in the group, wrapping.
- **Tray duplicate.** Fcitx's tray item stays in the System Tray.
