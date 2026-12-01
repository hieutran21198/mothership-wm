# See and switch the input method from the Panel

**Status:** Design approved by the owner 2026-11-30 ([Panel additions preview](../system/panel-additions-preview.html)).
Implemented with its prerequisite, [Type with Fcitx 5 in Wayland apps](use-fcitx-input-method.md):
the keycap shows Fcitx's current method and a click selects the next one in
the group ([flow](../flows/switch-input-method-from-panel.md)). F-IMS-1 to
F-IMS-4 are not yet accepted in a session.

A user who types in more than one language needs to see which Fcitx 5
input method is active and switch it with one click, because the Fcitx
shortcut is easy to forget and the result is invisible until they type.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-IMS-1 Visible | While Fcitx runs, a short label such as **EN** or **VI** shows near the time and matches the method of the field the user typed in last. Assistive technology reads the method's full name. | [F-IMS-1](../flows/switch-input-method-from-panel.md#scenarios), [F-IMS-3](../flows/switch-input-method-from-panel.md#scenarios) |
| G-IMS-2 Switch | Clicking the label changes to the next method in the current Fcitx group, and the next text typed in that field uses it. The app keeps keyboard focus. | [F-IMS-2](../flows/switch-input-method-from-panel.md#scenarios) |
| G-IMS-3 Follows Fcitx | A switch made with the Fcitx shortcut, or a change of focused field, updates the label. The label never shows a method Fcitx did not report. | [F-IMS-3](../flows/switch-input-method-from-panel.md#scenarios) |
| G-IMS-4 Absent | Without Fcitx the label is hidden and the telemetry is unchanged. If Fcitx starts or exits later, the label follows. | [F-IMS-4](../flows/switch-input-method-from-panel.md#scenarios) |

Not in scope: editing Fcitx groups, method order or shortcuts; Fcitx
configuration stays in Fcitx's own tool.
