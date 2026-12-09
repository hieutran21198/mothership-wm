# Fleet on Home

Home shows Mothership and every named Node inside the outer frame above
the dock. Click a ship or its name for Detail. **Tab** walks the ships in number
order without opening Detail, and **Space** opens or folds it. Press
**Enter** or click the spacecraft action to Connect. Unassigned windows appear in open space. Drag one onto a named ship to dock it. Click empty space or press **Escape** to clear the selection.
**Meta + 1**, bare **Meta**, or the Node dock's **Home** control returns to Home.
**Meta + Shift + 1** moves the focused window back to the Home map and
leaves the current Node open. See the [move flow](../../docs/software-knowledges/flows/tractor-beam-window.md#f-beam-2).

Press **Meta + P** on a focused window in a Node to pin it. On Home, click
its thumbnail beside the ship to enter that Node and focus the window.
Press **Meta + P** again on the focused window to unpin it. The
[pin flow](../../docs/software-knowledges/flows/pin-comms-window.md)
describes preview eligibility, overflow and the pin lifetime.

Use the existing session's private runtime directory to exercise the same
selection from the CLI. For example, in a terminal scoped to that session:

```sh
./bin/mothership-desktopd create Dev
./bin/mothership-desktopd create Review
./bin/mothership-desktopd focus Review
./bin/mothership-desktopd home
```

In Freely mode with motion on, the ships roam the frame on their own: a new Node jumps in
at the nearest top, left or right edge and a deleted Node jumps out there.
The hull plating (Sentinel Mothership and Cutter Nodes) lives in
`map-hull.c` with data in `map-hull-data.h`, exported from the approved
[Ship hull preview](../../docs/software-knowledges/system/ship-hull-preview.html). Selecting a ship
holds it and Mothership still. Docked holds ships at their last positions;
Freely takes off from there. Motion Off parks a freely roaming fleet in its
slots. Home fits the fleet to the output after resizing and keeps the frame
16 logical px above the dock. The
[Home fleet contract](../../docs/software-knowledges/system/center-map-ui.md)
describes ship selection, routes, the Connect relay and the arcade.

## Fleet Settings

On Home press **,** and choose **Fleet Settings**. Set **Ship mode**,
**Fleet size**, **Motion**, **Max FPS**, **Background**, and **Show Render
FPS**. In **Frame**, set outer margin (0–96 logical px), inner padding (0–64),
or **System Tray position**. Reset previews defaults, Cancel restores saved
values, and Save patches the changed settings. If Save fails, the form stays
open. Render FPS measures changed fleet-layer samples.

The existing `center_map` configuration section supplies these preferences.
`tray_corner` accepts `top-right` (default), `top-left`, `bottom-right`, or
`bottom-left`. The [System Tray flow](../../docs/software-knowledges/flows/use-system-tray.md)
describes the Home map entry point.
`ship_mode` accepts `docked` or `freely` (default).
`fleet_size_percent` accepts 50–150 (default 130). `max_fps` accepts 0 for
display refresh (default) or 15, 30, 60 or 120. `background` accepts
`transparent`, `blur` (default) or `color`. Enter `background_color` as
`#RRGGBB` in Color mode. Older `frosted` values still select Blur or Transparent
when `background` is absent. The shell theme owns the frame color.
`text` sets the label color. `font_family` selects the fleet label font.
The default is the selected pack's display family at 15 logical px. Existing
configurations may still contain `font_size`; ship tags use the size in the
[Home fleet contract](../../docs/software-knowledges/system/center-map-ui.md#hud-language).
`icons` maps exact Node names to local SVGs.
Relative paths resolve beside the configuration file. If an icon cannot
load, Panel uses the standard single-engine ship. The [sample
theme](testdata/map-override/override.json) demonstrates overrides.

Stored `animation` levels 0, 1 and 2 remain valid. Off skips the opening
sweep and Connect relay. Retired `grid` and `pan_speed_percent` values
can remain in existing configurations.

## User configuration

The [Home Panel](../../docs/software-knowledges/system/home-panel.md) uses the
same file for its preferences. The dock sizes automatically. Existing
`home_panel.width` values are ignored. **Panel gap** in Home Panel Settings
saves the bottom clearance as `home_panel.dock_gap` in logical pixels.

Keep preferences in **`~/config/.mothership/config.json`**. Modules and
keys use lowercase snake case; `center_map` and `wallpaper` are separate
top-level modules. Include only overrides. Missing sections and keys use
defaults in code. For example:

```json
{
  "center_map": {
    "ship_mode": "docked",
    "fleet_size_percent": 110,
    "max_fps": 30,
    "background": "color",
    "background_color": "#172531"
  },
  "wallpaper": {
    "dir": "~/Pictures/Wallpapers",
    "path": "~/Pictures/Wallpapers/my-wallpaper.png",
    "mode": "contain",
    "slideshow": true,
    "interval_minutes": 15,
    "order": "shuffle"
  }
}
```

[Night watch](../../docs/software-knowledges/flows/control-power.md) is stored as
`night_watch.mode` (`off`, `on` or `watch`) and `night_watch.kelvin`
(3400–6500, default 4200); the Power board writes only those two keys.
`night_watch.start` and `night_watch.end` (default `"20:00"` and `"07:00"`)
set the Watch period.

[Window Rules](../../docs/software-knowledges/flows/float-windows-by-rule.md)
are stored as `window_rules.float`, a list of at most 32 rules such as
`{"app_id": "brave-browser", "title": {"starts_with": "Meet –"}}`. The
title condition is one of `contains`, `starts_with` or `is`; omit `title`
to match any title. App IDs match exactly and titles case-sensitively.
Warnings name the rule number, never its text. An empty list removes the
key.

`muster.at_login` (`ask`, `always` or `off`; default `ask`, not written)
decides what the first Home of a session does with the
[muster roll](../../docs/software-knowledges/flows/muster-fleet-at-login.md).
The roll itself is `$XDG_STATE_HOME/mothership-wm/muster.json` (`0600`).

Per-Node [Silent running](../../docs/software-knowledges/flows/run-silent.md)
is stored sparsely as `nodes.<name>.silent_running` and, for the Default
Node, `default_node.silent_running` (`notices` or `notices_audio`; Off
removes the key). Node Panel Settings and its left-wing toggle write it.

Zero and false are valid where supported. Save in Fleet Settings writes
only to this file, including on first use. It does not alter other module
fields. If the file is malformed or managed through a symlink, UI Save
reports an error instead of replacing it. Startup never creates it.
From **Home** with Command Center closed, press **R** to reread the
file and its configured SVG and wallpaper assets. It does not restart the
session or reselect a workspace. A rejected
reload keeps the running configuration and logs the error. Saving a file
does not reload it automatically. Command Center, Settings and apps retain their own keyboard input. Runtime sockets and desktopd's saved
Node data stay separate from preferences.

Compatibility: an explicit `MOTHERSHIP_MAP_THEME` or
`MOTHERSHIP_WALLPAPER_CONFIG` supplies a launch-specific baseline for
that module; keys in the canonical file take precedence. Those developer
paths and their relative assets are never copied or written by Settings.
Before the canonical file exists, the app also accepts legacy settings at
`$XDG_CONFIG_HOME/mothership-wm/center-map.json` (normally under
`~/.config`). The first Settings Save carries the legacy overrides into
the canonical file and leaves the old file unchanged. If you create the new
file yourself, include any old overrides you still want: missing keys never
fall back to the old settings file once a canonical file exists.

## Session wallpaper

Press **B** on focused Home, run `wallpaper` in Slash, or choose **Wallpaper &
Slideshow ↗** in **Home Panel Settings** to browse a local wallpaper folder,
preview candidates live on Home, or configure a folder slideshow. See
[Choose a wallpaper or run a folder slideshow](../../docs/software-knowledges/flows/choose-wallpaper-and-slideshow.md).

Set `wallpaper.path` to a local `.png`, `.jpg`, `.jpeg`, `.webp` or H.264 `.mp4`
file (`~/`-prefixed, relative to the configuration file's directory, or
absolute). Leave it empty with `wallpaper.slideshow` off to use the active theme
pack's bundled wallpaper. `wallpaper.mode` is `cover` (default; crop to fill) or
`contain` (fit without stretching). Static images are limited to 4096 px per
axis; MP4 is limited to 4096 × 2160.

Set `wallpaper.dir` to a local folder and `wallpaper.slideshow` to `true` to
rotate top-level supported assets on `wallpaper.interval_minutes` (`1–1440`,
default `15`; board presets `5m`, `15m`, `30m`, `1h`, `4h`) in `wallpaper.order`
(`name` default, or `shuffle`). Rotation continues across Home and Nodes,
crossfading static slides over 240 ms when Motion and GTK animations are
enabled, and responds to `wallpaper next`, `wallpaper previous`,
`wallpaper pause` and `wallpaper resume` in Slash.

An MP4 loops silently on the existing paint-only wallpaper layer.
In **Home Panel Settings → Video wallpaper** (or **Video: Off** in the
Wallpaper board), off displays the pack's static PNG in Single mode and skips
`.mp4` items during slideshow rotation without losing the saved path or folder.
Existing MP4 settings remain enabled if no switch value has been saved; the JSON
key is `wallpaper.video_enabled`. Enable video only if its performance trade-off
is acceptable, especially at 4K.

The panel loads the GStreamer runtime on demand and prefers NVDEC if present,
with H.264 software decoding as a fallback. The normal devenv launch
provides the plugins. Video does not feed the static wallpaper blur cache;
the compositor supplies video frost when available. A corrupt file on Home **R** leaves
the previous wallpaper running. A startup or playback failure falls back
to static PNG. This affects only Mothership, not the COSMIC wallpaper.
