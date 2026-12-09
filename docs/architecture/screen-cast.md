# Screen cast

**Status:** design approved by the owner 2026-12-02 and implemented the same
day; awaiting native acceptance. Supports
[Share a display or a window from an app](../software-knowledges/goals/use-apps-and-input.md#share-a-display-or-a-window-from-an-app)
and [Transmit](../software-knowledges/flows/transmit-screen.md).

Mothership reuses the standard Wayland screen cast stack and adds only a
picker. Pixels go WM → `xdg-desktop-portal-wlr` → PipeWire → app. The Panel
carries the choice, never frames; desktopd takes no part.

```
app ──ScreenCast──▶ xdg-desktop-portal ──▶ xdpw ──chooser_cmd──▶ mothership transmit-pick
                                            │                          │ mothership-transmit.sock
                                            │                          ▼
                                            │                    Panel picker
                                            └─ext-image-copy-capture─▶ WM   (frames)
                                            └─PipeWire stream─────────▶ app
```

## Ownership

| Part | Owns | Does not own |
| --- | --- | --- |
| Session launcher | Starting xdpw (`MOTHERSHIP_XDPW` from the `panel-native` devenv profile or the Mothership Dev login, else the link `panel:build` puts beside the build, else its D-Bus service) beside the GTK backend on the private app bus; its config (`chooser_type=dmenu`, the chooser command, `max_fps=60`); `PIPEWIRE_RUNTIME_DIR`; writing `c<PID>` on the WM identity pipe; `MOTHERSHIP_TRANSMIT_BACKEND_PID` for the Panel | Policy, frames |
| WM (`apps/wm/screencast.c`) | `ext_image_copy_capture_manager_v1`, `ext_output_image_capture_source_manager_v1`, `ext_foreign_toplevel_list_v1` and `ext_foreign_toplevel_image_capture_source_manager_v1`, advertised only to the announced backend; one foreign-toplevel handle per mapped window; a private scene per window capture; the TX frame marks; `transmit_*` events and `stop_transmit` (map-pointer protocol v43) | Choosing the source |
| Panel | The private picker socket and its peer check, the picker, toast holding, the Sound board's Transmitting row and Stop all | Capture protocols |
| `mothership transmit-pick` | Parsing the backend's candidate lines, asking the Panel, printing the chosen line | Any decision |

## Rules

- The capture globals follow the input-method pattern: one display global
  filter admits them only to the client whose PID the launcher named
  (`c<PID>`, `c0` withdraws), and input-method globals only to Fcitx.
- The picker socket is `0600` in the session runtime dir. The Panel answers
  a peer of the same UID that is the backend or descends from it within a
  few generations (the chooser runs through `/bin/sh -c`).
- A window capture renders a separate `wlr_scene` that holds only
  `wlr_scene_xdg_surface_create` of that window. wlroots' scene-node source
  would otherwise capture a region of the shared scene: other windows,
  shell layers, or another Node behind a hidden one. The private scene's
  virtual output also drives the window's frame callbacks while hidden.
- An output capture copies the composed output frame, so anything drawn on
  screen is in it: there are no on-screen marks for a shared display.
  Night watch is a CRTC gamma table and stays out of both kinds of capture.
- Stop sends `stopped` on each session; ending a window removes its private
  scene, which stops its sessions too. A scene is freed on idle after its
  last session ends.
- Window identity in the picker is the foreign-toplevel identifier the WM
  pairs with the live Window ID; both are session-scoped.
- A frozen (Cryosleep) source is not thawed by capture.

## Remaining checks

1. Share from Brave (a Meet test page), Discord and OBS in the native
   session; record DMA-BUF or SHM and the CPU cost at 1080p60.
2. Measure a hidden shared window's cost at the stream rate.
3. The portal does not pass the requesting app to the chooser, so the
   picker cannot name it.
