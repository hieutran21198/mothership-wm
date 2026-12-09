# Assign a window from Home

Supports [Use Home to dock unassigned windows](../goals/use-home-fleet.md#use-home-to-dock-unassigned-windows).
[Home and Inbox](../artifacts/domain.md#home-and-inbox) owns the membership
rules. The [Home fleet UI](../system/center-map-ui.md#home-window-markers)
owns marker appearance and placement.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Map | WM → desktopd → Panel | A live mapped window without a named Node appears as an independent marker in the Home frame. The WM keeps the window alive and off named projections. |
| Preview | Panel → WM | Hover or select a marker to show the existing application buffer. A short click on an unassigned marker selects it for docking. |
| Dock | Panel → desktopd → WM | Drag to a named ship or select that ship after selecting the marker. The service validates the exact live window and destination. On acknowledgement, the icon flies into the ship and disappears. With motion off, remove it immediately. Leave Home selected. |
| Open | Panel → desktopd → WM | Connect to the named Node and open its window. Restore a minimized window through the Node’s Preview Tray or [window search](search-windows.md#connect-to-a-window). |
| Return | WM → Panel → desktopd → WM | Press **Meta + 1** or bare **Meta** to select Home and keep the windows in their Nodes. Minimizing a docked window also returns to Home and keeps its assignment and geometry. |

### F-HOME-1

With Home selected, launch two native windows, including two from the same
app. Both get distinct markers in open space with the app's installed icon.
Move the pointer to one or click it. See that window's preview and check
that it receives no keyboard focus. Resize the output and check the markers
stay inside the frame. There is no Default Node workspace or shortcut.

### F-HOME-2

Drag a marker to Dev. The line follows the pointer and ends at Dev's
highlight ring when the pointer reaches the ship or its label. Eligible
ships light up and their positions hold with the
[window grab feedback](../system/center-map-ui.md#window-grab-feedback).
Release.
The line clears. After acknowledgement, one icon flies to Dev, shrinks
and disappears. Repeat by clicking a marker and then a ship. The same
window enters the destination Node while Home stays open. An empty-space
drop, Escape, focus loss while
aiming, or a rejected assignment leaves the marker unassigned. A new
unassigned window never interrupts a selected named Node.

### F-HOME-3

Enter Dev and type in the assigned window. Minimize it and check Home returns
with Dev still owning the window. Reopen it in Dev and verify its contents
and keyboard input. A whole-group minimize follows the existing Node group
behavior.

Press **Meta + 1** with the window focused. Home opens and Dev still owns
the window. Press it again on Home and verify there is no view change or
missing-slot notice. Repeat with function keys selected for numbered shortcuts.

### F-HOME-4

Start dragging an unassigned window marker. Once it crosses the existing
drag threshold, the Panel shows the [Void target](../system/center-map-ui.md#void-drop-target).
A click on the marker still selects it for docking.

Release inside the aperture. The Panel clears the drag and asks the WM
to close the exact live unassigned window. The WM uses the application's
normal close request. Keep the marker until the window unmaps. If the
app needs input to close, the window stays available to dock and open.
Home stays selected.

Check with two windows from one app. Aim at the Void, move away, then
return and release inside it. Only the grabbed window receives a close
request. Repeat with a window that keeps itself open on close. Its marker
remains. Check that Escape, focus loss, a drop outside the aperture and
a stale window ID never close a window. Dock another marker at a named
ship. Compare the full Home view and aperture detail at 100% and 150%,
with Motion Off and on.
