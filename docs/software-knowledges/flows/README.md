# Flows

A Flow owns sequence, handoffs and failure behavior. Add or update it when those
promises change. Name who executes each step and where work commits locally;
a cross-part call does not imply a shared transaction. Link the receiving
Artifact for its operation, payload and errors rather than duplicating them.
Each Flow states its own implementation status.

| Goal | Flows |
| --- | --- |
| [Run a Mothership session](../goals/run-mothership-session.md) | [Boot the WM inside a Wayland session](boot-nested-wayland-compositor.md), [Route input between two nested windows](focus-nested-windows.md), [Launch and close a nested Shell](launch-native-shell.md), [Use Mothership Dev](use-native-dev-session.md), [Subscribe to desktopd state](stream-desktopd-state.md) (draft), [Replace the Panel live](replace-panel-live.md), [Work with agents](work-with-agents.md) |
| [Use the fleet from Home](../goals/use-home-fleet.md) | [Use the fleet on Home](show-center-map.md), [Pin windows to the Home fleet](pin-comms-window.md), [Use the system tray](use-system-tray.md), [Assign a window from Home](use-home-inbox.md), [Navigate Home and lay out a Node](view-node-layouts.md), [Focus a Domain](focus-domain.md), [Show ship status on Home](show-ship-status.md), [Open boards from the Home readouts](open-readout-boards.md), [Watch what loads the machine](watch-machine-load.md) |
| [Work in Nodes](../goals/work-in-nodes.md) | [Save and launch a Node loadout](launch-node-loadout.md), [Muster the fleet at login](muster-fleet-at-login.md), [Run silent in a Node](run-silent.md), [Run a Node reactor and Cryosleep](run-node-reactor-and-cryosleep.md), [Record and review the Mission Log](review-mission-log.md), [Use a Node's cargo manifest](use-node-cargo-manifest.md) (proposed), [Time a silent run in a Node](time-silent-running.md) (parked) |
| [Manage windows across Nodes](../goals/manage-windows.md) | [Create a Node, move a window and Connect](use-command-center.md), [Search windows and connect to one](search-windows.md), [Tractor-beam a window to another Node](tractor-beam-window.md), [Mark windows that need attention in the preview lane](mark-window-attention.md), [Use picture-in-picture across Nodes and Home](use-picture-in-picture.md), [Use bridge stations](use-bridge-stations.md) (proposed), [Drop onto a window through its preview card](drop-onto-preview-card.md) (parked), [Act on a window from its preview card](use-preview-card-actions.md), [Float windows by rule](float-windows-by-rule.md), [Group an app's windows as tabs](group-app-windows-as-tabs.md) |
| [Use apps, input and appearance](../goals/use-apps-and-input.md) | [Open native apps inside the nested session](open-native-apps.md), [Open an app file chooser](open-app-file-dialog.md), [Select and export a screenshot](capture-screenshot.md), [Transmit a display or a window](transmit-screen.md), [Compose text with Fcitx 5](use-fcitx-input-method.md), [Switch the input method from the Panel](switch-input-method-from-panel.md), [Use the analog theme in a GTK application](use-gtk-application-theme.md), [Show what a window needs on its frame](show-window-status.md), [Choose a wallpaper or run a folder slideshow](choose-wallpaper-and-slideshow.md) |
| [Control the system from the Panel](../goals/control-system-from-panel.md) | [Read notifications by Node and application](show-notifications.md), [Show the privacy lamp](show-privacy-lamp.md), [Control devices from the Systems board](control-devices.md), [Join Wi-Fi from the Systems board and the Home map](control-wifi.md), [Use Now Playing in the Panel](control-media-playback.md), [Control power from the Systems board](control-power.md) |

## Template

```markdown
# <journey>
Trigger and preconditions: <what starts this flow and when>
Participants and outcome: <actors/parts; observable result>
Local transaction or state change: <owner and boundary, if applicable>
Failure and recovery: <rejection, partial result or retry, if applicable>

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| <step> | <responsible part> | <operation; result; contract link if needed> |

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| <scenario label> | <starting facts> | <trigger> | <observable result> | <criteria/rules> |
```

The scenario is expected behavior, not a claim an acceptance check ran.
