# Agent-native desktop: execution journal

One working session, 2026-11-30. Durable knowledge lives in the
[Goal](../software-knowledges/goals/run-mothership-session.md#work-alongside-external-agents-on-one-desktop),
[Flow](../software-knowledges/flows/work-with-agents.md),
[Agent artifact](../software-knowledges/artifacts/agent.md) and
[architecture](../architecture/README.md#agent-plane). This file records
why, what was checked and what is open. Nothing is committed.

## What existed

- desktopd already served a private JSON socket with a snapshot, an
  ordered event stream and Node commands; `SetNodeManager` and DOM-5
  reserved a place for an agent that holds a Node.
- The Panel had a command registry and an execution boundary independent
  of Slash, but inside the Panel's `main` package.
- Notifications are filed by Node; a Node can show an amber attention
  mark; Slash builds its rows from registry metadata.
- No agent identity, lifecycle, permission or external integration.

## Decisions

| Decision | Reason |
| --- | --- |
| desktopd is the agent gateway; the Panel only presents and executes what it owns | Agents must not depend on the presentation layer, and a Panel swap or crash must not drop their sessions |
| Move the registry to `internal/command` and add an access class per command; default human-only | One command list for Slash, the shell, desktopd and agents; a new command cannot leak to agents by omission |
| An agent's session connection is its presence; state carries who established it | Observed liveness and waiting are never confused with what an agent says about itself |
| Place an agent by the kernel's process tree (nearest window-owning ancestor) | No pairing step, and the Node shown is where the runtime really runs |
| An agent acts freely only in its own Nodes; view, cross-Node and system commands store the exact command and wait for approval | The person's view never changes behind their back, and what is approved is what runs |
| Refuse shell methods to processes inside a live agent's process tree | An agent's tools cannot approve for the human or bypass the policy by accident; stated plainly as not a sandbox |
| MCP over stdio as the integration boundary, plus a hook CLI | Documented by Codex, Claude Code, OpenCode and Hermes; no provider adapter needed |
| Present agents only through existing surfaces (Node-scoped notices, the amber Node mark, Slash) | The project requires an approved preview before new map or shell visuals; a preview is delivered instead |
| Window titles stay in the Panel | Existing privacy rule; agents get IDs, app IDs and Nodes |
| `systems volume` stays human-only; `nodes launch [node]` is one command with node access (2026-12-03) | The first opens a machine-wide board. The second runs at once in an agent's own Node and needs approval for any other, decided by the Node the command names |

Rejected: an agent socket in the Panel; a generic provider framework; a
task queue or memory in Mothership; signalling the runtime process to
interrupt it; publishing window titles; new native map visuals without
approval.

## Changed paths

- `internal/command/` (new): registry, validation, execution boundary.
- `internal/domainipc/agent_protocol.go`, `reduce.go` (new);
  `client_protocol.go`, `contract.go`: wire types, shared reducer, snapshot fields.
- `services/desktopd/internal/app/agents.go`, `agent_policy.go` (new);
  `service.go`, `subscription.go`, `delete.go`.
- `services/desktopd/internal/adapter/unixapi/agents.go` (new); `protocol.go`, `server.go`.
- `internal/agentbridge/` (new): client, bridge, MCP server, setup README.
- `cmd/mothership/agent.go` (new), `main.go`: `mothership mcp`, `mothership agent …`.
- `apps/panel/agents.go`, `agents_native.go` (new); `commands*.go`,
  `model.go`, `notification_native.go`, `tray_attention_native.go`,
  `native_linux.go`, `slash-ui.c`.
- `scripts/mothership-smoke-agent`, `mothership-demo-codex`,
  `mothership-agent-load` (new); `Taskfile.yaml` (`mothership:smoke-agent`).
- Docs: Goal, Flow, Agent artifact, architecture, IPC contract, indexes,
  and the [Agent presence preview](../software-knowledges/system/agent-presence-preview.html).

The WM is unchanged. The desktopd contract changed, so a running session
needs a new session, not a Panel swap.

## Evidence

Candidate `bin/candidates/build-Zf17bSMB`, built by `task mothership:candidate`
with every existing check passing.

| Check | Result |
| --- | --- |
| Go suites, also under the race detector (`-race -count=3`) | Pass |
| `panel:test-native`, `panel:test-slash` (new `/slash/agents`), WM C tests | Pass |
| `mothership:smoke-native`, `mothership:smoke-swap` | Pass: existing session start, Panel swap and rollback still work |
| `mothership:smoke-agent`, three runs on this candidate | Pass: real WM, desktopd and Panel; agent placed in Node Dev from the process tree; app launched into its own Node; denial; approval; self-approval refused through real `/proc`; question; guidance; stop; result; disconnect; six Panel notices |
| `scripts/mothership-demo-codex`, two runs, codex-cli 0.172.0 | Pass: 17 Mothership tool calls each; Codex placed in Dev, created Lab, launched window 2 there, asked, was answered, requested the view change, was approved, reported completed |
| `scripts/mothership-agent-load` against the previous build `build-7NMwi6Q6` | Idle per 8 s: WM 80 vs 100 ms, Panel 210 vs 220 ms. Storm of 25,763 status calls (3,220/s): desktopd 760 ms, Panel 560 ms, WM 250 ms; 209 calls refused by the rate limit; all parts alive |

Reading the load numbers: after any notification the previous build also
settles at about WM 250 ms and Panel 520 ms per 8 s, and its own toast
costs about 2.7 s of Panel CPU under software rendering. An agent notice
costs the same as that toast; the storm adds about 40 ms to the Panel and
nothing to the WM.

## Open

- Native acceptance on a real display: agent toast look and placement,
  the amber Node mark raised by an agent, Slash `agents` rows, input
  latency and frame pacing with agents connected. Headless runs use
  software rendering and prove none of these.
- Owner decisions listed in the [Flow](../software-knowledges/flows/work-with-agents.md#open-decisions)
  and the preview's open questions.
- Claude Code, OpenCode and Hermes are untested; Codex `notify` and Claude
  hooks reporting are implemented but not exercised with the real runtimes.
- Panel-down, slow-Panel and WM-restart behaviour is covered by unit tests
  only.
- A runtime must be given `XDG_RUNTIME_DIR`; Codex needs `env_vars` for it.
- Layout and window operations apply to the shown Node only, so an agent
  cannot arrange a hidden Node. That is the WM's existing rule.
- Observation outside this work: one unread notification leaves the Home
  shell redrawing at about 2.5 times its idle cost in the headless
  session, on the previous build as well.
