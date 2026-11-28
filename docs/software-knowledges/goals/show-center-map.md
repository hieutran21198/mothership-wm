# See and use the fleet on Home

A user returning Home can see Mothership and the named Nodes and connect to
one from the same screen that provides the Home dock.

| Criterion | Observable outcome | Flow |
| --- | --- | --- |
| G-MAP-1 | Starting the session, returning with Meta, or disconnecting shows the fleet on Home. | [F-MAP-1](../flows/show-center-map.md#f-map-1) |
| G-MAP-2 | Ships, their names, routes and click targets fit the current Home frame after a resize. The wallpaper shows through the grid-free frame. | [F-MAP-2](../flows/show-center-map.md#f-map-2) |
| G-MAP-3 | Home controls and overlay text input work while the fleet is present. Dragging or scrolling the background never moves a ship. | [F-MAP-4](../flows/show-center-map.md#f-map-4) |
| G-MAP-4 | The user can adjust the frame, glass, labels and motion and keep their preferences across sessions. | [F-MAP-3](../flows/show-center-map.md#f-map-3) |
| G-MAP-5 | Selecting a ship shows its real details. Connecting enters its workspace after WM acknowledgement. Unnumbered ships are selectable too. | [F-MAP-5](../flows/show-center-map.md#f-map-5) |
| G-MAP-6 | A user can see pinned windows by their current ships and open a specific window from its preview. | [F-PIN-1](../flows/pin-comms-window.md#f-pin-1), [F-PIN-2](../flows/pin-comms-window.md#f-pin-2) |
| G-MAP-7 | With motion on, the fleet roams the frame on its own; a new Node launches from Mothership and a deleted Node flies back into it. Selection, focus loss and Motion Off hold ships still. | [F-MAP-6](../flows/show-center-map.md#f-map-6) |
