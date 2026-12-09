# Replace the Panel live

**Status:** Design approved by the owner 2026-11-30 ([Panel additions preview](../system/panel-additions-preview.html)); implemented 2026-11-30 with its prerequisite launcher handoff. Launcher tests and headless `task mothership:smoke-swap` pass. A two-build nested run of `task mothership:apply-panel` verified process continuity, window membership, the active Node, the desktopd command relay and rollback. Visual checks and physical TTY acceptance are pending. Supports
[Replace the Panel in a running session](../goals/run-mothership-session.md#replace-the-panel-in-a-running-session).

Trigger and preconditions: the owner runs `task mothership:apply-panel`
after editing Panel source, or `task mothership:swap-panel CANDIDATE=/absolute/candidate`
with a tested build. `apply-panel` builds a swap client from a copy of the
working source and checks the session with `replace-panel --check` before
running the Panel checks and compiling the Panel from the same source. The
check leaves the session alone. `apply-panel` publishes the finished build
under `bin/panel-updates/` and requests the swap. The launcher checks the
contract again before accepting it. The running session must have been
started by a `mothership` launcher that supports replacement.
The candidate's Panel must use the same `mothership_map_pointer_v1` and
desktopd client contract as the running WM and desktopd. This is a
Panel-only change; WM or desktopd changes still need a new session.

Participants and outcome: Task and the candidate's `mothership` client,
the running session launcher (supervisor), the old and new Panel, the WM,
and desktopd. The new Panel shows the acknowledged view. Windows, Node
membership, focus and running apps are unchanged.

Local transaction or state change: the launcher owns the replacement. It
is the parent of the Panel, sends the Panel's PID to the WM, and keeps the
rollback path in memory. The WM changes only the Panel slots, the Panel
identity and its existing Panel cleanup. desktopd sees only a subscriber
disconnect and a reconnect. Nothing is committed to the login selection
(`mothership-dev/current`) or to user config.

Failure and recovery: the launcher reverts to the previous Panel binary if
the candidate does not become ready, or exits during the grace period. A
refused request leaves the current Panel running.

## Why it needed launcher changes

Before the launcher handoff, these blocked a live swap:

- The launcher treats any Panel exit as a session failure and stops the
  WM and desktopd (`cmd/mothership/main.go`, `monitor`).
- The launcher writes the Panel PID to the WM only once and then closes
  the pipe. The WM reads one PID and closes its end. A second Panel never
  passes `authenticated_panel`, so screenshot, closing from Home, and Display
  would not work (`apps/wm/nested.c`).
- Each Panel layer namespace has one slot. A second surface is destroyed
  while the first exists. `mothership_map_pointer_v1.watch` binds only to
  the surface in that slot.
- Panel-launched apps are `exec.CommandContext` children of the Panel's
  signal context. Stopping the Panel with SIGTERM sends SIGTERM to every
  app it started, and the Panel waits for them to exit (`apps/panel/launch.go`,
  `apps/panel/native_linux.go`).
- The Panel holds a no-queue claim on `org.freedesktop.Notifications` and
  a fixed `mothership-open-url.sock`. A second Panel cannot take either
  while the first is running.

Hence the flow is stop-then-start. There is a short period without a
Panel; the WM continues to manage windows, as the
[architecture](../../architecture/README.md#boundaries) requires.

## Steps

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Request | Task → candidate `mothership` client | `task mothership:swap-panel` runs `CANDIDATE/mothership replace-panel CANDIDATE`. The client checks the `.mothership-candidate` marker and the executable `mothership-command-center`, as `scripts/mothership-select` does. It finds the session control socket: `$XDG_RUNTIME_DIR/mothership-session.sock` from a terminal inside the session; otherwise `SESSION=<session runtime dir>`. If `SESSION` is omitted, it uses the only matching socket under the host runtime directory. It sends one request and waits for the result. No build, no devenv profile. |
| Accept | Launcher | Serve the private `0600` unixpacket socket in the session runtime directory it owns. Accept only a peer with the launcher's UID, a running session whose Shell was ready, and no swap in progress. Record the current Panel binary as the rollback target. Otherwise reply `busy`, `not_ready` or `refused`, and change nothing. |
| Release | Launcher → old Panel | Send the handoff stop (proposed SIGUSR1; SIGTERM keeps its current session-stop meaning). The old Panel closes its layer surfaces and releases the notification name, URL socket, media and tray bus connections. It exits without signalling or waiting for the apps it launched. After `stopTimeout` (3 s), the launcher kills the old Panel. The launcher is a child subreaper, so those apps now belong to it. |
| Reset | WM | Existing local cleanup on Panel unmap/destroy and map-pointer loss: cancel Node switch, map pointer, screenshot and picker; clear Panel-only scene glass, frost and pin layout. Windows, focus, geometry, Node membership and the current view are kept. desktopd drops the subscriber on EOF without a state change. |
| Start | Launcher | Start the candidate's `mothership-command-center --nested SOCKET` with the session environment and its own process group. Write the new PID to the WM on the existing Panel identity pipe; the launcher no longer closes it after the first PID. |
| Authenticate | WM | Read each newline-terminated PID from the identity pipe, replacing the previous one. Only the new Panel client passes `authenticated_panel`. No frames or pointer events cross this pipe or the control socket. |
| Restore | New Panel → desktopd, WM | Subscribe to desktopd and render the snapshot's acknowledged selection without sending `home` or `focus`. Watch the command-center surface with the map pointer; the WM replays pins, PiP, the window count, and Display and scene-glass availability. Acquire the notification name and the URL socket; reload `notifications.json` and user config. |
| Ready | WM → Launcher | The WM prints `SHELL_READY` when the new command-center surface maps. The launcher waits at most `startTimeout` (10 s). |
| Probation | Launcher | Watch the new Panel for the grace period (proposed 20 s after readiness). A Panel exit during this time triggers Rollback; it does not end the session. |
| Commit | Launcher → client → Task | Report `MOTHERSHIP_PANEL_BUILD=CANDIDATE` on the launcher's stdout and reply `replaced`. The task prints the build and exits 0. From now on, a Panel exit ends the session as before. |
| Rollback | Launcher | Stop the candidate (handoff stop if it is alive, else nothing). Start the recorded previous binary, send its PID and wait for `SHELL_READY`. Reply `rolled_back` with the reason (`not_ready`, `exited CODE`, `signal`). The task exits non-zero. If the previous Panel also fails, see Open decisions. |
| Stop | Launcher | Session stop during a swap or later: SIGTERM the current Panel, then the adopted apps, then WM and desktopd, as today. |

## Lost and kept state (decision)

Dropped on any swap or rollback: open Slash, Command Center and Systems or
media boards; Settings and Display drafts; Home Detail and ship selection;
popup notifications shown on screen and their pending actions (history is
kept); an in-progress screenshot (the WM reports "The Panel closed.");
a running loadout launch sequence (apps already started stay); a Node
switch in progress; Node destinations for launches whose window has not
mapped yet (it arrives in Inbox under the normal rules).

Kept: desktopd Nodes, membership, acknowledged selection and layout mode,
loadouts, shortcuts and Mission Log; WM windows, geometry, focus, pins
and PiP; saved user config; `notifications.json`; the Silent marker; MPRIS
players. Terminals launched earlier keep `BROWSER` pointing to the old
candidate's `mothership-command-center --open-url`; that client
connects to the socket the new Panel serves, so keep the old candidate
or Panel update directory for the life of the session. See the
[dev session flow](use-native-dev-session.md) for full candidate selection.

## Scenarios

### F-PANEL-SWAP-1

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| A nested session with two windows in Node A and one in Node B, Node A selected in Flow | Run the swap with a passing candidate | The task reports `replaced`. WM and desktopd PIDs are unchanged. The three windows keep their Node and geometry. The launcher prints the new `MOTHERSHIP_PANEL_BUILD`. | G-SESSION-SWAP-1 |
| The same in Mothership Dev on a physical TTY, run from a terminal in the session | Run the swap without `SESSION` | Same result; the terminal running the task stays open. | G-SESSION-SWAP-1 |

### F-PANEL-SWAP-2

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| Home is acknowledged with a pinned window and a PiP player | Swap | The new Panel opens on Home with the pin and PiP; no `home` or `focus` request is sent. | G-SESSION-SWAP-2 |
| Node B selected in Stage | Swap | The new Panel shows Node B in Stage. | G-SESSION-SWAP-2 |
| After a swap | Take a screenshot, close a window from Home and open Display (native) | Each action works. A test client using the old PID is not authenticated. | G-SESSION-SWAP-2 |

### F-PANEL-SWAP-3

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| A terminal and Brave launched from the old Panel | Swap, then use both apps | Both keep running in their Nodes. A link opened from the terminal opens in Brave. | G-SESSION-SWAP-3 |
| The same session after the swap | Stop the session | The apps launched from the old Panel exit with the session; nothing remains in the session runtime directory. | G-SESSION-SWAP-3 |

### F-PANEL-SWAP-4

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| A candidate Panel that exits at start | Swap | The previous Panel returns with the same view. The task reports `rolled_back: exited` and exits non-zero. WM, desktopd and apps are unchanged. | G-SESSION-SWAP-4 |
| A candidate Panel that never maps its command-center surface | Swap | After 10 s, rollback occurs with `not_ready`. | G-SESSION-SWAP-4 |
| A candidate that crashes 5 s after readiness | Swap | Rollback occurs within the grace period, with `exited` or `signal`. | G-SESSION-SWAP-4 |
| A committed swap | The new Panel crashes after the grace period | The session ends as it does today, with the part reported. | G-SESSION-SWAP-4 |

### F-PANEL-SWAP-5

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| Slash open with typed text, an unsaved Settings draft, and a saved map setting | Swap | Slash is closed and the draft is gone. The saved setting, notification history and Mission Log are shown by the new Panel. | G-SESSION-SWAP-5 |
| A screenshot selection is active | Swap | The selection closes; no image is written. A new screenshot works afterwards. | G-SESSION-SWAP-5 |

### F-PANEL-SWAP-6

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| A candidate without the marker or Panel executable | Run the task | The client refuses before contacting the session. | G-SESSION-SWAP-6 |
| Two nested sessions and no `SESSION` from a host terminal | Run the task | The client lists the sockets and refuses. | G-SESSION-SWAP-6 |
| A swap in progress | Send another request | The second request gets `busy`; the first continues. | G-SESSION-SWAP-6 |
| A session from a launcher without replacement | Run the task | No control socket is found; the task tells the user to start a new session. | G-SESSION-SWAP-6 |
| Ctrl+C on the session during probation | — | The session stops normally; no rollback runs. | G-SESSION-SWAP-6 |

The scenarios are expected behavior, not checks that have run. Launcher
scenarios with fake Panel binaries can run in `go test ./cmd/mothership`.
Reauthentication of the WM, state restoration and the persistence of apps
require a nested session and a physical TTY run.

## Decisions

Resolved 2026-11-30 with the recommendations below. The implementation
also skips the Home intro on a replacement (5), refuses a contract
mismatch by comparing hashes compiled into each `mothership` client and
launcher (4), and keeps the WM and desktopd running when both Panels fail
(3). `mothership:smoke-swap` exercises a swap to the same candidate and a
rollback from a Panel that exits at start, headless.

1. Trigger. Recommended: the task only. A Slash command would ask the
   Panel to supervise its own replacement, needs a candidate picker, and
   is a shell UI change for [shell design](../system/shell-design.md) review.
   It can call the same control socket later.
2. Grace period: 20 s after readiness is proposed. Readiness keeps the 10 s
   `startTimeout`.
3. Both Panels fail: recommended to keep WM and desktopd running without
   a Panel, print `panel_unavailable` and accept another swap request.
   The alternative is to end the session, which closes all apps.
4. Protocol mismatch: recommended to have the candidate record a hash of
   `internal/wayland/*.xml` and the desktopd client contract, and the
   launcher to refuse a candidate that differs from the running build.
   Implemented as a hash of the embedded `internal/wayland/*.xml` and
   `internal/domainipc` contract sources.
   Without it, a missing request fails only at runtime, or quietly loses a
   feature.
5. Start-up animation: a replacement Panel skips the Home intro
   (`MOTHERSHIP_PANEL_REPLACEMENT=1`).
6. Adopted apps: the launcher is a child subreaper. It reaps and stops
   only its children in a Panel process group that it did not start, so
   `exec.Cmd` keeps its own children.
