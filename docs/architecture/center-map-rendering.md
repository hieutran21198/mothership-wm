# Home fleet rendering and input

desktopd publishes the WM's acknowledged selection. Panel presents one fleet
HUD on Home and removes it once a workspace has opened over it. The WM owns the
workspace, seat, keyboard focus, output geometry and application surfaces.

Panel fits Mothership and the live Node catalog to the available logical
rectangle inside the shared chamfered frame. The dock sets the bottom
edge and the optional Home guide reserves a band inside it. Paint, hit
testing, route animation and pinned-preview placement read the same ship
positions. Output resize, frame spacing and catalog changes recalculate
the slots. The frame has no camera, grid renderer or off-screen world.

Panel saves the preferred dock gap with the Home settings. Private Wayland
version 41 sends that preference to the WM on the authenticated Panel
connection. The WM returns the effective gap when window or group
maximization changes it. Panel and WM use the same logical dock geometry
for the Home frame, its clips and hit tests, the Node work area and the tray.

The Load bay reserves or releases fleet space once when it opens or closes. The
split pane keeps its full allocation during the slide and clips the translated
child at the pane edge. Compact layouts and disabled GTK animations settle
immediately.

With motion, `map-drift.c` owns the roaming positions, headings and the
launch/dock animations; `map_hud.c` seeds it from the slots on the first
settled Home frame and feeds it each ship's painted box. One frame-clock
tick on the ship layer advances it and invalidates the ship, Mothership,
route, music-zone and Detail layers; pinned tile rectangles follow through
the existing deduplicated pin layout request. The tick stops whenever the
route is paused. Docked retains the live poses, advances only the settling
turn and thrust fade, then removes the fleet tick. Switching back resumes
from the retained positions. Geometry changes refit those same poses against
their current painted bounds. Freely with Motion Off paints the slots.

Hull plating is static in hull space. Panel rasterizes it once per hull
and pixel density at twice the device scale, and GSK rotates that texture
with linear filtering each frame. Thrust, the hull edge, rings and other
state effects stay live Cairo above and below it, so the opaque edge covers
the resampled rim. A hull box that reaches the frame's chamfers or tray band
keeps the single clipped Cairo paint. Custom icons and Arcade are unchanged.

Map animation callbacks share the same cap decision per GDK frame clock.
Use elapsed time across sampled frames to retain animation speeds and
durations. Pointer, layout, and state-change updates stay immediate.

With motion enabled, the first Home presentation draws the frame and a
single radar sweep before revealing the fleet. The paint-only Wayland
subsurface damages the moving strip. Its GTK fallback uses the same
monotonic timeline. Returning from a workspace skips that intro.
Wallpaper uses the configured viewport cover or contain transform. Physical
buffers follow output scale independently of logical input coordinates.

For [Dock and slip](../software-knowledges/system/center-map-ui.md#dock-and-slip),
the WM draws the whole switch in its scene graph from the live client
surfaces, so no workspace image is captured. Protocol version 51 carries two
Panel requests: `set_view_motion` states whether motion is on, and
`set_view_anchor` gives the ship's painted center, radius and key order once
per view change. The WM projects the destination and moves focus first, then
holds the previous view for at most 50 ms while it waits for that anchor.
Leaving frames move to a separate scene tree without input until their
motion ends. The fleet surface sits below the application windows and the WM
fades it; the Panel keeps it painted until the fade is over. At rest there is
no animation tick.

The WM sends primary-button sequences over private Wayland for uncovered
points inside the Home frame. Panel resolves ship, label, card and blank
clicks, and cancels clicks that cross the drag threshold. Closing a popup
with an outside click consumes that click. Wheel input never moves the
fleet. Arcade alone opts into scoped pointer aim.

Panel places pinned preview tiles with the same fleet geometry. The
[pin protocol](../software-knowledges/flows/pin-comms-window.md#contract)
carries pin membership, logical tile rectangles and activation. The WM
owns the preview layer, image buffers and tile hit tests. It reuses the
tray's thumbnail path and draws above the fleet background and below
foreground overlays. UI frames and pointer data stay on the Wayland path.

For [Home window markers](../software-knowledges/flows/use-home-inbox.md),
Panel owns the frame-relative slots, hit testing and transfer animation.
Protocol version 32 adds passive Home hover and one read-only preview box.
The WM reuses its thumbnail layer and the existing client buffer for the
preview. desktopd receives only assignment and focus commands with the
session Window ID and destination. It publishes the minimize-to-Home designation on
the window snapshot and update stream. Panel resolves icons for mapped
unassigned windows from their application IDs using the installed desktop
catalog and GTK icon theme. The static markers retain their paint while an
independent overlay draws the drag line, target ring and acknowledged
flight. The line uses GTK's existing frame scheduling and reuses the fleet
positions for targeting. Its paint is invalidated only when the visible
drag geometry changes.

For the [Void drop](../software-knowledges/flows/use-home-inbox.md#f-home-4),
protocol version 33 lets the authenticated Panel request a normal close by
Window ID. The WM checks the active Home fleet and the live unassigned
toplevel, then reports unmap of the requested window. Panel draws the
target and runs the icon flight on its existing aim layer. Window
membership and removal continue through the desktopd stream.

The [picture-in-picture player](../software-knowledges/flows/use-picture-in-picture.md)
is a live client surface in a WM scene branch above the fleet and below the
shell overlays. The project-local wlroots patch lets the experimental
`xx_pip_v1` role use the normal xdg-surface configure, map and unmap
lifecycle. For PiP only, an already-sent configure permits the early
GTK buffer observed in Firefox. Other xdg roles still require their usual
acknowledgement. The native player stays outside the Node catalog and focus
cycle. Private Wayland v34 sends a settled Home footprint to the Panel.
Panel fits its fleet and markers above it, and reports when Detail must
cover it. A Return to source event carries only the origin Window ID
to the existing desktopd focus path. The app can name the origin explicitly.
If it leaves the origin out, the WM uses the focused or only mapped
toplevel on the same Wayland connection.

Blur caches a bounded downsample of the wallpaper in the GPU context,
aligned with Transparent and clipped to the same outline. Blur samples
only the wallpaper. If GLES is unavailable, use unblurred wallpaper with
the normal frame. Color paints an opaque fill on the retained frame layer.
Both Transparent and Color disable wallpaper blur.

Fleet arcade uses the same frame above the dock. Its chamfered field is one immutable texture at
the actual device scale, rebuilt on arcade entry or a changed allocation
or scale. Dynamic sprites, shots, and effects use a rectangular clip
inside the corner cuts. They never turn the entire static field into a
per-frame alpha mask. Oversize fields or allocation failure use retained
Cairo for the field alone. Resize does not reset the simulation.

See the [use flow](../software-knowledges/flows/show-center-map.md) and
[native guide](../../apps/panel/CENTER_MAP.md). For instrumentation and A/B checks,
use the [render performance runbook](../runbooks/render-performance.md).
