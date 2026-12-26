# Use the fleet from Home

The desktop user needs Home to show every Node and unassigned window, tell
each Node's state at a glance, and connect to the right Node and layout in one
step.

## Success criteria

| ID | Criterion | Proven by |
| --- | --- | --- |
| G-HOME-MAP-1 | Starting the session, returning with Meta, or disconnecting shows the fleet on Home. | [F-MAP-1](../flows/show-center-map.md#f-map-1) |
| G-HOME-MAP-2 | Ships, their names, routes and click targets fit the current Home frame after a resize. The grid-free frame shows the chosen background. | [F-MAP-2](../flows/show-center-map.md#f-map-2) |
| G-HOME-MAP-3 | Home controls and overlay text input work while the fleet is present. Dragging or scrolling the background never moves a ship. | [F-MAP-4](../flows/show-center-map.md#f-map-4) |
| G-HOME-MAP-4 | The user can adjust fleet size, ship mode, render FPS, background, frame spacing and motion and keep their preferences across sessions. | [F-MAP-3](../flows/show-center-map.md#f-map-3) |
| G-HOME-MAP-5 | Selecting a ship shows its real details. Connecting enters its workspace after WM acknowledgement. Unnumbered ships are selectable too. | [F-MAP-5](../flows/show-center-map.md#f-map-5) |
| G-HOME-MAP-6 | A user can see pinned windows by their current ships and open a specific window from its preview. | [F-PIN-1](../flows/pin-comms-window.md#f-pin-1), [F-PIN-2](../flows/pin-comms-window.md#f-pin-2) |
| G-HOME-MAP-7 | In Freely mode with motion on, the fleet cruises and Nodes jump in and out. The user can dock the fleet in place and resume cruising from those positions. | [F-MAP-6](../flows/show-center-map.md#f-map-6) |
| G-HOME-MAP-8 | The user can turn back an empty named Node from its Detail after confirming the removal. | [F-MAP-7](../flows/show-center-map.md#f-map-7) |
| G-HOME-MAP-9 | The user can open the System Tray from a chosen corner of the Home frame and keep that choice across sessions. | [F-TRAY-2](../flows/use-system-tray.md#f-tray-2) |
| G-HOME-INBOX-1 | Every mapped, unassigned window has its own compact marker in the Home frame. The marker previews the window without giving it focus. | [F-HOME-1](../flows/use-home-inbox.md#f-home-1) |
| G-HOME-INBOX-2 | A drag or click-to-assign gesture docks the exact window at a named Node. The marker flies to the ship and disappears after acknowledgement when motion is enabled. | [F-HOME-2](../flows/use-home-inbox.md#f-home-2) |
| G-HOME-INBOX-3 | Open an assigned window in its Node, minimize it back to Home, and reopen the same live window in the Node. | [F-HOME-3](../flows/use-home-inbox.md#f-home-3) |
| G-HOME-INBOX-4 | Drop a grabbed window marker into the Void to request a normal close for that window from Home. | [F-HOME-4](../flows/use-home-inbox.md#f-home-4) |
| G-HOME-VIEW-1 | Home shows the actual Nodes inside its frame. Enter or leave a Node without changing any membership. | [F-VIEW-1](../flows/view-node-layouts.md#f-view-1) |
| G-HOME-VIEW-2 | Flow defaults to one oriented strip with native window frames. Scroll and local focus changes do not resize standalone apps. A standalone window may float, maximize/restore, or close. A maximized standalone window can be refocused from a preview in its visible Flow slot. Explicit legacy layout modes remain compatible. | [F-VIEW-2](../flows/view-node-layouts.md#f-view-2) |
| G-HOME-VIEW-3 | Layout is remembered per Node for this session. Home and an empty Node deliver no input to hidden apps. | [F-VIEW-3](../flows/view-node-layouts.md#f-view-3) |
| G-HOME-VIEW-4 | A named Node or Default Node can switch between Flow and Stage while keeping its windows and groups. Stage presents a single window or group. In either layout, a tiled member can maximize inside its group and restore the saved split. Presenting windows stay available in the preview tray and Alt+Tab. | [F-VIEW-4](../flows/view-node-layouts.md#f-view-4), [F-VIEW-5](../flows/view-node-layouts.md#f-view-5) |
| G-HOME-VIEW-6 | A keyboard shortcut swaps adjacent standalone Flow windows or neighboring windows within one group on the desktop and in the preview tray. Each window keeps its group membership. Focus follows the window, and the Node keeps the new order for the session. | [F-VIEW-6](../flows/view-node-layouts.md#f-view-6) |
| G-HOME-VIEW-7 | Switch directly to a recent Node with Meta + Tab. Browse other Nodes without leaving the current view, then commit or cancel from the keyboard. | [F-VIEW-7](../flows/view-node-layouts.md#f-view-7) |
| G-HOME-VIEW-8 | Resize a standalone window or adjust a group split in Flow or Stage. See the proposed size while dragging and update the affected apps when the drag commits. | [F-VIEW-8](../flows/view-node-layouts.md#f-view-8) |
| G-HOME-VIEW-9 | See a window unfold when it opens in Flow or Stage and fold away when it closes. Motion Off applies the final view immediately. | [F-VIEW-9](../flows/view-node-layouts.md#f-view-9) |
| G-HOME-DOMAIN-1 | Two Domains hold explicitly assigned live windows; same-app windows can belong to different Domains. | [F-WM-DOMAIN-1](../flows/focus-domain.md#f-wm-domain-1) |
| G-HOME-DOMAIN-2 | Switching shows the destination's existing windows without restarting them. WM restores the most recently focused eligible window there. | [F-WM-DOMAIN-2](../flows/focus-domain.md#f-wm-domain-2) |
| G-HOME-DOMAIN-3 | Hidden windows receive no new input. An empty Domain can be shown and has no keyboard target. | [F-WM-DOMAIN-3](../flows/focus-domain.md#f-wm-domain-3) |
| G-HOME-DOMAIN-4 | A destroyed window loses its membership and focus history. A reopened window does not inherit either. | [F-WM-DOMAIN-4](../flows/focus-domain.md#f-wm-domain-4) |
| G-HOME-SHIP-1 | **Comms.** A Node with an identifiable playing stream that is not music shows comms arcs on its ship on Home. A muted Node shows them struck through. | [F-SHIP-1](../flows/show-ship-status.md#f-ship-1) |
| G-HOME-SHIP-2 | **Cloak.** A Node with Silent running shows a cloaked ship whose label keeps full contrast. | [F-SHIP-2](../flows/show-ship-status.md#f-ship-2) |
| G-HOME-SHIP-3 | **Detail.** Node Detail lists the loadout size and today's time when they exist. | [F-SHIP-3](../flows/show-ship-status.md#f-ship-3) |
| G-HOME-SHIP-5 | **Music.** A Node playing music shows a music zone around its ship instead of comms arcs: waves fade out from the hull on the beat inside a fixed zone, with a spectrum halo around the hull. Its name, neighbours and clicks are unaffected. Muted shows a struck, still zone; paused shows nothing. | [F-SHIP-4](../flows/show-ship-status.md#f-ship-4) |
| G-HOME-SHIP-4 | **Calm.** Status costs nothing away from Home, honours Motion Off and never moves the ships or changes selection. | [F-SHIP-1](../flows/show-ship-status.md#f-ship-1) |
| G-HOME-PIN-1 | **Pin.** **Meta + P** toggles the focused window's pin independently. Live thumbnails appear beside the current ships of pinned windows on Home only. | [F-PIN-1](../flows/pin-comms-window.md#f-pin-1) |
| G-HOME-PIN-2 | **Return.** Clicking a tile switches to the window's current Node and focuses that exact window. | [F-PIN-2](../flows/pin-comms-window.md#f-pin-2) |
| G-HOME-PIN-3 | **Fit.** Each ship's previews fit inside the frame at normal and compact sizes. The overflow count reflects additional pins in that ship. | [F-PIN-3](../flows/pin-comms-window.md#f-pin-3) |
| G-HOME-PIN-4 | **Release.** Unpinning or closing a window removes its pin. Ending the session clears all pins. Toggling a pin leaves the window in its Node at its current size. | [F-PIN-1](../flows/pin-comms-window.md#f-pin-1), [F-PIN-4](../flows/pin-comms-window.md#f-pin-4) |
| G-HOME-READOUT-1 | **Network.** Activating NET on Home opens the Systems board on Network, the same board as `systems network`. | [F-READOUT-1](../flows/open-readout-boards.md#f-readout-1) |
| G-HOME-READOUT-2 | **Calendar.** Activating the time or date opens a read-only month calendar on the current month with today marked. A / D step months. | [F-READOUT-2](../flows/open-readout-boards.md#f-readout-2) |
| G-HOME-READOUT-3 | **History.** Activating CPU or RAM opens a still history of the last 60 seconds of whole-host CPU and RAM, with now, peak and average written out. Nothing depends on hover. | [F-READOUT-3](../flows/open-readout-boards.md#f-readout-3) |
| G-HOME-READOUT-4 | **Reachable.** Each opener works with the pointer and the keyboard, and has an accessible name and its current reading. The readouts look unchanged at rest. | [F-READOUT-4](../flows/open-readout-boards.md#f-readout-4) |
| G-HOME-READOUT-5 | **Home only.** In a Node the readouts stay paint-only and no readout board or Load bay opens; entering a Node closes one that is open. | [F-READOUT-5](../flows/open-readout-boards.md#f-readout-5), [F-PROC-6](../flows/watch-machine-load.md#f-proc-6) |
| G-HOME-LOAD-1 | **Who.** The Load bay lists what uses CPU and memory now, grouped by app with each app's Node or Inbox, and Mothership and system processes apart. | [F-PROC-1](../flows/watch-machine-load.md#f-proc-1) |
| G-HOME-LOAD-2 | **Sort.** The user sorts by CPU or RAM and switches between apps and single processes from the pointer or the keyboard; selection stays on the same row. | [F-PROC-2](../flows/watch-machine-load.md#f-proc-2) |
| G-HOME-LOAD-3 | **Live and calm.** Values update every second without rows swapping on noise, honour Motion Off, and process data is read only while the bay is open. | [F-PROC-3](../flows/watch-machine-load.md#f-proc-3) |
| G-HOME-LOAD-4 | **Terminal.** One key opens a terminal process monitor from the bay. | [F-PROC-4](../flows/watch-machine-load.md#f-proc-4) |
| G-HOME-LOAD-5 | **Beside the fleet.** The load view opens in a bay inside Home's frame; the fleet stays usable beside it, and an app row can point at its ship. | [F-PROC-5](../flows/watch-machine-load.md#f-proc-5) |
| G-HOME-LOAD-6 | **Always shown.** The user can keep the Load bay open in Home from Home Panel Settings without it taking the keyboard. | [F-PROC-7](../flows/watch-machine-load.md#f-proc-7) |
| G-HOME-LOAD-7 | **Quiet and fitted.** Rows under both usage thresholds are hidden with a count and a way to show them, and the bay is only as large as the shown rows need, within a cap. | [F-PROC-8](../flows/watch-machine-load.md#f-proc-8) |

## Flows

- [Use the fleet on Home](../flows/show-center-map.md).
- [Pin windows to the Home fleet](../flows/pin-comms-window.md).
- [Use the system tray](../flows/use-system-tray.md).
- [Assign a window from Home](../flows/use-home-inbox.md).
- [Navigate Home and lay out a Node](../flows/view-node-layouts.md).
- [Focus a Domain](../flows/focus-domain.md).
- [Show ship status on Home](../flows/show-ship-status.md).
- [Open boards from the Home readouts](../flows/open-readout-boards.md).
- [Watch what loads the machine from the Load bay](../flows/watch-machine-load.md).

## See and use the fleet on Home

A user returning Home can see Mothership and the named Nodes and connect to
one from the same screen that provides the Home dock.

## Use Home to dock unassigned windows

A Mothership user can find a new window in open space on Home, choose where
to work with it, and return to the map without closing it or losing its Node.

## Connect to Nodes from Home and choose a layout

Tracking: [GitHub issue #9](https://github.com/hieutran21198/mothership-wm/issues/9).

The WM keeps the chosen layout for the live session.

## Switch the main view between Domains

Tracking: [GitHub issue
#3](https://github.com/hieutran21198/mothership-wm/issues/3).

A developer can switch between groups of applications in one nested COSMIC
session, then return to the same live windows. Focus selects the Domain's view,
not an app, and does not grant another process input control.

Builds on [two-window focus](run-mothership-session.md#focus-one-of-two-nested-windows). No Panel, app-level
focus, agent, Shield, sandbox, task Flow, tunnel, pan/zoom or general layout.

## Read each Node's state on Home

The desktop user needs to see at a glance which Nodes are making sound or
running silent, without connecting to each one. The unread badge and arrival
pulse from [Identify and revisit notifications](control-system-from-panel.md#identify-and-revisit-notifications)
already cover new notices.

## Find and reopen pinned windows on Home

A user returning to Home can find the windows they chose to pin and open a
specific window from its ship.

## Open boards from the Home readouts

The desktop user needs to go from a Home telemetry reading to its detail in
one action: the network to Wi-Fi, the time to a calendar, the load to its
recent history. Today the readouts are paint-only and do not take input or
focus, so the user has to know `D`, the Network module or Slash instead.

Not in this slice: calendar events or agenda, other time zones, per-process
load, history longer than 60 s, a Health lamp action, hover tooltips and new
single-key Home shortcuts.

## See what loads the machine

**Approved** 2026-12-09; implemented, awaiting native acceptance. Design: [Load bay processes
preview](../system/load-board-processes-preview.html).

The desktop user needs to see which app is loading the machine when the CPU
or RAM readout climbs, and to reach a full process monitor in one step,
because the 60 s history shows that load rose but not who caused it. It
replaces the floating Load board of the readout slice with a bay inside
Home's frame, so the fleet stays in view, and keeps the Home-only scope: the
machine is Mothership's, not a Node's.
