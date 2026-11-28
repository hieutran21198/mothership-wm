# Use the fleet on Home

Supports [See and use the fleet on Home](../goals/show-center-map.md).
The [fleet UI contract](../system/center-map-ui.md) owns its appearance.

### F-MAP-1

Start a managed session. As soon as desktopd acknowledges Home, Panel shows
the fleet inside the outer frame above the Home dock. Connect to a Node, then
return with bare Meta or Disconnect. The same Home screen appears. All apps
stay alive in their workspaces. M has no view-switching action.

### F-MAP-2

Create several named Nodes, including one without a number key. Resize the
output in both directions. Panel places Mothership and the named ships inside
the current frame and uses the same live positions for labels, routes,
effects and click targets. [Pinned previews](pin-comms-window.md) reflow relative
to their ships. The wallpaper remains visible between ships. There is no
world outside the viewport, grid or minimap.

### F-MAP-3

Open Home Panel Settings with comma and open fleet appearance settings.
Preview the border, spacing or glass and cancel. Reopen, change a value
and save. Save patches only changed keys in the
[user configuration](../../../apps/panel/CENTER_MAP.md#user-configuration).
R on focused Home reloads valid external edits. Stored Node identities,
shortcut numbers, wallpaper preferences and icon overrides survive the change.

### F-MAP-4

Drag or scroll between ships. Neither moves a ship. W enters Default
Node when enabled, and slash accepts typed commands.
Overlays own their keys and dismiss clicks. Returning from an overlay
resumes ship interactions on Home. Keys typed in an app go to that app.

### F-MAP-5

Click a ship or its label. Panel shows its detail and dashed route from
Mothership. A blank click or Escape clears selection. Enter or the card's
Connect action requests the existing workspace handoff. Wait for WM
acknowledgement before showing the workspace. A rejected preparation
leaves the user on Home. Number keys use the existing assigned slots.
Click Mothership for Default Node detail and Inbox membership when enabled.

### F-MAP-6

With motion enabled, watch focused Home. Mothership and every named ship
cruise independently across the frame without covering each other's names,
and turn toward their travel direction. Select a ship: it and Mothership
brake to a stop while Detail is open. Create a Node: it launches from
Mothership with an ease-out and joins the fleet. Delete a Node: it flies
back into Mothership and disappears. Unfocus Home and the fleet freezes;
turn Motion Off and every ship returns to its slot. See
[Roaming fleet](../system/center-map-ui.md#roaming-fleet).
