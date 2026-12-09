# Choose a wallpaper or run a folder slideshow

**Status:** design approved and implemented 2026-12-09, awaiting native acceptance.
Supports [Choose a wallpaper or run a folder slideshow](../goals/use-apps-and-input.md#choose-a-wallpaper-or-run-a-folder-slideshow).
Design: [Wallpaper picker preview](../system/wallpaper-picker-preview.html).

Trigger and preconditions: on focused Home, the user presses **B**, runs
`wallpaper` in Slash (from a Node, Slash marks `wallpaper` **Returns Home** and
opens it after Home is acknowledged), or chooses **Wallpaper & Slideshow ↗** in
**Home Panel Settings** (comma); or the saved configuration has
`wallpaper.slideshow` enabled at startup or after `settings reload` (**R** on
Home).

Participants and outcome: the Panel owns directory scanning, off-thread
thumbnail and wallpaper decoding (`.png`, `.jpg`, `.jpeg` and `.webp` up to
4096 × 4096 px, plus H.264 `.mp4` up to 4096 × 2160), the
`mothership-wallpaper` paint-only layer, 240 ms static crossfade, static GPU
frost cache, analog scene-glass texture, GStreamer MP4 playback, the slideshow
timer, and writes to `~/config/.mothership/config.json`. The private session
bus `FileChooser` portal optionally selects a folder when **Browse…** is used.
The WM receives no image buffers or file paths; it participates only through
the existing `map_pointer_video_frost` toggle when an MP4 clip is active under
**Blur**.

Local transaction or state change: browsing changes only the Panel's in-memory
draft backdrop and defers scheduled slide ticks while the board is open.
**Apply** validates the selection and atomically updates `wallpaper` in
`~/config/.mothership/config.json` through `internal/userconfig` (refusing
symlinks and malformed files), promotes the prepared backdrop, starts or stops
the slideshow timer, and frees the board's thumbnail surfaces on close.

Failure and recovery: a missing or unreadable folder, an empty catalog, an
oversized image (above 4096 px per axis), or a failed config write keeps the
board open with an inline message and leaves the running saved wallpaper
intact. During slideshow rotation, an asset that fails validation or decode is
logged and skipped while the previous wallpaper stays on screen.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Open | Panel | Snapshot the active wallpaper state and open the centered analog glass **Wallpaper** board 16 logical px above the Home dock with at least 8 logical px clearance inside the fleet frame, using the active pack's `glass`, `well`, `edge`, `text` and `focus` roles. Defer scheduled slide ticks while the board is open. |
| Scan folder | Panel (and optional FileChooser portal) | Read top-level regular `.png`, `.jpg`, `.jpeg`, `.webp` and `.mp4` files from `wallpaper.dir` (resolved against `~` or the config directory; bounded to 512 entries, sorted by name). **Browse…** requests a directory from the session `FileChooser` portal without closing the board on portal focus transfer, falling back to inline path editing if unavailable. **Rescan** (or **Enter** inside the Folder field) re-reads the directory on demand. Decode compact thumbnails (up to 320 × 180) on bounded background workers. |
| Browse and configure | Panel | Switch source mode (**Pack default**, **Single**, **Slideshow**), fit (**Cover**, **Contain**), **Video wallpaper** (**Off**, **On**), and, for **Slideshow**, interval (**5m**, **15m**, **30m**, **1h**, **4h**) and order (**Name**, **Shuffle**). Navigate cards with **W / A / S / D**, arrow keys or click; while the directory field has focus, **B** and **W / A / S / D** type text and arrows move the caret. Selecting a card previews its full backdrop and fleet frost on Home. |
| Apply or cancel | Panel (and WM for video frost) | **Apply** (**Enter** outside Cancel, Browse, Rescan and the path field) patches `wallpaper` in `~/config/.mothership/config.json`, commits the prepared image or MP4 (updating `map_pointer_video_frost` if video state changed), arms the slideshow timer when **Slideshow** is active with eligible items, and closes the board. **B** (outside the path field), **Cancel** or **Escape** restores the saved wallpaper and timer and frees draft resources. |
| Rotate and steer | Panel | On each timer boundary across Home and active Nodes (deferred only while an interactive preview board is open), or on `wallpaper next` / `wallpaper previous` in Slash or the board transport, decode the next eligible asset off-thread (skipping `.mp4` when `video_enabled` is `false`), swap the retained wallpaper and static frost on the GTK thread with a 240 ms crossfade when Motion and GTK animations are enabled (instant with Motion Off or MP4), and rest with zero idle redraws once settled. `wallpaper pause` and `wallpaper resume` suspend and resume the session timer without rewriting `config.json`. |

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| <a id="f-wall-1"></a>F-WALL-1 Scan and folder errors | A folder with PNG, JPEG, WebP, MP4, a subfolder and an unsupported text file; plus a nonexistent path | Open **Wallpaper** with **B**, set or browse to the folder, then test a missing path and **Rescan** | Only top-level supported regular assets appear as cards with format badges; while typing in the path entry, **B** and **W / A / S / D** enter literal text. A missing or empty folder shows an inline diagnostic without clearing the active wallpaper. | G-APP-WALL-1 |
| <a id="f-wall-2"></a>F-WALL-2 Live preview and cancel | Classic or Atlas active with a saved wallpaper | Open **Wallpaper**, browse cards with **W / A / S / D**, switch **Cover** / **Contain**, then press **B** or **Escape** | Home's backdrop, fleet frost and analog glass update to each previewed candidate while the board keeps the active pack's palette and marks **✓ Current** vs **Previewing**. **B** or **Escape** restores the saved wallpaper and fit with no config write. | G-APP-WALL-2 |
| <a id="f-wall-3"></a>F-WALL-3 Sparse save and reload | `config.json` contains `center_map`, `night_watch` and an unknown custom key under `wallpaper` | Configure **Slideshow** (`~/Pictures/Wallpapers`, `15m`, `Shuffle`, `Contain`), click **Apply**, and restart or press **R** on Home | Only changed `wallpaper` keys are patched; unrelated modules and custom keys remain intact. If `config.json` is a symlink, **Apply** reports the error and stays open. | G-APP-WALL-3 |
| <a id="f-wall-4"></a>F-WALL-4 Slideshow across views, crossfade and idle redraw | A folder of PNG/JPEG/WebP images and one MP4; **Slideshow** applied | Enter a Node and let a scheduled tick run; run `wallpaper next`, `wallpaper previous`, `wallpaper pause` and `wallpaper resume`; turn **Video wallpaper** off; delete one file before the next advance; record `render-debug` after the 240 ms crossfade settles | Rotation advances in both Home and Nodes; static transitions crossfade over 240 ms when Motion and GTK animations are on and settle immediately with Motion Off; with **Video wallpaper** off, `.mp4` cards are skipped; the missing file is skipped while keeping a valid backdrop; settled static slides produce zero wallpaper or frost-rebuild frames while idle. | G-APP-WALL-4 |
| <a id="f-wall-5"></a>F-WALL-5 Pack default vs user override | **Wallpaper** set to **Pack default**, then switched to **Single** or **Slideshow** | Open the **Theme switcher** (**T**) and preview/apply Atlas and Classic; open **Home Panel Settings** (comma) | Under **Pack default**, switching themes swaps the pack wallpaper. Under **Single** or **Slideshow**, theme switches keep the user's wallpaper override. **Home Panel Settings** shows the current wallpaper summary, synchronizes **Video wallpaper**, and opens **Wallpaper** via **Wallpaper & Slideshow ↗**. | G-APP-WALL-5 |

## Decisions

- Owner-approved 2026-12-09: open the **Wallpaper** board with bare **B** on
  focused Home (**B** opens and closes per **IM-3** while leaving
  **W / A / S / D** free for 2D grid navigation), with `wallpaper` in Slash, and
  from **Home Panel Settings → Wallpaper & Slideshow ↗**.
- Owner-approved 2026-12-09: accept regular local `.png`, `.jpg`, `.jpeg` and
  `.webp` static images up to 4096 × 4096 px alongside H.264 `.mp4` clips up to
  4096 × 2160, scanned on demand without an `inotify` watcher.
- Owner-approved 2026-12-09: crossfade static-to-static slide transitions over
  240 ms when Motion and GTK animations are enabled (instant swap when Motion
  is Off, GTK animations are disabled, or transitioning to/from MP4), settling
  to zero idle redraws.
- Owner-approved 2026-12-09: keep the slideshow timer rotating on schedule
  while inside a Node as well as on Home, deferring scheduled ticks only while
  an interactive preview board (**Wallpaper** or **Theme switcher**) is open.
