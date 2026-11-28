# Find and reopen pinned windows on Home

A user returning to Home can find the windows they chose to pin and open a
specific window from its ship.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-PIN-1 Pin | **Meta + P** toggles the focused window's pin independently. Live thumbnails appear beside the current ships of pinned windows on Home only. | [F-PIN-1](../flows/pin-comms-window.md#f-pin-1) |
| G-PIN-2 Return | Clicking a tile switches to the window's current Node and focuses that exact window. | [F-PIN-2](../flows/pin-comms-window.md#f-pin-2) |
| G-PIN-3 Fit | Each ship's previews fit inside the frame at normal and compact sizes. The overflow count reflects additional pins in that ship. | [F-PIN-3](../flows/pin-comms-window.md#f-pin-3) |
| G-PIN-4 Release | Unpinning or closing a window removes its pin. Ending the session clears all pins. Toggling a pin leaves the window in its Node at its current size. | [F-PIN-1](../flows/pin-comms-window.md#f-pin-1), [F-PIN-4](../flows/pin-comms-window.md#f-pin-4) |
