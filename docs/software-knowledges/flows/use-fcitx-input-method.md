# Compose text with Fcitx 5

**Status:** Approved 2026-11-30; implemented, not yet accepted. Steps 1–4
exist as described in the [Wayland input method boundary](../../architecture/README.md#wayland-input-method).
The launcher starts Fcitx when the environment selects it
(`XMODIFIERS=@im=fcitx` or an `fcitx` IM module variable). Headless evidence
only: a GTK4 entry using `GTK_IM_MODULE=wayland` received text-input enter,
Fcitx activated for it, and killing Fcitx left the session running. F-IME-1
to F-IME-3 still need a nested and a native session. Apps launched with
`GTK_IM_MODULE=fcitx` use Fcitx's D-Bus module instead of this path.
See the [Goal](../goals/use-apps-and-input.md#type-with-fcitx-5-in-wayland-apps).

The user enables Fcitx for a Mothership session, focuses a supported text
field, and activates an input engine with their configured Fcitx shortcut.
In a nested session, the parent compositor must deliver that shortcut to
Mothership.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| 1 | Session launcher | Start the installed Fcitx 5 on the Mothership display and application bus. If the daemon is missing or the bus fails, continue session startup and report the reason. Stop the session's daemon on exit. |
| 2 | App and WM | When the focused app enables text input, the WM activates Fcitx for that field and relays its input context. |
| 3 | Fcitx and WM | Fcitx processes keys, returns composition updates and committed text, and forwards unhandled keys. The WM delivers those updates to the current field and places the candidate popup using the app's caret location. |
| 4 | WM | When the field disables text input, loses focus, or closes, deactivate its composition and hide the popup. Discard updates for the previous field. If Fcitx exits, release its grab and resume ordinary keyboard delivery. |

## F-IME-1

In a disposable nested session, use a configured Fcitx engine to enter text
in a GTK4 Wayland app. Verify preedit, commit, and candidate selection with an
engine that offers candidates. Move the caret near an output edge and check
placement in Flow and Stage at 100% and 150%. Repeat composition and popup
placement in a native test session before marking native support accepted.

## F-IME-2

Start composition in one GTK4 window. Switch to a second window with the
Mothership window shortcut, then switch back. Verify the old popup disappears
and the second field receives no text from the old composition. Check plain
typing, including modifier and repeat behavior. Repeat with the first window
closing during composition and with the nested session losing parent focus.

## F-IME-3

Start and close a disposable nested session with Fcitx already running on the
parent. Verify both sessions can compose independently and the parent keeps its
Fcitx instance, settings, and shortcuts. In the nested session, stop its Fcitx
daemon during composition and verify ordinary typing resumes. Start a session
with the Fcitx executable unavailable and verify regular keyboard input works.
