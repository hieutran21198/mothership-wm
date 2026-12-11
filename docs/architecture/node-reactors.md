# Node reactors

**Status:** design approved by the owner 2026-12-02. The [spike](#spike-results-2026-12-02) passed for delegation and the freezer. The scope, leaves, placement and launch into a leaf are implemented and checked headless on 2026-12-02. Readings and their display are implemented 2026-12-02; the owner saw the amber fleet mark in a native session, and the rest of native review is open. The freezer and the WM hold are implemented 2026-12-02 and checked headless; awaiting native review. Supports
[Run each Node in its own reactor](../software-knowledges/goals/work-in-nodes.md#run-each-node-in-its-own-reactor)
and [Cryosleep](../software-knowledges/flows/run-node-reactor-and-cryosleep.md).

A reactor is a cgroup v2 directory for the processes of one Node. It gives
desktopd a per-Node CPU and memory account and a freezer. It is resource
accounting and suspension, not isolation: processes keep the same UID,
files, display and private app bus.

## Layout

At start the launcher re-executes itself, with the same PID, through
`systemd-run --user --scope -p Delegate=yes`. It reaches the user manager
at `/run/user/UID`, because a Mothership session replaces
`XDG_RUNTIME_DIR`, and it restores the caller's runtime and bus variables
after the re-exec. It first runs a probe scope, because an exec cannot fall
back. Without systemd, a user manager or delegation, it prints one
`Node reactors unavailable` line and the session starts without reactors.
`MOTHERSHIP_REACTOR=off` starts the session without them. Inside the
scope, `internal/reactor` moves the launcher into `shell/` and enables the
controllers, then manages raw cgroup v2 children itself:

```
user@UID.service/app.slice/mothership-session-<hex>.scope   Delegate=yes (cpu memory pids)
├── shell/          WM, Panel, desktopd, launcher, Fcitx, app bus. Never frozen.
├── inbox/          apps launched on Home and processes with no single Node
├── shared/         processes whose windows belong to more than one Node
└── node-<Name>/    one per named Node
```

cgroup v2 forbids processes in an inner node with controllers enabled, so
the scope root stays empty. The session parts receive the root as
`MOTHERSHIP_REACTOR_ROOT`; apps never do. A Node leaf is named after the
Node (names are already safe ASCII), and a rename moves the processes to
the new leaf.

## Ownership

| Part | Owns | Does not own |
| --- | --- | --- |
| Session launcher | Creating the delegated scope, the `shell/` leaf, thawing every reactor and removing the tree at session end | Placement policy |
| desktopd | Reactor create and delete with the Node, process placement after `assign`, freeze and thaw, the session-only Cryosleep state | Wayland, frames, input |
| Panel | Starting a Shell launch directly in the target leaf, reading reactor counters for display | Moving processes after launch |
| WM | Not sending configure, frame callbacks or focus to clients of a frozen Node; keeping their last buffers | cgroups |

The Panel starts a launch in the Node's leaf, or in `inbox/` from Home. Go
launches use `clone3(CLONE_INTO_CGROUP)` (`SysProcAttr.UseCgroupFD`). GIO
desktop-entry launches use a child setup that writes `0` to the leaf's
`cgroup.procs` before exec. Descendants inherit the leaf, so a build
started in a Node's terminal is charged to that Node.

## Placement rule

A process tree belongs to a Node only while every window it owns belongs
to that Node. desktopd follows its own state stream. After a Node or window
change (coalesced for 100 ms), it reconciles the whole tree:
- it creates missing Node leaves;
- it moves each process in `inbox/`, `shared/` or a Node leaf to the leaf
  of its nearest window-owning ancestor;
- it removes leaves of Nodes that no longer exist, after their processes
  return to `inbox/`.

The reconcile is level-triggered, so a desktopd restart repairs placement.
It never moves a process out of `shell/` or from outside the scope. A
child that owns its own windows (a GUI app started from a Node's
terminal) is placed by its own windows. A multi-window process with windows in two Nodes (a
single Brave profile, for example) moves to `shared/` and is counted for
no Node. A [Cargo manifest](../software-knowledges/flows/use-node-cargo-manifest.md)
browser profile per Node avoids that for Brave.

## Readings

The Panel reads `cpu.stat` (`usage_usec`) and `memory.stat` (`anon +
shmem`, excluding file cache) once per second in its host sampler loop. It
reads every `node-<Name>/` while Home is shown, which covers the fleet and
Node Detail, and only the current Node's leaf while its Node Panel
telemetry is visible. Otherwise it reads none. CPU is the share of all host
CPUs over the last second; RAM is GiB held and its share of host memory.
No reading crosses desktopd IPC. The Panel finds the leaves from
`MOTHERSHIP_REACTOR_ROOT`, so desktopd does not publish a reactor path.

The fleet mark is computed in Go (`apps/panel/reactor_readout.go`) and
drawn in C. It unfolds when every one-second share (the higher of CPU and
RAM) in the last 10 s is at least 15%. While shown, it uses the 5 s mean
of the higher share, is hot at 50% and folds below 15%. The mark changes
at most every 5 s. A pause of more than 3 s restarts the history, so
returning to Home waits for fresh samples.

## Freezer

Freeze writes `1` to `node-<Name>/cgroup.freeze` and waits for `frozen 1` in
`cgroup.events` (2 s limit, then thaw and report). Thaw writes `0` and waits
for `frozen 0`. A frozen task handles no signal except SIGKILL, so:

- desktopd thaws every reactor of the session when it starts, before it
  exits and when the WM disconnects. No frozen reactor outlives the
  desktopd or the WM session that froze it.
- The launcher thaws the whole session subtree before it sends SIGTERM at
  teardown.

Sleep runs under desktopd's control lock: the WM holds the Node's windows
(`cryo SERIAL hold ID…`), then desktopd freezes the leaf. If the leaf does
not report `frozen 1` within 2 s, desktopd thaws it and releases the hold.
Wake thaws first, then releases the hold, then clears the state. Every
entry (`focus`, `focus.window`, `focus.reveal`), `rename` and `delete` wakes
a sleeping Node first, and `assign`/`unassign` reject its windows. The
Panel never starts an app in a frozen leaf; `LaunchDir` falls back to
`inbox/`. The WM hold drops keyboard and pointer focus for every surface of
a held client, skips its size configures and Stage frame priming, and clears
the clipboard when that client set it. The WM records the client that set
the clipboard as the keyboard client at the time of the request, including
a request from a data-control client such as `wl-copy`; it does not support
primary selection.

## Hazards to prove in the spike

1. **Delegation from a COSMIC login scope.** The nested session's parent
   runs in `session-N.scope`, which the user cannot write. Starting the
   session via `systemd-run --user --scope -p Delegate=yes` must work from
   there and from Mothership Dev. If it does not, the reactor feature is
   native-only (owner-accepted 2026-12-02): the nested session shows no
   Reactor row, no reactor mark and no Cryosleep.
2. **Wayland buffers.** libwayland disconnects a client whose socket buffer
   overflows. The WM must stop sending to frozen clients; prove with a
   frozen Ghostty and Brave left for 30 min while other Nodes run.
3. **D-Bus calls into frozen apps** block until timeout. The Panel skips
   MPRIS, StatusNotifier and portal calls to processes in a frozen reactor.
4. **Clipboard.** A paste from a frozen selection source hangs. Before
   freezing, the WM clears the seat selection and primary selection when
   their source client belongs to the Node.
5. **Audio.** A frozen stream underruns. Cryosleep is refused while the
   Node has a playing stream.

## Spike results (2026-12-02)

Run from a terminal in the owner's Mothership Dev login (`session-7.scope`)
against candidate `build-dPjozObI` in headless native mode
(`MOTHERSHIP_NATIVE_TEST_HEADLESS=1`, GLES on the RTX 4060, private XDG
directories). A driver inside the delegated scope placed one Ghostty and
one Brave (16 processes) in `node-frozen` and one Ghostty in `node-live`.
It assigned them to Nodes Frozen and Live, froze `node-frozen` for 30 min
and drove view commands through desktopd.

| Item | Result |
| --- | --- |
| Delegation (1) | Works from a login `session-N.scope` once `systemd-run` reaches the user manager. The Mothership session replaces `XDG_RUNTIME_DIR` with its private directory, so the launcher must call systemd with the parent's runtime directory, captured before it creates its own. The scope exposes `cpu io memory pids`. After the driver moved itself into `shell/`, `+cpu +memory +pids` enabled and each Node leaf had `cpu.stat`, `memory.stat` and `cgroup.freeze`. A bash `echo $$` self-move failed with EINVAL, but the same move from Python worked; Go should do it as Python does. Not yet run from a COSMIC login, which uses the same user manager. |
| Freeze and thaw | `frozen 1` in 5 ms and `frozen 0` in 1 ms. 0 ms CPU in `node-frozen` over 30 min, compared with 3.2 s per 10 s while running. A one-second tick loop in Ghostty showed a 1804 s gap for a 1803 s freeze, then resumed. |
| Hidden Node (2) | 744 Home/Live cycles over 25 min. The frozen clients' socket receive queues stayed at 0 bytes, and no desktopd request took longer than 1 s. A hidden Node receives nothing from the WM today. |
| Shown while frozen (2) | Without a WM hold: 150 cycles of entering Frozen, changing its layout and leaving. The queues grew linearly to 11 KB (about 76 B per cycle). Nothing disconnected, and the WM and desktopd answered at normal latency; the WM does not wait for a frozen client. Pointer and keyboard input were not tested (no input device in headless mode). Input would fill the socket far faster, so the WM hold stays required. |
| Recovery | After thawing, both windows were still present, all processes were alive and `focus Frozen` worked. At session end, both Node leaves were empty without `cgroup.kill`. |
| Ghostty | Ghostty starts its command only when its surface is first shown. Before that, a window placed in a hidden Node has no child process to account for or freeze. |
| Memory | `memory.current` of the frozen Node fell from 1.1 GiB to 0.68 GiB under no pressure (file cache). Use `anon + shmem` for **RAM held**, as above. |

Not covered by the spike: D-Bus (3), clipboard (4), audio (5), a desktopd
crash while frozen, input to a shown frozen client, and a physical session.
