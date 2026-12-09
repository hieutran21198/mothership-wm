# Choose a wallpaper or run a folder slideshow

**Status:** proposed 2026-12-09, not approved. See the
[Wallpaper picker preview](../system/wallpaper-picker-preview.html).

The desktop user needs to browse a local wallpaper folder, preview and apply an
image or silent video loop, or rotate a folder on a schedule from the shell,
because editing `~/config/.mothership/config.json` by hand and pressing **R**
on Home does not show available assets or rotate a collection.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-WALL-1 Folder catalog | Set a local wallpaper folder by editing its path or picking a directory through the session file chooser, scan its top-level regular image and H.264 MP4 files on demand without a background filesystem watcher, and browse thumbnails on Home. | [F-WALL-1](../flows/choose-wallpaper-and-slideshow.md#f-wall-1) |
| G-WALL-2 Live preview and rollback | Choose **Pack default**, **Single** or **Slideshow**, set **Cover** or **Contain**, toggle **Video wallpaper**, and move through thumbnails with **W / A / S / D**, arrows or pointer to preview the backdrop and fleet frost live on Home while the board keeps the active pack's glass palette. **Cancel** or **Escape** restores the saved wallpaper and timer. | [F-WALL-2](../flows/choose-wallpaper-and-slideshow.md#f-wall-2) |
| G-WALL-3 Sparse configuration | **Apply** writes only changed `wallpaper` keys (`path`, `dir`, `mode`, `video_enabled`, `slideshow`, `interval_minutes`, `order`) to `~/config/.mothership/config.json`, preserving unrelated modules, custom fields and legacy migration rules. | [F-WALL-3](../flows/choose-wallpaper-and-slideshow.md#f-wall-3) |
| G-WALL-4 Slideshow rotation | With **Slideshow** enabled, the Panel rotates eligible folder assets on the configured interval in **Name** or **Shuffle** order, skips `.mp4` files when **Video wallpaper** is off, skips unreadable files without blanking the backdrop, responds to `wallpaper next`, `wallpaper previous`, `wallpaper pause` and `wallpaper resume`, and schedules zero extra redraws while settled between static slides. | [F-WALL-4](../flows/choose-wallpaper-and-slideshow.md#f-wall-4) |
| G-WALL-5 Pack and Settings handoff | **Pack default** tracks the active shell pack across the [theme switcher](../flows/use-gtk-application-theme.md#switch-the-shell-theme-from-home), while **Single** and **Slideshow** overrides take precedence over pack defaults. **Home Panel Settings** summarizes the active wallpaper source, keeps **Video wallpaper** synchronized, and opens the board. | [F-WALL-5](../flows/choose-wallpaper-and-slideshow.md#f-wall-5) |

Not in scope: remote image URLs, recursive library indexing or background
`inotify` watchers, per-Node wallpapers, or changing the host desktop's
wallpaper outside Mothership.
