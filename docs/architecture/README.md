# Architecture

## Scope

Build an original Go WM and native shell. GTK4 and wlroots are system
libraries, not the ownership boundary for our application policy. Driftwm
is a reference, not a fork. No 3D space, browser adapter, external broker,
event sourcing, or one daemon per domain in the first milestone.

## Boundaries

| Part | Owns | Connects over |
| --- | --- | --- |
| WM | Live windows, input, focus, window geometry and output composition | Wayland to clients; a local control socket to desktopd |
| Panel | Dock, palette, Home fleet layout and UI state | Wayland layer-shell for placement; local control to desktopd |
| desktopd | Domain names, live Window membership and resolution of Domain commands | Local control socket to WM; no Wayland dependency |

Commands ask for work. Events describe completed state changes. A reconnect
takes a snapshot before consuming updates. Window IDs are scoped to a WM
session; neither PID nor title is a durable key. Frame timing and pixel buffers stay on the drawing path; desktopd does not
receive pointer motion. See [Home fleet rendering and input](center-map-rendering.md)
for the scoped Wayland ship contacts and [Scene glass](shell-scene-glass.md)
for analog popup backdrops. A panel or desktopd failure must not stop
basic window management.

### GTK theme boundary

The Panel pins GTK's built-in `Default` base and color scheme in its own
`GtkSettings` and applies the [shell's styles](../software-knowledges/system/shell-design.md).
It clears the inherited `GTK_THEME` before GTK initializes and passes that
value to apps it launches as a client override.

[Mothership Analog](../../themes/Mothership-Analog/README.md) is a named theme
for plain GTK4 clients. The [apply task](../../themes/Mothership-Analog/README.md#apply-as-the-user-gtk4-default)
sets the theme and the dark appearance preference. The existing private GTK
portal publishes the preference through `org.freedesktop.portal.Settings`.
The Ghostty launcher also reads the saved theme for each launch when there
is no explicit override. Keep application styling at the theme level. A
shared GTK4 user stylesheet has a higher priority and can override Panel
styles.

### Wayland input method (proposed)

The WM relays `zwp_text_input_v3` for the focused surface to Fcitx 5 over
`zwp_input_method_v2` on the existing seat. Mothership handles its shortcuts
before passing keys and modifiers to an active input-method grab. Fcitx uses
`zwp_virtual_keyboard_v1` to forward unhandled keys. Deliver those events to
the same focus target while the activation is current, bypassing the WM
shortcut handler and the grab. Keep Wayland keyboard focus stable when the
virtual keyboard comes and goes. See the [Fcitx Wayland guide](https://fcitx-im.org/wiki/Using_Fcitx_5_on_Wayland)
and [Fcitx's virtual keyboard lifecycle discussion](https://github.com/swaywm/sway/issues/8143).

The session launcher starts the installed Fcitx 5 on opt-in, once the WM is
ready. Use the session's private application bus and authorize the launcher’s
Fcitx Wayland connection for input-method and virtual-keyboard access. The
nested daemon uses a session-local copy of the user's Fcitx configuration so
testing does not write back to the parent desktop's profile. The native daemon
uses the user's normal Fcitx configuration.

Place Fcitx candidate surfaces using the focused client's caret rectangle and
the WM's logical surface placement. Keep the popup inside the output and above
the client without giving it keyboard focus. Hide it when the text input
loses focus. See the [input method flow](../software-knowledges/flows/use-fcitx-input-method.md).

## First milestones

1. Toolchain: enter the pinned devenv shell and run `task versions`.
2. Panel: prove dock/overlay placement and focus restoration on Niri.
3. Compositor: launch a nested session, open two real Wayland windows,
   focus and pan without the panel or desktopd.
4. Flow: assign two same-app windows to different flows and confirm moving
   one does not change membership. Test restart/reconnect separately.
5. Native runtime: only after nested acceptance, measure frame pacing in a
   separate native session; nested results do not prove native GPU behavior.
