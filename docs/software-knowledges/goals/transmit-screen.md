# Share a display or a window from an app

**Status:** design approved by the owner 2026-12-02; implemented the same day, awaiting native acceptance (see the [flow](../flows/transmit-screen.md) for what is not yet built). See the
[Main desktop gaps preview](../system/main-desktop-gaps-preview.html#transmit)
and [Screen cast](../../architecture/screen-cast.md).

The desktop user needs to share a whole display or one window in a call
(Meet in Brave, Discord, OBS) from inside Mothership, because a primary
desktop without screen sharing forces a switch back to another session for
every meeting. Today the private portal offers only FileChooser and
Settings, and the WM has no capture protocol
([privacy lamp notes](../flows/show-privacy-lamp.md#open-decisions)).

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-CAST-1 Ask | An app's **Share screen** opens the Mothership **Transmit** picker on the current view: **Display** lists each managed output, **Window** first lists each Node with its ship, then that Node's windows as live thumbnails, with Home's Inbox last. **Displays** draws the stations as arranged. Nothing is shared until the user confirms. | [F-CAST-1](../flows/transmit-screen.md#f-cast-1) |
| G-CAST-2 Stream | After confirmation the app receives a PipeWire stream of the chosen display or window at the output's refresh rate or the app's request, whichever is lower. A shared window keeps updating while its Node is hidden. | [F-CAST-2](../flows/transmit-screen.md#f-cast-2) |
| G-CAST-3 On air | While anything is shared, the privacy lamp shows **SCR · TX** with the app's name, and on Home the Node's ship tag gains a **TX** compartment. A shared window carries a TX lamp in its title and still amber marks at its top corners; a shared display carries marks at its four corners and a **Transmitting** label at the top edge. None of it is in the stream. No blinking. | [F-CAST-3](../flows/transmit-screen.md#f-cast-3) |
| G-CAST-4 Stop | The user can stop every transmission from the lamp's board in one action, independent of the app's own controls. The app sees its stream end. | [F-CAST-4](../flows/transmit-screen.md#f-cast-4) |
| G-CAST-5 Contained | Only the session's portal backend can capture. Other clients do not see the capture globals, and no capture path goes through desktopd or the Panel. | [F-CAST-5](../flows/transmit-screen.md#f-cast-5) |
| G-CAST-7 Hold toasts | **Hold toasts while transmitting** (on by default for a display) keeps notification toasts off screen until the transmission ends; the lamp counts them and the Notification Log keeps them. | [F-CAST-7](../flows/transmit-screen.md#f-cast-7) |
| G-CAST-6 Cancel | Esc, a click outside or 60 s without an answer cancels; the app is told the user declined. | [F-CAST-6](../flows/transmit-screen.md#f-cast-6) |

Not in scope: remote control (RemoteDesktop portal), sharing a region or a
whole Node as one stream, remembering a choice across sessions, and audio
capture (apps take audio from PipeWire themselves).
