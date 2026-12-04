# Organize open windows from Slash

Tracking: [GitHub issue #6](https://github.com/hieutran21198/mothership-wm/issues/6).

A person can create Nodes, move individual live windows and switch views
from Slash and the shell's own controls without using a terminal. The
[interaction model](../system/interaction-model.md) owns the keys and words.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-COMMAND-1 | Create a named empty Node without selecting it. Attach an exact window from Home or another Node. | [F-COMMAND-1](../flows/use-command-center.md#f-command-1) |
| G-COMMAND-2 | Moving the focused window out of the selected Node keeps that Node open and sends the next key to a remaining visible window, or clears focus if none remains. | [F-COMMAND-2](../flows/use-command-center.md#f-command-2) |
| G-COMMAND-3 | Connect and Home explicitly switch views and leave existing clients and their contents intact. | [F-COMMAND-3](../flows/use-command-center.md#f-command-3) |
| G-COMMAND-4 | Remove an unused user-created Node, or move its windows to Default Node before removing it. Do not disrupt an attached agent manager. | [F-COMMAND-4](../flows/use-command-center.md#f-command-4), [F-COMMAND-5](../flows/use-command-center.md#f-command-5), [F-COMMAND-6](../flows/use-command-center.md#f-command-6) |
| G-COMMAND-5 | Rename a user-created Node from Home and keep its live windows, shortcut, layout and loadout. The new name survives a restart. | [F-COMMAND-7](../flows/use-command-center.md#f-command-7) |
| G-COMMAND-6 | Discover and run the commands available in the current view. Choose an exact window when multiple windows share a title. | [F-COMMAND-8](../flows/use-command-center.md#f-command-8), [F-COMMAND-9](../flows/use-command-center.md#f-command-9) |

A Node is presented as a named [Domain](../artifacts/domain.md). No map,
preview, animation, new layout, launcher, agent or persistence.
