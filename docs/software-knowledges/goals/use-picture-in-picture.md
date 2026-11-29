# Keep a picture-in-picture player visible while changing views

A user can keep one live app-owned picture-in-picture player in sight while working across Nodes and using Home.

| Criterion | Observable result | Flow scenario |
| --- | --- | --- |
| G-PIP-1 Playback | Opening PiP shows the live player above Flow or Stage. Its controls respond without taking keyboard focus from the working app. | [F-PIP-1](../flows/use-picture-in-picture.md#f-pip-1) |
| G-PIP-2 Home | The same player remains interactive inside the lower-right corner of the Home map. Leaving Home restores its Node corner and size. | [F-PIP-2](../flows/use-picture-in-picture.md#f-pip-2) |
| G-PIP-3 Placement | Dragging the frame in a Node snaps it to a corner. Resizing preserves the player's aspect ratio. Motion Off uses the final placement immediately. | [F-PIP-3](../flows/use-picture-in-picture.md#f-pip-3) |
| G-PIP-4 Dismissal | Close removes the player and its input target. Return to source opens the originating app. | [F-PIP-4](../flows/use-picture-in-picture.md#f-pip-4) |
