# Live scene glass

The shell provides popup chrome and the compositor paints glass behind it.
It samples the scene below each glass layer and keeps the popup's ink sharp.
Pixels stay in the WM. Window frames are solid metal and use no glass.

## Supported surfaces

Live scene glass covers the Notices board and the two Slash panes (results
and prompt) in Home or a Node. Slash result highlights add a local tint to
the pane glass. The compositor
advertises the supported popup slots to the watched panel. When it does
not advertise a slot, that popup uses a translucent tint over the live
scene and does not request GPU work. For diagnostics, set
`MOTHERSHIP_EXPERIMENT_GRID_FROST=0` on both processes to disable live
glass and restore the popup's wallpaper-sampled backdrop.
Notices board items add a local tint to the same glass;
they do not sample the wallpaper again.

The shell reports the popup's logical bounds and current opacity to the
WM. The request uses a fixed slot for each popup and is available only to
the watched shell client. Zero opacity or an unmapped popup disables the
slot. The effect does not own keyboard focus, pointer hits, or layout.
The renderer samples the current background, wallpaper and visible app
branches in scene order. It excludes the shell, the front of the popup and
other popup effects. A Map Settings effect needs a different source boundary
that includes the Center Map display.

The compositor draws the region into a small GPU target with a source
margin for the blur taps. The visible result is at most 304 × 192 pixels;
it uses no full-output copy or CPU readback. The separable Gaussian uses
seven linearly filtered samples per direction, covering thirteen adjacent
texels with no skipped columns or rows. The capture and first pass cover
only texels needed by the mask and its taps. On a refresh, scene damage
covers the previous and current masks so a moved popup clears the old
glass. The WM caches the mask until the geometry changes. It reuses the
blur while visible and the sampled sources stay the same. A state change
on a source that intersects the mask or its sampling margin invalidates
the blur even if that source reports damage elsewhere. Hiding a popup releases
its targets.

With explicit sync, wait on each source acquire point and register the
capture pass's completion on every participating source's release merger
before queuing any client-buffer read. Keep the result on the GPU. Render
the chrome directly over the scene during movement or resize. Restore
glass with a fresh capture when the scene settles. Unsupported inputs or a
failed fence use that same chrome fallback.

## Review

In a disposable session, place two visibly different app windows and
wallpaper under one popup. Change app content without closing the popup:
the blurred region must follow the visible layers and the labels must
stay sharp. Test resize, Escape, outside click, and switching between
both popup types. Try the GTK default renderer and Cairo with the WM
still using GLES. Compare open and closed frame traces at 4K/150% on the
same fixture. A private nested trace is not native DRM acceptance.

### Private 4K prototype check

On RTX 4060, at a 3840 × 2160 headless output with scale 150% and
explicit sync on, both actual popups reused their cached textures on a
static scene. A high-contrast change inside the halo altered the sampled
edge; another change outside reused the cache. Both refreshed when the
EGL test app submitted a changed frame. With 30 synthetic drag/settle
cycles per popup in each run, cache-hit check p95 stayed at or below
0.004 ms. Release-to-submit p95 was 0.79–0.92 ms for App Grid and
1.08–11.42 ms for Notices board. The worst sample was 13.43 ms.
This is compositor timing on a disposable headless output. It is not a
physical-display time-to-visible measurement, a video wallpaper check,
or a result from the user's desktop.
