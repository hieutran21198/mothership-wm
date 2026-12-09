# Run a Node reactor and Cryosleep

**Status:** design approved by the owner 2026-12-02. Reactor Create, Launch and Follow implemented and checked headless 2026-12-02 (candidate `build-tf3QpUJs`), awaiting native acceptance. Read and Show implemented 2026-12-02 and checked with offline renders (candidate `build-JPesbCRl`). In a native session the owner saw the fleet mark turn amber (2026-12-02); the rest of native review is open. Cryosleep Offer, Check, Clear clipboard, Freeze, Draw, Wake and Recover implemented 2026-12-02; backend checked headless; the owner reviewed Cryosleep in a nested `task mothership:run` session on 2026-12-02 and accepted the visuals. The switcher and beam strip marks (tile `❄ Cryo` in ice; the beam dims a sleeping Node like a full one and does not target it) were added afterwards and accepted by the owner in nested sessions on 2026-12-02. Open: input to a sleeping app, clipboard clearing and a physical session. [Spike results](../../architecture/node-reactors.md#spike-results-2026-12-02).
Supports [Run each Node in its own reactor](../goals/work-in-nodes.md#run-each-node-in-its-own-reactor).
Design: [Node ship systems preview](../system/node-ship-systems-preview.html), scene 1.
Technical boundary: [Node reactors](../../architecture/node-reactors.md).

Trigger and preconditions: the session runs in a delegated cgroup (spike
item 1). Without it, no reactor exists, Detail shows no Reactor row and
Cryosleep is not offered. If the nested session cannot get one, the
feature is native-only (owner-accepted 2026-12-02).
Local transaction or state change: desktopd owns placement and the
session-only Cryosleep state. Membership ([DOM-1](../artifacts/domain.md))
is unchanged by any step here; a reactor follows membership, never the
reverse.

## Reactor

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Create | desktopd | Creating a named Node creates `node-<Name>/`; renaming moves its processes to the new leaf; deleting it moves any remaining processes to `inbox/` and removes the directory. |
| Launch | Panel | A Shell launch (Slash, loadout, `BROWSER`) for a Node starts its process in that Node's leaf. A Home launch uses `inbox/`. |
| Follow | desktopd | After `assign`, `unassign` or a window destroy, recompute each affected process tree with the [placement rule](../../architecture/node-reactors.md#placement-rule) and migrate its PIDs. A failed write is logged once and the process stays where it was. |
| Read | Panel | Sample the reactor counters at 1 Hz only while a reading is visible. |
| Show | Panel | Node Detail adds **Reactor · CPU n% · RAM x GiB** (GiB like the host telemetry), amber while the fleet mark is hot. On the fleet, a Node at or above 15% of host CPU or RAM, sustained 10 s, unfolds a reactor compartment on its tag (owner-approved option A): a small level bar and `CPU 41%` or `RAM 28%`, whichever share is higher, in the focus color on steel. At 50% the compartment turns amber and flashes once. Below 15% it folds away. The mark updates at most every 5 s and only its compartment moves. The Node Panel telemetry shows the current Node's CPU and RAM instead of the host's; network, power and the clock stay host. |

## Cryosleep

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Offer | Panel | Node Detail on Home shows a **❄** key (left of Silent running, where Turn back sits for an empty Node) for a named Node with apps that is not the shown view; while asleep it is checked and thaws. Slash `nodes sleep <name>` and `nodes wake <name>` run the same commands. A Node never offers Cryosleep for itself (Home scope). |
| Check | desktopd | Refuse with a reason if: any member window's process is in `shared/`; an [Agent](../artifacts/agent.md) is attached; a loadout sequence is running; the Panel reports a playing stream for the Node. |
| Clear clipboard | WM | If the seat or primary selection's source client belongs to the Node, clear it so a paste elsewhere cannot wait on a frozen app. |
| Freeze | desktopd → WM | Tell the WM the Node's clients are frozen; the WM stops configure, frame callbacks and focus for them and keeps their last buffers. Then freeze the reactor and wait for `frozen 1`. On timeout, thaw, release the WM hold and report. Publish `node.cryo` with the start time. |
| Draw | Panel | On Home the ship stops roaming, thrust fades and the hull dims to about 55% (owner-approved option B, Stasis brackets). Four ice corner brackets close in from 16 px outside to 5 px beyond the hull's reach (400 ms) and one ice ring closes (320 ms), then everything holds still. Brackets keep a fixed screen orientation and add no hit target. The tag gains a `❄ 42m` compartment and an ice contour; the name keeps full contrast. Ice is the pack's `ice` [color role](../../../themes/README.md#colors). Detail shows **Cryosleep · 42m asleep · RAM held** and **Thaw**. The [Node switcher](../system/shell-design.md#node-switcher) and beam strip mark it **Cryo**; a window cannot be beamed into it. |
| Wake | desktopd → WM | Any entry (Connect, shortcut, Slash, `focus.window`, a notice, Thaw) thaws first, waits for `frozen 0`, releases the WM hold, then selects. The brackets open outward and fade (300 ms), the hull returns to full opacity, one ice ring opens and thrust resumes. |
| Recover | desktopd, launcher | desktopd thaws all reactors at start and before exit. The launcher thaws the session subtree before teardown. Cryosleep never survives a session. |

### F-REACT-1

In Node Docs, open Ghostty from Slash and run a CPU-bound build. Docs'
Reactor CPU rises and Home's other Nodes do not. Tractor-beam that
Ghostty window to Ops: within 2 s the load is counted for Ops. Open two
Brave windows from one shared profile in Docs and Ops: Brave counts for
neither and Detail does not claim it.

### F-REACT-2

Load Multimedia above 15% for 10 s: its tag gains the reactor
compartment; above 50% it turns amber; below 15% it folds away. Leave
Home and confirm the sampler stops. Inside Docs, the Node telemetry shows
Docs' numbers; Home shows the host.

### F-CRYO-1

Put Research to sleep from Detail. The ship dims inside still brackets; `cgroup.events`
reports `frozen 1`; Research's processes use 0% CPU in `top`. Other Nodes,
the Panel and the WM stay responsive. Leave it for 30 minutes with other
Nodes busy: no Research client is disconnected.

### F-CRYO-2

Wake Research by Connect, by its shortcut and by clicking one of its
notices. Each path thaws before the view changes, and windows, scroll
positions and terminal output are unchanged. With Motion Off, the brackets
appear and clear at once.

### F-CRYO-3

Try Cryosleep on a Node that plays music, has an attached agent, is
launching a loadout, or has a window of a shared process: each is refused
with its reason. Copy text in Research, freeze it, paste in Docs: nothing pastes and
nothing hangs. Kill desktopd while Research sleeps: on restart,
Research is awake. End the session while it sleeps: apps receive SIGTERM
and exit normally.

## Proposed contract changes

- Node profile gains `cryo` (`since`, session-only). It does not carry a
  reactor path: the Panel finds the leaves from `MOTHERSHIP_REACTOR_ROOT`. New event `node.cryo`. New commands
  `node.sleep` and `node.wake`, human-only in the command registry.
- Private shell protocol: a `node_frozen` request carrying the Node's
  Window IDs, and its release.
- [Home fleet visual invariants](../system/center-map-ui.md#visual-invariants)
  gain a **Cryo** state (stasis brackets) and the reactor compartment;
  the [HUD color roles](../system/center-map-ui.md#hud-language) gain Ice.
  Done 2026-12-02.
- Theme packs gain the optional `ice` role (default `#CCEDFF`), added
  2026-12-02.
- Later, after manual Cryosleep passes native acceptance: automatic
  Cryosleep after N idle minutes, per Node and opt-in.
