# Live scene glass

The shell provides popup chrome. The compositor paints glass behind it
and behind Flow and Stage frames. It samples the scene below each glass
layer and keeps frame ink and client content sharp. Pixels stay in the WM.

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

In Flow and Stage, a standalone frame uses a mask around its client area.
A group uses one layer below its chrome and members. The mask covers the
group header, gutters and member bezels and excludes every client area.
The WM clips the blurred texture at the exact client bounds when it
composites each frame. The reduced texture includes the filter samples
needed to carry blur all the way to the edge of each bezel.
The member bezels have no separate fill. Both masks replace the sharp
background at full strength, with the standalone frame tint drawn on top.

The compositor draws the region into a small GPU target with a source
margin for the blur taps. The visible result is at most 304 × 192 pixels;
it uses no full-output copy or CPU readback. The separable Gaussian uses
seven linearly filtered samples per direction, covering thirteen adjacent
texels with no skipped columns or rows. The capture and first pass cover
only texels needed by the mask and its taps. On a refresh, scene damage
covers the previous and current masks so a changed split clears the old
glass. The WM caches the mask until the geometry changes. It reuses the
blur while visible and the sampled sources stay the same. A state change
on a source that intersects the mask or its sampling margin invalidates
the blur even if that source reports damage elsewhere. Hiding a window,
group or popup releases its targets.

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
same fixture. For Group, also put a sharp two-tone edge under the header
and gutter. The edge must stay sharp outside the group, blend continuously
inside the glass, and leave app pixels unchanged. A private nested trace is
not native DRM acceptance.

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
