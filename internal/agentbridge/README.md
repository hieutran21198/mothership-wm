# Agent bridge

`mothership mcp` is a stdio [MCP](https://modelcontextprotocol.io) server
that lets one agent runtime take part in the Mothership session it runs
in. It holds the agent's desktopd session, keeps the desktop state current
from the event stream, and exposes seven tools. All rules live in desktopd;
see the [Agent artifact](../../docs/software-knowledges/artifacts/agent.md)
and the [flow](../../docs/software-knowledges/flows/work-with-agents.md).

| Tool | Use |
| --- | --- |
| `mothership_state` | Own record, the person's view, Nodes with windows and agents, Inbox, open requests, changes since the last look |
| `mothership_commands` | Commands the agent may request, with arguments and access |
| `mothership_run` | Run one command; answers `Done.` or `Approval pending` |
| `mothership_status` | Report `idle`, `working`, `completed` or `failed` with an activity line |
| `mothership_attach` | Choose the Node to work in |
| `mothership_ask` | Ask the person a question or for a decision |
| `mothership_wait` | Wait for the person or for the desktop to change (at most 50 s) |

The bridge finds desktopd through `XDG_RUNTIME_DIR`, which every program
started inside a Mothership session already has. Outside a session the
tools answer that Mothership is not running; the runtime keeps working.
Use the absolute path of the `mothership` binary of the running build
(`MOTHERSHIP_BUILD` in the launcher's output).

## Codex CLI

Verified with codex-cli 0.172.0. Add to `~/.codex/config.toml`:

```toml
[mcp_servers.mothership]
command = "/absolute/path/to/mothership"
args = ["mcp"]
# Codex gives MCP servers a reduced environment; the bridge needs this one.
env_vars = ["XDG_RUNTIME_DIR"]
```

Codex applies its own approval policy to MCP tool calls. `codex exec`
cannot ask and refuses them ("MCP tool call requires approval, but approval
policy is never") unless you pre-approve the server with
`default_tools_approval_mode = "approve"`. That is Codex's approval,
separate from Mothership's: commands that change your view or another Node
still wait for you on the desktop.

Not verified: reporting turn ends from Codex itself with
`notify = ["/absolute/path/to/mothership", "agent", "report", "idle"]`.
`mothership agent report` accepts a trailing JSON payload and uses its
`last-assistant-message` as the activity line.

`scripts/mothership-demo-codex CANDIDATE [OUTPUT_DIR]` runs a complete
session against a headless candidate and keeps the transcript.

## Claude Code

Not verified end to end; it uses the same server.

```sh
claude mcp add mothership -- /absolute/path/to/mothership mcp
```

Hooks can report what the runtime observes, for example in
`.claude/settings.json`: `Notification` →
`mothership agent report waiting_input "Waiting in the terminal"`, `Stop` →
`mothership agent report idle`, `UserPromptSubmit` →
`mothership agent report working`. A hook is matched to its agent by
process tree and is recorded with source `runtime`.

## Other runtimes

Any MCP client that starts a stdio server works the same way. Pass
`--name` and `--runtime` (or `MOTHERSHIP_AGENT_NAME`,
`MOTHERSHIP_AGENT_RUNTIME`) when the client does not identify itself. A
client that cannot use MCP can speak the
[socket contract](../../docs/architecture/desktopd-client-ipc.md#agent-sessions)
directly.

## The person's side

Slash `agents …` in any view, or in a terminal:

```sh
mothership agent list
mothership agent approve codex-1
mothership agent answer codex-1 Use SQLite
mothership agent tell codex-1 Start with the changelog
mothership agent interrupt codex-1
```

These are refused when run from inside the agent's own process tree.
