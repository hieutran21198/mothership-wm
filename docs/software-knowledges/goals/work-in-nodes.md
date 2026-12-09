# Work in Nodes

The desktop user keeps one piece of work in each Node. They need a Node to
bring its apps back, hold interruptions, show and pause what it uses, and
record where the time went.

## Success criteria

| ID | Criterion | Proven by |
| --- | --- | --- |
| G-NODE-LOAD-1 | **Save.** From inside a Node, save the relaunchable apps currently in it, in the order they opened. Apps that cannot be relaunched are named, not silently dropped. | [F-LOAD-1](../flows/launch-node-loadout.md#f-load-1) |
| G-NODE-LOAD-2 | **Launch.** An empty Node with a loadout offers one **Launch sequence** action. Each new window joins that Node through the existing launch marker. No running window is moved or matched by app name. | [F-LOAD-2](../flows/launch-node-loadout.md#f-load-2) |
| G-NODE-LOAD-3 | **Partial.** A missing or failing app is reported and the rest still launch. A Node with some apps open offers only the missing entries. | [F-LOAD-3](../flows/launch-node-loadout.md#f-load-3) |
| G-NODE-LOAD-4 | **Lifecycle.** Clearing the loadout or deleting the Node removes the record. Loadouts never store arguments, file paths, titles or window IDs. | [F-LOAD-4](../flows/launch-node-loadout.md#f-load-4) |
| G-NODE-MUSTER-1 | **Record.** While the session runs, Mothership keeps a muster roll: each named Node with its relaunchable apps in open order, its layout and the order and sizes of its windows, its station and which Node was active. It is current within 10 s of a change and survives a crash or power loss. | [F-MUSTER-1](../flows/muster-fleet-at-login.md#f-muster-1) |
| G-NODE-MUSTER-2 | **Offer.** At the next login, Home shows a **Muster** board listing each Node with its app count before anything launches. **Enter** musters all; each Node can be left out. Settings offer **Ask** (default), **Always** and **Off**. | [F-MUSTER-2](../flows/muster-fleet-at-login.md#f-muster-2) |
| G-NODE-MUSTER-3 | **Rebuild.** Mustering launches the apps Node by Node through the existing launch marker, then restores each Node's layout and window order as windows join. No window is matched by title, PID or app name alone. The user can work on Home while it runs. | [F-MUSTER-3](../flows/muster-fleet-at-login.md#f-muster-3) |
| G-NODE-MUSTER-4 | **Honest.** Apps that are missing, fail or do not join are named once per Node, as a loadout does. Windows an app opens on its own (a browser restoring tabs) join the Node that launched it. | [F-MUSTER-4](../flows/muster-fleet-at-login.md#f-muster-4) |
| G-NODE-MUSTER-5 | **Private.** The roll stores desktop entry IDs and layout only: no arguments, file paths, titles, window contents or app state. Clearing it or choosing **Off** deletes it. | [F-MUSTER-5](../flows/muster-fleet-at-login.md#f-muster-5) |
| G-NODE-SILENT-1 | **Hold.** While a Node with Silent running is in view, no toast appears from any source. Every notice still enters the Notices board. | [F-SILENT-1](../flows/run-silent.md#f-silent-1) |
| G-NODE-SILENT-2 | **Audio.** With **Notices + audio**, playback from apps in other Nodes is muted on entry. On leaving, only streams Silent running muted are restored. | [F-SILENT-2](../flows/run-silent.md#f-silent-2) |
| G-NODE-SILENT-3 | **Digest.** Leaving the Node shows one digest of how many notices were held, under the destination's toast setting. | [F-SILENT-3](../flows/run-silent.md#f-silent-3) |
| G-NODE-SILENT-4 | **Visible.** The mode is visible on the Node Panel and as a cloaked ship on Home. | [F-SILENT-1](../flows/run-silent.md#f-silent-1), [F-SHIP-2](../flows/show-ship-status.md#f-ship-2) |
| G-NODE-REACT-1 | **Account.** A process started from a Node, and anything it starts, is counted for that Node. Moving its only window to another Node moves the count. A process with windows in two Nodes counts for neither. | [F-REACT-1](../flows/run-node-reactor-and-cryosleep.md#f-react-1) |
| G-NODE-REACT-2 | **Readout.** Node Detail shows that Node's CPU and RAM. A Node using a large share of the host is visible on Home without selecting it. The Node Panel telemetry shows the Node's own CPU and RAM; Home keeps the host numbers. | [F-REACT-2](../flows/run-node-reactor-and-cryosleep.md#f-react-2) |
| G-NODE-CRYO-1 | **Sleep.** From Home, put a named Node into Cryosleep: its apps use no CPU, its ship is held still inside ice stasis brackets. | [F-CRYO-1](../flows/run-node-reactor-and-cryosleep.md#f-cryo-1) |
| G-NODE-CRYO-2 | **Wake.** Entering the Node by any path wakes it first; apps resume with their state and windows unchanged. | [F-CRYO-2](../flows/run-node-reactor-and-cryosleep.md#f-cryo-2) |
| G-NODE-CRYO-3 | **Safe.** Cryosleep is refused, with a reason, while it would break something: audio playing, an agent attached, a loadout launching, or a window shared with another Node. Session end and a desktopd restart never leave apps frozen. | [F-CRYO-3](../flows/run-node-reactor-and-cryosleep.md#f-cryo-3) |
| G-NODE-MISSION-1 | **Record.** Time in a named Node or Default Node is recorded from acknowledged entry until another view, lock or session end. Time on Home is excluded. | [F-MISSION-1](../flows/review-mission-log.md#f-mission-1) |
| G-NODE-MISSION-2 | **Review.** The Mission Log shows one day's timeline per Node with totals, including the live segment, and steps through earlier days. | [F-MISSION-2](../flows/review-mission-log.md#f-mission-2) |
| G-NODE-MISSION-3 | **Local.** Only Node names and times are stored, locally, for 30 days. History survives Node deletion and can be cleared. | [F-MISSION-3](../flows/review-mission-log.md#f-mission-3) |
| G-NODE-CARGO-1 | **Start in place.** A terminal opened in a Node starts in the Node's working folder with its saved environment. Files opens there. A Node without a manifest behaves as today. | [F-CARGO-1](../flows/use-node-cargo-manifest.md#f-cargo-1) |
| G-NODE-CARGO-2 | **Own browser.** A Node with its own browser profile opens Brave, and links from its terminals, in that profile; cookies and tabs do not cross to another Node. | [F-CARGO-2](../flows/use-node-cargo-manifest.md#f-cargo-2) |
| G-NODE-CARGO-3 | **From a repo.** Create a Node from a repository folder in one step: named after it, working folder set. A new worktree on a branch is created only on explicit request. | [F-CARGO-3](../flows/use-node-cargo-manifest.md#f-cargo-3) |
| G-NODE-CARGO-4 | **Telemetry.** Node Detail shows branch, changed files, commits ahead and, when enabled, the last CI result. A failing CI marks the ship for attention. | [F-CARGO-4](../flows/use-node-cargo-manifest.md#f-cargo-4) |
| G-NODE-CARGO-5 | **Lifecycle.** Rename keeps the manifest; delete removes it but never the folder, worktree or browser data without a separate confirmation. | [F-CARGO-5](../flows/use-node-cargo-manifest.md#f-cargo-5) |

## Flows

- [Save and launch a Node loadout](../flows/launch-node-loadout.md).
- [Muster the fleet at login](../flows/muster-fleet-at-login.md).
- [Run silent in a Node](../flows/run-silent.md).
- [Run a Node reactor and Cryosleep](../flows/run-node-reactor-and-cryosleep.md).
- [Record and review the Mission Log](../flows/review-mission-log.md).
- [Use a Node's cargo manifest](../flows/use-node-cargo-manifest.md).
- [Time a silent run in a Node](../flows/time-silent-running.md).

## Relaunch a Node's apps from its loadout

The desktop user needs a named Node to bring back its usual apps in a new
session, because Window membership ends with the session and rebuilding
each Node by hand defeats the point of keeping Nodes.

No session restore of window contents, no app state, no saved layout
and no automatic capture. The owner reversed the no-restore part on
2026-12-02 for the whole fleet only: the [muster roll](#bring-the-fleet-back-at-login)
records each Node's apps, layout and sizes and offers them at the next login.
A loadout stays the curated list for an empty Node. Nodes are often created on demand, by a person
or later by an agent, so layout stays session-only as in
[Domain](../artifacts/domain.md).

## Bring the fleet back at login

The desktop user who logs out, reboots or loses power needs the Nodes they
were working in to come back with their apps and arrangement, because
rebuilding six Nodes by hand each morning defeats a primary desktop.
A loadout relaunches one Node on request; a **muster roll** remembers the
whole fleet without being asked.

Not in scope: restoring app state, terminal working directories or
processes; restoring Cryosleep (every Node musters awake); restoring the
Inbox; restoring agents.

## Work in a Node without interruptions

The desktop user needs a Node where nothing interrupts deep work, so
pop-ups and sound from elsewhere wait without being lost. The default
**Current Node** toast setting already hides other Nodes' toasts; it
does not silence the current Node, Home · System notices or audio.

Not a system-wide Do Not Disturb, no schedule, and no effect on the host desktop.

## Run each Node in its own reactor

The desktop user needs to see which Node is using the machine and to put an
idle Node to sleep with its apps exactly as they are, because whole-host
numbers do not say which Node is responsible, and closing and relaunching
from a [loadout](#relaunch-a-nodes-apps-from-its-loadout) loses app state.

Not a sandbox and not session restore: Cryosleep ends with the session,
and the [loadout](#relaunch-a-nodes-apps-from-its-loadout) remains the way to rebuild a
Node in a new session. See [Node reactors](../../architecture/node-reactors.md).

## See where the day went

The desktop user needs to see how long they spent in each Node, today and on
recent days, because Nodes map to projects and the shell already knows when
each one is entered.

No window titles, app names, screenshots, export or remote sync.

## Carry a Node's working context

**Proposed** 2026-12-02, not approved. Design: [Node ship systems
preview](../system/node-ship-systems-preview.html).

The desktop user needs apps opened in a Node to start in that Node's
project, with its environment and browser profile, and to see the
project's branch and state on Home, because a Node usually is one piece of
work and re-establishing its context in every new terminal is waste.

The manifest describes how to start work, never membership. It is not a
secret store.
