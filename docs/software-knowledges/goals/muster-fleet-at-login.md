# Bring the fleet back at login

**Status:** approved by the owner 2026-12-02 (reverse **no session restore**
for the last fleet; **Ask** by default) and implemented the same day,
awaiting native acceptance. This reverses the earlier decision in
[Relaunch a Node's apps from its loadout](launch-node-loadouts.md) and the
session-only layout in [Domain](../artifacts/domain.md) for the roll only.
See the [Main desktop gaps preview](../system/main-desktop-gaps-preview.html#muster)
and the [flow](../flows/muster-fleet-at-login.md) for what is not yet built.

The desktop user who logs out, reboots or loses power needs the Nodes they
were working in to come back with their apps and arrangement, because
rebuilding six Nodes by hand each morning defeats a primary desktop.
A loadout relaunches one Node on request; a **muster roll** remembers the
whole fleet without being asked.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-MUSTER-1 Record | While the session runs, Mothership keeps a muster roll: each named Node with its relaunchable apps in open order, its layout and the order and sizes of its windows, its station and which Node was active. It is current within 10 s of a change and survives a crash or power loss. | [F-MUSTER-1](../flows/muster-fleet-at-login.md#f-muster-1) |
| G-MUSTER-2 Offer | At the next login, Home shows a **Muster** board listing each Node with its app count before anything launches. **Enter** musters all; each Node can be left out. Settings offer **Ask** (default), **Always** and **Off**. | [F-MUSTER-2](../flows/muster-fleet-at-login.md#f-muster-2) |
| G-MUSTER-3 Rebuild | Mustering launches the apps Node by Node through the existing launch marker, then restores each Node's layout and window order as windows join. No window is matched by title, PID or app name alone. The user can work on Home while it runs. | [F-MUSTER-3](../flows/muster-fleet-at-login.md#f-muster-3) |
| G-MUSTER-4 Honest | Apps that are missing, fail or do not join are named once per Node, as a loadout does. Windows an app opens on its own (a browser restoring tabs) join the Node that launched it. | [F-MUSTER-4](../flows/muster-fleet-at-login.md#f-muster-4) |
| G-MUSTER-5 Private | The roll stores desktop entry IDs and layout only: no arguments, file paths, titles, window contents or app state. Clearing it or choosing **Off** deletes it. | [F-MUSTER-5](../flows/muster-fleet-at-login.md#f-muster-5) |

Not in scope: restoring app state, terminal working directories or
processes; restoring Cryosleep (every Node musters awake); restoring the
Inbox; restoring agents.
