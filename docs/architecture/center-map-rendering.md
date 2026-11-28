# Home fleet rendering and input

desktopd publishes the WM's acknowledged selection. Panel presents one fleet
HUD on Home and removes it when a workspace opens. A prepared Connect can
retain the outgoing HUD through the acknowledged reveal. The WM owns the
workspace, seat, keyboard focus, output geometry and application surfaces.

Panel fits Mothership and the live Node catalog to the available logical
rectangle inside the shared chamfered frame. The dock sets the bottom
edge and the optional Home guide reserves a band inside it. Paint, hit
testing, route animation and pinned-preview placement read the same ship
positions. Output resize, frame spacing and catalog changes recalculate
the slots. The frame has no camera, grid renderer or off-screen world.

With motion, `map-drift.c` owns the roaming positions, headings and the
launch/dock animations; `map_hud.c` seeds it from the slots on the first
settled Home frame and feeds it each ship's painted box. One frame-clock
tick on the ship layer advances it and invalidates the ship, Mothership,
route, music-zone and Detail layers; pinned tile rectangles follow through
the existing deduplicated pin layout request. The tick stops whenever the
route is paused, so an idle unfocused Home does not repaint. Motion Off
drops the drift state and paints the slots.

With motion enabled, the first Home presentation draws the frame and a
single radar sweep before revealing the fleet. The paint-only Wayland
subsurface damages the moving strip. Its GTK fallback uses the same
monotonic timeline. Returning from a workspace shows the fleet immediately.
Wallpaper uses the configured viewport cover or contain transform. Physical
buffers follow output scale independently of logical input coordinates.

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

Frosted caches a bounded downsample of the wallpaper in the GPU context,
aligned with Clear and clipped to the same outline. It never samples apps,
icons or text and does not rerun on movement. If GLES is unavailable, use
Clear with the normal frame; no dynamic CPU blur or second renderer.

Fleet arcade uses the same frame above the dock. Its chamfered field is one immutable texture at
the actual device scale, rebuilt on arcade entry or a changed allocation
or scale. Dynamic sprites, shots, and effects use a rectangular clip
inside the corner cuts. They never turn the entire static field into a
per-frame alpha mask. Oversize fields or allocation failure use retained
Cairo for the field alone. Resize does not reset the simulation.

See the [use flow](../software-knowledges/flows/show-center-map.md) and
[native guide](../../apps/panel/CENTER_MAP.md). For instrumentation and A/B checks,
use the [render performance runbook](../runbooks/render-performance.md).
