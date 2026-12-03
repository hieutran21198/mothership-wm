# Goals

A Goal states an outcome, not a sequence of steps or a delivery task. Update
the existing Goal if the criteria change; link it from its supporting Flows.
Each criterion names the Flow scenario that demonstrates it.

- [Open a nested Wayland compositor](boot-nested-wayland-compositor.md): complete
  for one client on COSMIC.
- [Focus one of two nested windows](focus-nested-windows.md): complete for two nested windows on COSMIC.
- [Type with Fcitx 5 in Wayland apps](use-fcitx-input-method.md).

- [Switch the main view between Domains](focus-domain.md): design accepted for review.

- [Stream Domain state to local clients](stream-desktopd-state.md): draft.
- [Use Home to find unassigned windows](use-home-inbox.md).

- [Organize open windows from Command Center](use-command-center.md).

- [Launch Mothership Shell in COSMIC](launch-native-shell.md).
- [Open a terminal or file manager from Command Center](open-native-apps.md).
- [Use the analog theme in GTK applications](use-gtk-application-theme.md).
- [Open and save files from an app](open-app-file-dialogs.md).
- [Enter Nodes from Home and choose a layout](view-node-layouts.md).

- [See and use the fleet on Home](show-center-map.md).

- [Identify and revisit notifications](show-notifications.md).
- [Capture a screenshot](capture-screenshots.md).

Design accepted 2026-11-27; each document states what is implemented:

- [Relaunch a Node's apps from its loadout](launch-node-loadouts.md).
- [Work in a Node without interruptions](run-silent.md).
- [Find and reopen pinned windows on Home](pin-comms-window.md).
- [Move a window to another Node in one gesture](move-windows-between-nodes.md).
- [Find any open window by name](find-any-window.md).
- [See where the day went](review-mission-log.md).
- [Read each Node's state on Home](show-ship-status.md).

Design approved 2026-11-27, awaiting native acceptance:

- [Control sound and Bluetooth devices from the shell](control-devices.md).

Design approved 2026-11-28, implemented, awaiting native acceptance:

- [Join Wi-Fi networks from the shell](control-wifi.md).

- [Keep a picture-in-picture player visible](use-picture-in-picture.md).

- [Control media playback from the Panel](control-media-playback.md).

Design approved 2026-11-30, not implemented. See the
[Panel additions preview](../system/panel-additions-preview.html):

- [See when an app captures the microphone, camera or screen](show-privacy-lamp.md).
- [Notice which window in a Node needs attention](notice-window-attention.md).
- [See and switch the input method from the Panel](switch-input-method.md).
- [Open boards from the Home readouts](open-readout-boards.md).
- [Replace the Panel in a running session](replace-panel-live.md).

Implemented 2026-11-30 for owner review; new visuals only proposed in the
[Agent presence preview](../system/agent-presence-preview.html):

- [Work alongside external agents on one desktop](work-with-agents.md).

Parked 2026-11-30: [Drop dragged data into any window](drop-into-any-window.md).

Design approved 2026-12-02, not implemented. See the
[Node ship systems preview](../system/node-ship-systems-preview.html):

- [Run each Node in its own reactor](run-nodes-in-reactors.md): per-Node CPU/RAM and Cryosleep; reactor placement, readings and Cryosleep implemented 2026-12-02, awaiting native acceptance.

Proposed 2026-12-02, not approved:

- [Carry a Node's working context](carry-node-work-context.md): cargo manifest.

Design approved and implemented 2026-12-02, awaiting native acceptance: [Read and control power from the Systems board](control-power.md); [Share a display or a window from an app](transmit-screen.md); [Bring the fleet back at login](muster-fleet-at-login.md) (reverses the loadout's no-restore decision).

Proposed 2026-12-02 for a primary desktop, not approved. See the
[Main desktop gaps preview](../system/main-desktop-gaps-preview.html):

- [Work across several displays as bridge stations](use-bridge-stations.md).

## Template

```markdown
# <outcome>
<actor> needs <outcome> because <need or constraint>.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| <criterion label> | <result the actor can verify> | <Flow scenario link> |
```

Use labels that allow a reviewer to trace the criterion to its scenario.
