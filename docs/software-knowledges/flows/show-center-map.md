# Use the fleet on Home

Supports [See and use the fleet on Home](../goals/use-home-fleet.md#see-and-use-the-fleet-on-home).
The [fleet UI contract](../system/center-map-ui.md) owns its appearance.

### F-MAP-1

Start a managed session. As soon as desktopd acknowledges Home, Panel shows
the fleet inside the outer frame above the Home dock. Connect to a Node, then
return with bare Meta or the dock's Home control. The same Home screen appears. All apps
stay alive in their workspaces. M has no view-switching action.

### F-MAP-2

Create several named Nodes, including one without a number key. Resize the
output in both directions. Panel places Mothership and the named ships inside
the current frame and uses the same live positions for labels, routes,
effects and click targets. [Pinned previews](pin-comms-window.md) reflow relative
to their ships. In Transparent and Blur, the wallpaper remains visible between ships. There is no
world outside the viewport, grid or minimap.

### F-MAP-3

Open Home Panel Settings with comma and choose Fleet Settings. Preview the
Fleet size slider and each background. In Color, enter a solid color and
check that the frame strokes keep their theme color. Set Max FPS to 15 while
the fleet is moving and check the animation cadence. Cancel and verify that
the saved appearance and cap return. Reopen, set a value and save.
Save patches only changed keys in the
[user configuration](../../../apps/panel/CENTER_MAP.md#user-configuration).
R on focused Home reloads valid external edits. Stored Node identities,
shortcut numbers, wallpaper preferences and icon overrides survive the change.

### F-MAP-4

Drag or scroll between ships. Neither moves a ship. Slash accepts typed commands.
Overlays own their keys and dismiss clicks. Returning from an overlay
resumes ship interactions on Home. Keys typed in an app go to that app.

### F-MAP-5

Click a ship or its label. Panel shows its detail and dashed route from
Mothership. A blank click or Escape clears selection. Enter or the card's
Connect action requests the existing workspace handoff. Wait for WM
acknowledgement before showing the workspace. A rejected preparation
leaves the user on Home. Number keys use the existing assigned slots.
Find unassigned windows by their [independent Home markers](use-home-inbox.md).

### F-MAP-6

In Freely mode with motion enabled, watch focused Home. Mothership and every named ship
cruise independently across the frame without covering each other's names,
and turn toward their travel direction. Select a ship: it and Mothership
brake to a stop while Detail is open. Create a Node: it jumps in at the
nearest top, left or right edge as Mothership sends a comms pulse, and
glides to a free spot. Delete a Node: it is dismissed, flies to the nearest
edge and jumps out. Unfocus Home and the fleet freezes. Set Ship mode to Docked while ships are
moving, then verify the hulls straighten and the thrust fades at the last
positions. Switch to Freely and verify departure from those positions.
With Freely selected, turn Motion Off and verify that ships return to their
slots. See
[Roaming fleet](../system/center-map-ui.md#roaming-fleet).

### F-MAP-7

Select an empty named Node and choose **Turn back** in Detail. Panel opens
a modal confirmation over the map, names the Node, and states that the
Node and any saved loadout will be deleted. Cancel receives initial focus.

Cancel or press Escape and verify the Node remains. Reopen the confirmation
and choose **Delete Node**. Panel uses [normal Delete](use-command-center.md#delete-a-node)
and closes the confirmation on success. The updated catalog removes the
ship, with the dismiss motion in Freely mode when motion is enabled. If a live window joins before
desktopd checks membership, show the service error and keep the Node.

Verify that Mothership, the Default Node, and a named Node with a mapped
or temporarily unmapped window offer no Turn back action. When WM membership
is unavailable, the action is hidden.
