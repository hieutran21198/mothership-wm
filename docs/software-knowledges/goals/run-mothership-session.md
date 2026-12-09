# Run a Mothership session

A developer or the owner needs to start, test and update Mothership, nested or
native, without breaking the desktop they work in. External agents need to
share that desktop while the person stays in charge.

## Success criteria

| ID | Criterion | Proven by |
| --- | --- | --- |
| G-SESSION-BOOT-1 | The WM opens one nested output under COSMIC with its own local Wayland socket, distinct from the parent's socket. | [F-WM-BOOT-1](../flows/boot-nested-wayland-compositor.md#f-wm-boot-1) |
| G-SESSION-BOOT-2 | One real xdg-shell client connects to the nested socket and its content is visibly rendered inside that output. | [F-WM-BOOT-1](../flows/boot-nested-wayland-compositor.md#f-wm-boot-1) |
| G-SESSION-BOOT-3 | Stopping the WM releases its socket and output, while the same parent session keeps running. | [F-WM-BOOT-2](../flows/boot-nested-wayland-compositor.md#f-wm-boot-2) |
| G-SESSION-BOOT-4 | A missing parent, incompatible backend, or unusable nested output fails with an actionable reason; the WM does not fall back to a direct desktop or another backend. | [F-WM-BOOT-3](../flows/boot-nested-wayland-compositor.md#f-wm-boot-3) |
| G-SESSION-FOCUS-1 | Two independently visible windows with the same app ID have distinct IDs in the nested session. | [F-WM-FOCUS-1](../flows/focus-nested-windows.md#f-wm-focus-1) |
| G-SESSION-FOCUS-2 | Clicking A and then B changes keyboard focus; each window receives only the test input meant for it. | [F-WM-FOCUS-2](../flows/focus-nested-windows.md#f-wm-focus-2) |
| G-SESSION-FOCUS-3 | When B closes while focused and A is still live, A receives the next keyboard event. | [F-WM-FOCUS-3](../flows/focus-nested-windows.md#f-wm-focus-3) |
| G-SESSION-LAUNCH-1 | One command opens Home with Slash available. | [F-LAUNCH-1](../flows/launch-native-shell.md#f-launch-1) |
| G-SESSION-LAUNCH-2 | Existing create, assign/move, Connect, and Home behavior remains available with real windows. | [F-LAUNCH-2](../flows/launch-native-shell.md#f-launch-2) |
| G-SESSION-LAUNCH-3 | Startup errors identify the failed part; a normal exit or failed start leaves no children or sockets owned by this session. | [F-LAUNCH-3](../flows/launch-native-shell.md#f-launch-3) |
| G-SESSION-DEV-1 | One real monitor and a local keyboard and pointer work without a parent compositor. A terminal and one real native Wayland app open in a Node. Alt+Tab and Win+1–9 reach Mothership. | [Use Mothership Dev](../flows/use-native-dev-session.md) |
| G-SESSION-DEV-2 | The owner can exit to login or TTY. The next boot can still select COSMIC. A failed Mothership boot does not edit the system default. | [Use Mothership Dev](../flows/use-native-dev-session.md) |
| G-SESSION-DEV-3 | Building and testing does not replace a running build. Choosing a candidate changes what the next Mothership login starts. Choosing rollback selects the previous candidate. | [Use Mothership Dev](../flows/use-native-dev-session.md) |
| G-SESSION-STREAM-1 | A client gets one initial snapshot, then ordered updates without missing a change at subscription time. | [F-DESKTOPD-STREAM-1](../flows/stream-desktopd-state.md#f-desktopd-stream-1) |
| G-SESSION-STREAM-2 | Requests return responses correlated by ID. A Domain selection is confirmed only when WM acknowledges it. | [F-DESKTOPD-STREAM-2](../flows/stream-desktopd-state.md#f-desktopd-stream-2) |
| G-SESSION-STREAM-3 | A slow or disconnected client does not block commands or WM lifecycle updates and can recover with a fresh snapshot. | [F-DESKTOPD-STREAM-3](../flows/stream-desktopd-state.md#f-desktopd-stream-3) |
| G-SESSION-SWAP-1 | **Swap without restart.** One task runs a tested candidate's Panel in a running session. The WM and desktopd keep their PIDs. Every window stays open in its Node, with the same geometry. | [F-PANEL-SWAP-1](../flows/replace-panel-live.md#f-panel-swap-1) |
| G-SESSION-SWAP-2 | **Same view.** The new Panel shows the view that was acknowledged before the swap (Home, Default Node, or a named Node and its layout mode), with its pins and picture-in-picture. Privileged Panel actions such as screenshot, closing from Home, and Display work in the new Panel and do not work in the old one. | [F-PANEL-SWAP-2](../flows/replace-panel-live.md#f-panel-swap-2) |
| G-SESSION-SWAP-3 | **Apps survive.** Apps launched from the old Panel continue to run and stay in their Nodes. They stop with the session as before. | [F-PANEL-SWAP-3](../flows/replace-panel-live.md#f-panel-swap-3) |
| G-SESSION-SWAP-4 | **Automatic rollback.** If the candidate Panel does not become ready or exits during the grace period, the previous Panel returns with the same view. The task reports which build is running and why, and exits with an error. | [F-PANEL-SWAP-4](../flows/replace-panel-live.md#f-panel-swap-4) |
| G-SESSION-SWAP-5 | **Bounded loss.** Only the Panel UI state listed in the flow is lost, such as an open Slash or an unsaved Settings draft. Saved settings, notification history, Nodes, loadouts and the Mission Log are kept. | [F-PANEL-SWAP-5](../flows/replace-panel-live.md#f-panel-swap-5) |
| G-SESSION-SWAP-6 | **Safe refusal.** An incomplete candidate, missing or ambiguous session, a swap in progress, or another user is refused without stopping the current Panel. | [F-PANEL-SWAP-6](../flows/replace-panel-live.md#f-panel-swap-6) |
| G-SESSION-AGENT-1 | An agent runtime started inside Mothership connects with a documented local interface and appears as an agent in the Node its window is in, with no manual pairing. | [F-AGENT-1](../flows/work-with-agents.md#f-agent-1) |
| G-SESSION-AGENT-2 | The agent reads Nodes, windows, the person's view, commands, agents and requests as structured state that updates by event, and never needs the screen. | [F-AGENT-2](../flows/work-with-agents.md#f-agent-2) |
| G-SESSION-AGENT-3 | The agent prepares its own Node, including launching apps into it, while the person keeps working elsewhere and their view does not change. | [F-AGENT-3](../flows/work-with-agents.md#f-agent-3) |
| G-SESSION-AGENT-4 | Anything that changes the person's view, another Node or the machine happens only after the person approves that exact command. The agent and its tools cannot approve for them. | [F-AGENT-4](../flows/work-with-agents.md#f-agent-4) |
| G-SESSION-AGENT-5 | The person sees an agent arrive, need them, finish, fail and leave on the surfaces they already use, and answers, steers, stops or dismisses it from Slash in any view. | [F-AGENT-5](../flows/work-with-agents.md#f-agent-5) |
| G-SESSION-AGENT-6 | A stalled, flooding or vanished agent, a restarted Panel and a restarted WM leave the desktop usable and the agent's record truthful. | [F-AGENT-6](../flows/work-with-agents.md#f-agent-6) |
| G-SESSION-AGENT-7 | One real runtime completes the whole path. | [F-AGENT-7](../flows/work-with-agents.md#f-agent-7) |
| G-SESSION-AGENT-8 | A person gives Home one goal, follows the participating Nodes and their handoffs on the Map, and accepts or revises the exact result when the goal requires review. | [Home Comms](../flows/work-with-agents.md#home-comms) |
| G-SESSION-AGENT-9 | A person can ask Home what is open, launch installed apps, organize Nodes and windows, and control available media through Comms. Every change shows the exact action for approval. | [Use the desktop from Comms](../flows/work-with-agents.md#use-the-desktop-from-comms) |

## Flows

- [Boot the WM inside a Wayland session](../flows/boot-nested-wayland-compositor.md).
- [Route input between two nested windows](../flows/focus-nested-windows.md).
- [Launch and close a nested Shell](../flows/launch-native-shell.md).
- [Use Mothership Dev](../flows/use-native-dev-session.md).
- [Subscribe to desktopd state](../flows/stream-desktopd-state.md).
- [Replace the Panel live](../flows/replace-panel-live.md).
- [Work with agents](../flows/work-with-agents.md).

## Open a nested Wayland compositor

A developer needs to see a real Wayland client render inside Mothership
without replacing or changing their current desktop session. The WM owns this
slice; it does not require the Panel, desktopd, flow membership, or an agent.

See the [verification results](../flows/boot-nested-wayland-compositor.md#verification)
for runtime evidence and failure paths not exercised. The
[Desktop Session artifact](../artifacts/desktop-session.md) owns lifecycle
invariants. Niri, direct DRM, two-client focus and pan, input routing, and
native GPU measurements are outside this acceptance.

Tracking: [GitHub issue #2](https://github.com/hieutran21198/mothership-wm/issues/2).

## Focus one of two nested windows

A developer needs to operate two disposable Wayland windows inside one nested
COSMIC session, even when they belong to the same app, and continue using the
remaining window when the focused one closes.

Builds on [one-client nested boot](#open-a-nested-wayland-compositor). This
slice does not cover camera pan or zoom, general window layout, Panel,
desktopd, cross-session identity or direct DRM.

Tracking: [GitHub issue #1](https://github.com/hieutran21198/mothership-wm/issues/1).

## Launch Mothership Shell in COSMIC

Tracking: [GitHub issue #7](https://github.com/hieutran21198/mothership-wm/issues/7).

A developer can open a nested Mothership Shell from one local command
without changing the current desktop session.

The shell, WM and desktopd are separate. No map, preview, animation,
layout modes, app launcher, agent, desktop registration or app theme changes.

## Use a native Mothership developer session

The owner can choose **Mothership Dev** at login and test new builds
without rebuilding NixOS on every code change. Keep COSMIC installed and
keep the existing default session. This is not the stable distribution
package or a full desktop replacement.

[Native developer session flow](../flows/use-native-dev-session.md) owns
the setup, acceptance, and update procedure.

## Stream Domain state to local clients

**Draft for owner review.** This part does not require the Panel or a GUI.

A developer can use a local test client to observe Domain state and submit
commands without polling or reading WM internals.

Builds on [switching Domain views](use-home-fleet.md#switch-the-main-view-between-domains). No Panel, toolkit,
public API, persistence or replay log.

## Replace the Panel in a running session

The owner needs to try a newly built Panel in the session they are using,
nested or native, without restarting the WM or desktopd. Logging out or
closing the nested window loses window layout, Node selection and running
apps. A Panel change alone should not cost that.

Out of scope: replacing the WM or desktopd live, choosing the build for the
next login (that is still `task mothership:select`), restarting a Panel that
crashes outside a swap, and any Panel visual change. Headless or nested
evidence does not prove the native criteria; see the
[native dev session verification boundary](../flows/use-native-dev-session.md#verification-boundary).

## Work alongside external agents on one desktop

The richer map and Panel visuals in the [Agent presence
preview](../system/agent-presence-preview.html) are proposals.

A person who runs agent runtimes such as Codex or Claude Code needs them to
work on the same desktop without taking it over: to see where each agent
is and what it is doing, to answer it without hunting for its window, and
to stay in charge of their own view. An agent needs to read the desktop
and act on it through the same commands the person uses. Mothership owns that environment. The runtime owns the agent
session and its model.

Rules and permissions: [Agent](../artifacts/agent.md). In Home Comms, the
operator can talk to a provider-backed personal agent, inspect delegated
work on the fleet, and switch the Home provider without interrupting a
ship. See the [Home Comms flow](../flows/work-with-agents.md#home-comms).
Model hosting, agent memory management, runtime sandboxing, remote and
cross-user access remain outside this scope.
