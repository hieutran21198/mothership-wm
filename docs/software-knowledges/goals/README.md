# Goals

A Goal states an outcome, not a sequence of steps or a delivery task. Update
the existing Goal if the criteria change; link it from its supporting Flows.
Each criterion names the Flow scenario that demonstrates it.

Status words: **done** (complete or owner-accepted natively), **built**
(implemented, awaiting native acceptance), **approved** (design approved, not
built), **proposed**, **draft** and **parked**. Each Goal owns its full status
and links its design preview; Goals without a word are tracked in their Flow.

## Session and platform

- [Open a nested Wayland compositor](boot-nested-wayland-compositor.md): done for one client on COSMIC.
- [Focus one of two nested windows](focus-nested-windows.md): done on COSMIC.
- [Launch Mothership Shell in COSMIC](launch-native-shell.md): issue #7.
- [Use a native Mothership developer session](use-native-dev-session.md).
- [Stream Domain state to local clients](stream-desktopd-state.md): draft.
- [Replace the Panel in a running session](replace-panel-live.md): built.
- [Work alongside external agents on one desktop](work-with-agents.md): built for owner review; richer visuals proposed.

## Home and the fleet

- [See and use the fleet on Home](show-center-map.md).
- [Use Home to dock unassigned windows](use-home-inbox.md).
- [Connect to Nodes from Home and choose a layout](view-node-layouts.md): issue #9.
- [Switch the main view between Domains](focus-domain.md): approved, issue #3.
- [Read each Node's state on Home](show-ship-status.md): done; Music built.
- [Find and reopen pinned windows on Home](pin-comms-window.md).
- [Open boards from the Home readouts](open-readout-boards.md): built.

## Nodes

- [Relaunch a Node's apps from its loadout](launch-node-loadouts.md): done.
- [Bring the fleet back at login](muster-fleet-at-login.md): built; reverses the loadout's no-restore decision.
- [Work in a Node without interruptions](run-silent.md): done.
- [Run each Node in its own reactor](run-nodes-in-reactors.md): built.
- [See where the day went](review-mission-log.md): done.
- [Carry a Node's working context](carry-node-work-context.md): proposed.

## Windows

- [Organize open windows from Slash](use-command-center.md): issue #6.
- [Find any open window by name](find-any-window.md): done.
- [Move a window to another Node in one gesture](move-windows-between-nodes.md): done.
- [Notice which window in a Node needs attention](notice-window-attention.md): built.
- [Keep a picture-in-picture player visible](use-picture-in-picture.md).
- [Work across several displays as bridge stations](use-bridge-stations.md): proposed.
- [Drop dragged data into any window](drop-into-any-window.md): parked.

## Apps, input and appearance

- [Open a terminal or file manager from Command Center](open-native-apps.md): issue #8.
- [Open and save files from an app](open-app-file-dialogs.md): approved.
- [Capture a screenshot](capture-screenshots.md).
- [Share a display or a window from an app](transmit-screen.md): built.
- [Type with Fcitx 5 in Wayland apps](use-fcitx-input-method.md): built.
- [See and switch the input method from the Panel](switch-input-method.md): built.
- [Use a Mothership theme in GTK applications](use-gtk-application-theme.md).
- [Choose a wallpaper or run a folder slideshow](choose-wallpaper-and-slideshow.md): proposed.

## Panel and system controls

- [Identify and revisit notifications](show-notifications.md).
- [See when an app captures the microphone, camera or screen](show-privacy-lamp.md): built.
- [Control sound and Bluetooth devices from the shell](control-devices.md): built.
- [Join Wi-Fi networks from the shell](control-wifi.md): built.
- [Control media playback from the Panel](control-media-playback.md).
- [Read and control power from the Systems board](control-power.md): built.

## Template

```markdown
# <outcome>
<actor> needs <outcome> because <need or constraint>.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| <criterion label> | <result the actor can verify> | <Flow scenario link> |
```

Use labels that allow a reviewer to trace the criterion to its scenario.
