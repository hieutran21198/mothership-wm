# Transmit a display or a window

**Status:** design approved by the owner 2026-12-02 (Hold toasts on by default only for a display; TX lamp and corner marks); implemented the same day in the working tree, awaiting native acceptance. Not yet built: the **TX** compartment on Home ship tags and window thumbnails in the picker.
Supports [Share a display or a window from an app](../goals/use-apps-and-input.md#share-a-display-or-a-window-from-an-app).
Design: [Main desktop gaps preview, Transmit](../system/main-desktop-gaps-preview.html#transmit).
Boundary: [Screen cast](../../architecture/screen-cast.md).

Trigger and preconditions: an app in the session calls the ScreenCast portal
(`org.freedesktop.portal.ScreenCast`) on the private app bus. The user's
PipeWire server is running.
Participants and outcome: the app, `xdg-desktop-portal` and the
`xdg-desktop-portal-wlr` backend, the Mothership chooser command, the
Panel picker, the WM as capture source, and PipeWire. The
app receives a stream of the chosen source or a cancellation.
Local state: none persists. The WM holds capture sessions for their
lifetime; the Panel holds the transmit list derived from PipeWire, as the
[privacy lamp](show-privacy-lamp.md) does.
Failure and recovery: a missing backend or PipeWire leaves the portal
without ScreenCast; the app reports that sharing is unavailable and the
session starts normally. A closed source (window destroyed, output
unplugged) ends its stream; the app sees the stream end.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Start | Launcher | Before the Panel starts, the launcher runs `xdg-desktop-portal-wlr` (`MOTHERSHIP_XDPW`, else the `xdg-desktop-portal-wlr` link that `panel:build` places beside every build, else its installed D-Bus service) on the private app bus with `chooser_type=dmenu`, `chooser_cmd=mothership transmit-pick <runtime>/mothership-transmit.sock`, `max_fps=60`, gives every portal process (frontend and backends) `PIPEWIRE_RUNTIME_DIR` in the user's runtime dir so `OpenPipeWireRemote` reaches the user's PipeWire, adds `ScreenCast=wlr` to the portal preferences, writes `c<PID>` on the WM identity pipe and gives the Panel `MOTHERSHIP_TRANSMIT_BACKEND_PID`. Without the backend the session starts normally and ScreenCast is absent. |
| Request | App → portal → xdpw | The app selects sources (monitor and/or window) and starts. Chromium browsers (Brave) first show their own share dialog; choosing its **Window** or **Entire screen** tab and **Share** reaches the portal. xdpw runs the chooser with one candidate per line on stdin: `Monitor: <connector> <description>` and `Window: <title> (<identifier>)`. |
| Relay | `transmit-pick` → Panel | The command sends the parsed candidates to the Panel's private `0600` socket and waits up to 65 s. The Panel answers only a peer of the same user that descends from the backend PID; anything else is refused. desktopd is not involved. |
| Pick | Panel | The **Transmit** picker opens as an analog board centred over the current view and takes the keyboard. The left column lists **Displays**, then each Node with its window count, then **Inbox**; a window joins its Node through the identifier the WM pairs with its Window ID (`transmit_window`, map-pointer protocol v43) and desktopd's snapshot. Displays show as tiles (connector and model), windows as rows (app chip, title, app ID). **Hold toasts while transmitting** is on for a display and off for a window until the user changes it. Tab or A / D change the group, W / S move, Space toggles Hold, Enter or a double-click transmits, Esc cancels. The portal does not name the requesting app, so the title is **Transmit**. |
| Answer | Panel → `transmit-pick` → xdpw | Chromium opens a preview session for its own dialog and a second session after **Share**; the backend restores neither a window nor a display there, so a request within 60 s that still offers the source just confirmed gets it back once without the picker. The command prints the backend's own line for the choice and exits 0; a cancel or a 60 s timeout prints nothing, which xdpw reports to the app as declined. |
| Capture | xdpw ↔ WM | xdpw binds `ext_image_copy_capture_manager_v1` with an output or foreign-toplevel image source; the WM advertises these four globals only to the announced backend. A display is captured from its output frame (before Night watch gamma). A window is captured from a private scene that holds only that window's surface tree and popups, never the Mothership frame or anything behind it. |
| Hidden window | WM | That private scene's virtual output sends the window frame callbacks, so the stream keeps moving while its Node is hidden. A window in a Cryosleep Node sends its last frame until thawed. |
| On air | Panel | The privacy lamp's status slot lights from the PipeWire stream with the consuming app's name ([lamp](show-privacy-lamp.md)). |
| Hold | Panel | While a session the user asked to hold runs, new toasts stay in the Notices board only. When the last holding session ends, one **Transmit ended** System notice counts what was held. |
| Mark | WM | A shared window's frame carries a **TX** lamp before its title (Atlas: an amber jewel set in the rim; Classic: a flat lamp and TX) and 45° marks in the reserve colour at its top corners. The marks are not in the window's stream. A shared display carries no on-screen marks, because an output capture would send them to the viewers; the lamp and the Sound row show it instead. |
| Stop | Panel → WM | Systems on Sound shows a **Transmitting** row (**1 display · 1 window**) with **Stop all** while anything is shared. Stop all sends `stop_transmit 0` over the authenticated Panel connection; the WM sends `stopped` on every session and xdpw ends its streams. |

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| <a id="f-cast-1"></a>F-CAST-1 Ask | Brave in Node Ops on a Meet call; Ghostty in Node Dev | Click Present → A window | The Transmit picker opens on the current view; Window lists **Ops** (Brave) and **Dev** (Ghostty), then Inbox. Nothing is captured yet; the lamp is dark. | G-APP-CAST-1 |
| <a id="f-cast-2"></a>F-CAST-2 Stream | As F-CAST-1 | Pick Ghostty running `watch -n1 date`; then Meta + 1 to a different Node | The call shows Ghostty. After leaving Dev, the clock in the shared view keeps ticking. `pw-top` shows one video stream. | G-APP-CAST-2 |
| <a id="f-cast-3"></a>F-CAST-3 On air | As F-CAST-2 | Look at Dev and the dock | Ghostty's frame carries the amber brackets; the remote view does not. The lamp reads **SCR Brave**. No animation after the lamp's single ring. | G-APP-CAST-3 |
| <a id="f-cast-4"></a>F-CAST-4 Stop | A display is shared | Open the lamp; choose Stop all | The stream ends in the app, the corner marks go and the lamp clears. | G-APP-CAST-4 |
| <a id="f-cast-5"></a>F-CAST-5 Contained | Session running | Run `wayland-info` from a terminal in a Node; call `transmit.pick` on desktopd from that terminal | No `ext_image_copy_capture_manager_v1` or foreign-toplevel list is advertised. desktopd refuses the pick. | G-APP-CAST-5 |
| <a id="f-cast-7"></a>F-CAST-7 Hold toasts | A display is shared with Hold on | Send three notifications | No toast appears; the slot reads **3 toasts held**; the Notices board lists all three. Stop: the count clears and no toast replays. | G-APP-CAST-7 |
| <a id="f-cast-6"></a>F-CAST-6 Cancel | The picker is open | Press Esc; repeat and wait 60 s | The app reports that sharing was declined both times; nothing streams. | G-APP-CAST-6 |

## Decisions

- Proposed: reuse `xdg-desktop-portal-wlr` (0.8.2 or newer, already 0.8.5
  in the pinned nixpkgs) as the ScreenCast backend and draw only the
  picker. A Mothership backend would own PipeWire production for no
  product gain.
- Proposed: the picker lives in the Panel so it shares the shell's
  analog language and Node names; the WM only serves pixels.
- Open: share a whole Node as one stream. It would need a virtual output
  the WM composes per Node; not offered by xdpw.
- Open: persist a choice with portal restore tokens for apps that ask.
- Spike first: confirm Brave/Chromium, Discord (Electron) and OBS accept
  window and monitor streams from xdpw over ext-image-copy-capture on
  wlroots 0.20, and measure the frame cost of a hidden shared window.
