# Use a Node's cargo manifest

**Status:** proposed 2026-12-02, not approved, not built.
Supports [Carry a Node's working context](../goals/work-in-nodes.md#carry-a-nodes-working-context).
Design: [Node ship systems preview](../system/node-ship-systems-preview.html), scene 1 Detail.

A cargo manifest is a durable per-Node record beside the
[loadout](launch-node-loadout.md): working folder, up to 16 environment
variables, a browser-profile switch and an optional CI switch. It changes
how the [installed app launch policy](../system/app-launch.md) starts a
process, never which windows belong to the Node.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Edit | Panel → desktopd | **Node Panel Settings → Cargo**: Folder (picker), Environment (KEY=VALUE rows), Own browser profile, CI status. Sends `manifest.set`; desktopd validates an existing absolute folder, POSIX names, no `WAYLAND_*`, `DBUS_*`, `XDG_*` or `MOTHERSHIP_*` keys, and commits the file. Publishes `node.manifest`. The row warns **Stored as plain text; not for secrets.** |
| Launch | Panel | Every Shell launch for the Node sets the working directory to the folder and adds the variables after the launch policy's own environment (the policy's display and bus keys always win). Terminals start there; COSMIC Files opens it. A missing folder falls back to the home folder and logs one Node · System notice. |
| Browser | Panel | With Own browser profile on, Brave for that Node, and `BROWSER` requests from its terminals, use `$XDG_DATA_HOME/mothership-wm/browser/<id>` as the profile. Off uses the current policy. Separate profiles are separate processes, so each Node's Brave has its own [reactor](run-node-reactor-and-cryosleep.md). |
| From repo | Panel → desktopd | Slash `nodes new <name> --from <folder>` or **New Node from repository** creates the Node and its manifest in one command. With **New worktree on branch**, the Panel runs `git worktree add` beside the repository first, shows the exact command and the path, and creates nothing if it fails. |
| Telemetry | Panel | While Home is visible, read `git status --porcelain=v2 --branch` with `GIT_OPTIONAL_LOCKS=0` for each manifest folder on entry, on Detail open and every 30 s (1 s limit, skipped for a frozen Node). Detail shows **Branch · ⎇ name · n changed · ↑a ↓b**. Not a repository: no row. |
| CI | Panel | Only when CI status is on and `gh` is signed in: `gh run list --branch <b> --limit 1` every 2 min while Home is visible. Detail shows **CI ✓**, **CI ◌** (running, still) or **CI ✗**. A new failure sends one amber sweep across the tag and leaves the `!` compartment until the next pass. |
| Delete | desktopd | Deleting a Node removes the manifest. The browser profile, worktree and folder stay; the confirmation lists them with an opt-in to remove the profile. |

### F-CARGO-1

Set Docs' folder to the repository and add `GOFLAGS=-count=1`. Open
Ghostty from Slash in Docs: `pwd` is the folder and the variable is set.
Open one from Home: unchanged. Remove the folder and launch again: Ghostty
opens in the home folder and one notice explains.

### F-CARGO-2

Turn on Own browser profile for Research and Docs. Sign in to a site in
Research's Brave; Docs' Brave is signed out. Click a link in Docs'
terminal: it opens in Docs' profile and window joins Docs.

### F-CARGO-3

Create a Node from a repository: it is named after the folder and its
terminal starts there. Repeat with a new worktree on `feat/x`: the
worktree exists, the Node points at it and the original checkout is
unchanged. A branch that already has a worktree fails with git's message
and no Node is created.

### F-CARGO-4

Make three edits and one commit: Detail shows `3 changed · ↑1` within
30 s of returning Home. Push a failing CI run with CI status on: one amber
sweep, then a held `!`. Turn CI status off: no `gh` process runs.

### F-CARGO-5

Rename Docs: the manifest stays. Delete it: the record is gone and the
folder, worktree and profile remain unless removal was ticked.

## Proposed contract changes

- desktopd stores `$XDG_STATE_HOME/mothership-wm/manifests/<id>.json`
  (`folder`, `env`, `browser_profile`, `ci`, `saved_at`), mode 0600, 8 KiB
  limit. `manifest.set` and `node.manifest` mirror `loadout.set` and
  `node.loadout`. The Node profile carries the manifest.
- [Domain](../artifacts/domain.md) durable fields gain the manifest.
- Agents: a [Home Comms](../../architecture/README.md#home-comms) ship
  attempt for a Node uses the manifest folder as its default workspace.
- Open: whether a manifest folder may be a non-git folder (assumed yes);
  whether CI should support providers other than GitHub (assumed no).
