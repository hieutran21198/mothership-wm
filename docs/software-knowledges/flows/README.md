# Flows

A Flow owns sequence, handoffs and failure behavior. Add or update it when those
promises change. Name who executes each step and where work commits locally;
a cross-part call does not imply a shared transaction. Link the receiving
Artifact for its operation, payload and errors rather than duplicating them.

- [Boot the WM inside a Wayland session](boot-nested-wayland-compositor.md).
- [Route input between two nested windows](focus-nested-windows.md): isolated protocol acceptance.
- [Compose text with Fcitx 5](use-fcitx-input-method.md).

- [Focus a Domain](focus-domain.md): design accepted local command and WM handoff.

- [Subscribe to desktopd state](stream-desktopd-state.md): draft.
- [Open Home and use Inbox](use-home-inbox.md).

- [Create a Node, move a window and Connect](use-command-center.md).

- [Launch and close a nested Shell](launch-native-shell.md).
- [Open native apps inside the nested session](open-native-apps.md).
- [Use a named GTK4 application theme](use-gtk-application-theme.md).
- [Open an app file chooser](open-app-file-dialog.md).
- [Navigate Home and lay out a Node](view-node-layouts.md).

- [Use the fleet on Home](show-center-map.md).
- [Use the System Tray](use-system-tray.md).

- [Read notifications by Node](show-notifications.md).
- [Select and export a screenshot](capture-screenshot.md).

Design accepted 2026-11-27; each document states what is implemented. See the
[Fleet Ops preview](../system/fleet-ops-preview.html):

- [Save and launch a Node loadout](launch-node-loadout.md).
- [Run silent in a Node](run-silent.md).
- [Pin windows to the Home fleet](pin-comms-window.md).
- [Tractor-beam a window to another Node](tractor-beam-window.md).
- [Search windows and connect to one](search-windows.md).
- [Record and review the Mission Log](review-mission-log.md).
- [Show ship status on Home](show-ship-status.md).

Design approved 2026-11-27, awaiting native acceptance:

- [Control devices from the Systems board](control-devices.md).

Design approved 2026-11-28, implemented, awaiting native acceptance:

- [Join Wi-Fi from the Systems board and the Home map](control-wifi.md).

- [Use picture-in-picture across Nodes and Home](use-picture-in-picture.md).

- [Use Now Playing in the Panel](control-media-playback.md).

Design approved 2026-11-30, not implemented. See the
[Panel additions preview](../system/panel-additions-preview.html):

- [Show the privacy lamp](show-privacy-lamp.md).
- [Mark windows that need attention in the preview lane](mark-window-attention.md).
- [Act on a window from its preview card](use-preview-card-actions.md).
- [Switch the input method from the Panel](switch-input-method-from-panel.md).
- [Open boards from the Home readouts](open-readout-boards.md).
- [Replace the Panel live](replace-panel-live.md).

Implemented 2026-11-30 for owner review:

- [Work with agents](work-with-agents.md).

Parked 2026-11-30: [Time a silent run](time-silent-running.md), [Drop onto a preview card](drop-onto-preview-card.md).

Design approved 2026-12-02, not implemented. See the
[Node ship systems preview](../system/node-ship-systems-preview.html):

- [Run a Node reactor and Cryosleep](run-node-reactor-and-cryosleep.md): reactor placement, readings and Cryosleep implemented 2026-12-02, awaiting native acceptance.

Proposed 2026-12-02, not approved:

- [Use a Node's cargo manifest](use-node-cargo-manifest.md).

Design approved and implemented 2026-12-02, awaiting native acceptance: [Control power from the Systems board](control-power.md); [Transmit a display or a window](transmit-screen.md); [Muster the fleet at login](muster-fleet-at-login.md).

Proposed 2026-12-02 for a primary desktop, not approved. See the
[Main desktop gaps preview](../system/main-desktop-gaps-preview.html):

- [Use bridge stations](use-bridge-stations.md).

Proposed 2026-12-09, not approved. See the
[Wallpaper picker preview](../system/wallpaper-picker-preview.html):

- [Choose a wallpaper or run a folder slideshow](choose-wallpaper-and-slideshow.md).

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
