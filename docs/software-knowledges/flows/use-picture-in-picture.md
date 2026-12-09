# Use picture-in-picture across Nodes and Home

Supports [Keep a picture-in-picture player visible](../goals/manage-windows.md#keep-a-picture-in-picture-player-visible-while-changing-views).
The owner approved the [motion preview](../system/pip-preview.html) on 2026-11-29.

The app starts PiP through the experimental Wayland role. The WM owns the live
surface, its placement and pointer routing. The Panel uses the Home footprint
when fitting the fleet. The WM uses a live origin surface for opening motion and Return to source
when the [origin rule](../../architecture/center-map-rendering.md) resolves a window.

### F-PIP-1

Start PiP from a video in Firefox. The first player opens above the workspace
in the lower-right corner with a thin Open Corners frame. Its content gets
direct pointer input. Click the player controls, then type into the previously
focused app. Switch between Flow and Stage with the player visible. Its
position, focus policy, and playback hold. A second player request while one
is active is declined.

### F-PIP-2

While playing, go Home and confirm the same player moves into the lower-right
corner of the map, above the rail and clear of fleet contacts. The move takes
220 ms. When the target size changes, the WM requests the new size once at
the start of the move. Use its controls while Home is active. With Home overlays open, their
input and content have priority. Connect to a Node and confirm the earlier
position and size return without reopening the player.

### F-PIP-3

Drag the title or resize grip in a Node, then switch views. Compare the final
corner and dimensions on return from Home. Repeat at 100% and 150% scale, on
a compact output and with Motion Off. The Home position is fixed. Changing
the Home rectangle does not replace the Node placement.

### F-PIP-4

Close PiP from its frame or app controls. The pointer target clears
immediately. The frame dismisses over 130 ms with motion enabled.
Open it again and select Return to source. If its origin remains available,
the WM focuses its window or asks desktopd to activate its Node and window.
The app handles the PiP close request. If the app unmaps or exits, the WM
clears the player and releases any active drag.

## Verification

Candidate `build-JeyRjopL` passed the project checks and headless startup.
Isolated nested sessions showed Firefox 157 using the native PiP role at
100% and 150%, with video frames continuing through Home and Node changes.
Firefox's Pause, Play and Return to source worked on Home at 100%.
A Wayland test client also checked pointer and keyboard routing, corner
snap, resize, Home-to-Node size restoration, Close and second-player
refusal at both scales. Physical DRM and TTY acceptance remain open.
