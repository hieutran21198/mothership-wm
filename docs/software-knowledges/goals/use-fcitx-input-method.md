# Type with Fcitx 5 in Wayland apps

**Draft for owner review.**

A user needs to use their configured Fcitx 5 input engine in Mothership to
enter text in Wayland applications in both nested and native sessions.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-IME-1 | A supported Wayland text field shows composition and receives the chosen text. When the engine offers candidates, they appear beside the caret and stay inside the output. | [F-IME-1](../flows/use-fcitx-input-method.md#f-ime-1) |
| G-IME-2 | Switching windows or losing session focus clears the old composition and popup. Ordinary typing and Mothership shortcuts work before, during and after composition. | [F-IME-2](../flows/use-fcitx-input-method.md#f-ime-2) |
| G-IME-3 | A nested session can use Fcitx independently of the parent. If Fcitx is unavailable or exits, users can still type and use the WM. | [F-IME-3](../flows/use-fcitx-input-method.md#f-ime-3) |

Initial compatibility is for Wayland apps that implement `text-input-v3`.
Acceptance starts with a GTK4 app using GTK's Wayland input path.
