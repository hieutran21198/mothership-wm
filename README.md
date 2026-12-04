# Mothership

**A desktop built for humans and AI agents to work together.**

Mothership is a native, home-first, keyboard-driven and command-driven desktop
environment.

Applications remain native. Agents have their own seats. Home provides a
unified space for navigation, awareness and coordination.

Mothership does not replace existing tools or agent harnesses. It connects
them into a coherent working environment.

Desktop first. Agents as first-class citizens.

**One desktop. Multiple participants. Shared goals.**

It runs on Linux/Wayland as a compositor (WM), a GTK4 shell (Panel) and a
local desktop service (desktopd). Home shows a fleet of Nodes; each Node
groups related application windows and the agents working in it. The
[system overview](docs/software-knowledges/system/mothership-wm.md) states
what each principle commits the product to and which part owns it.

**Status:** GTK Shell, a Wayland WM, and a local Domain service. The nested
session remains the known-good path. A one-output native developer session
is available for TTY acceptance; it does not replace the default desktop.

## Run inside COSMIC

From the repository root in the existing session:

```sh
devenv shell --offline -- task mothership:run
```

This builds and starts the three local parts, opens Home with the framed fleet above the dock. Close the outer Mothership window or press Ctrl+C in
the launch terminal to end this private nested session.
The [local Shell guide](apps/panel/COMMAND_CENTER.md) covers the controls
and disposable application testing. User preferences live in
[`~/config/.mothership/config.json`](apps/panel/CENTER_MAP.md#user-configuration).

## Development

From the repository root:

```sh
devenv shell
task
task versions
```

`go.mod` is the Go version authority. The initial Nix input lock is carried
over from the Platform toolchain, using the same input definitions. The base
desktop does not require Node.js. The [Claude provider](services/desktopd/README.md#home-comms)
uses an optional Node runner.

### Build a candidate beside the current session

`devenv shell --offline -- task mothership:candidate` runs the local
checks and builds all session binaries under a new `bin/candidates/`
directory. It leaves the running session and its binaries alone. Test
the previous and candidate builds independently. To start a nested test
session from the candidate, use the exact printed directory:

```sh
devenv shell --offline --profile panel-native -- /path/to/candidate/mothership
```

Press **C** on Home to open [Home Comms](services/desktopd/README.md#home-comms)
in a regular nested or selected Mothership Dev session.

This task does not apply an update. Keep the previous known-good build
available until the candidate passes a session test. See [Mothership Dev
login](docs/software-knowledges/flows/use-native-dev-session.md) for TTY
acceptance, candidate selection, and rollback.

After a Panel edit, run `task mothership:apply-panel` to test and build the
Panel and replace it in the running session. Run it from a terminal in that
session, or pass `SESSION=/session/runtime/dir` from the host. The WM,
desktopd and apps keep running. If you already have a tested candidate,
use `task mothership:swap-panel CANDIDATE=/absolute/candidate` instead.
Both commands require matching Wayland and desktopd contracts and leave
the next-login selection alone. `apply-panel` checks compatibility before
compiling the Panel. See [Replace the Panel live](docs/software-knowledges/flows/replace-panel-live.md).

## Project layout

- [apps/wm](apps/wm/README.md): compositor and window policy.
- [apps/panel](apps/panel/README.md): GTK4 shell surface and command palette.
- [Theme packs](themes/README.md) for the shell and GTK4 applications, including Atlas, Classic and the user-pack validator.
- [services/desktopd](services/desktopd/README.md): live Domain assignments, view selection and agent sessions.
- [internal/agentbridge](internal/agentbridge/README.md): connect Codex, Claude Code or another agent runtime with `mothership mcp`.
- [services/flow](services/flow/README.md): flow membership and command routing.
- [docs/architecture](docs/architecture/README.md): system boundaries and first milestones.

Use one Go module until an independently versioned module is actually needed.
Add build/test tasks when the first real package lands and have CI call those
tasks, not duplicate them.
