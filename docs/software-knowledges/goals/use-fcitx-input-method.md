# Type with Fcitx 5 in Wayland apps

**Status:** Approved by the owner 2026-11-30 with [See and switch the input
method from the Panel](switch-input-method.md). Implemented: the session
launcher runs Fcitx 5 and the WM relays text input, popups and forwarded
keys ([flow](../flows/use-fcitx-input-method.md)). A headless session showed
Fcitx activating for a GTK4 entry and surviving a killed daemon; G-IME-1 to
G-IME-3 are not yet accepted in a nested or native session.

A user needs to use their configured Fcitx 5 input engine in Mothership to
enter text in Wayland applications in both nested and native sessions.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-IME-1 | A supported Wayland text field shows composition and receives the chosen text. When the engine offers candidates, they appear beside the caret and stay inside the output. | [F-IME-1](../flows/use-fcitx-input-method.md#f-ime-1) |
| G-IME-2 | Switching windows or losing session focus clears the old composition and popup. Ordinary typing and Mothership shortcuts work before, during and after composition. | [F-IME-2](../flows/use-fcitx-input-method.md#f-ime-2) |
| G-IME-3 | A nested session can use Fcitx independently of the parent. If Fcitx is unavailable or exits, users can still type and use the WM. | [F-IME-3](../flows/use-fcitx-input-method.md#f-ime-3) |

Initial compatibility is for Wayland apps that implement `text-input-v3`.
Acceptance starts with a GTK4 app using GTK's Wayland input path.
