# Agent

**Status:** implemented 2026-11-30 for owner review. The rules below are
enforced by desktopd and covered by its tests; the Flow lists what is still
unverified on a real display.

Serving part: [desktopd](../../../services/desktopd/README.md).
An Agent is an external program that takes part in the desktop through its
own session: Codex, Claude Code or any runtime that speaks the
[agent contract](../../architecture/desktopd-client-ipc.md#agent-sessions).
For an independently started agent, Mothership owns the environment and
the connection to it. [Home Comms](#home-comms) also supports managed
provider sessions. The provider owns the model, runtime, credentials,
native transcript and tool execution.

Owns: the agent's identity for the session, its lifecycle state, the Node
it works in, its open request to the human, the messages the human sends
it, and the decision whether a command it asks for runs.
Does not own: the runtime process, its credentials and sandbox, what the
agent reads or writes on disk, Node membership rules
([Domain](domain.md)), window identity ([Window](window.md)) or how the
shell draws any of this.

## Identity and place

| Rule | Invariant or allowed change |
| --- | --- |
| AG-1 | An agent exists while its session connection is open. desktopd assigns the ID (`codex-1`), unique for the daemon's lifetime. Name and runtime are labels the agent supplies; neither grants anything. At most eight sessions are live. |
| AG-2 | desktopd reads the peer's process from the kernel. The nearest ancestor that owns a mapped window places the agent: that window is its host window and, when the window's Node is named, the Node it works in. An agent outside every window starts with no Node. |
| AG-3 | An agent works in at most one Node. It may attach itself to a Node it created in this session or to its host window's Node. Any other Node needs the human's approval. The human can attach or detach any agent. |
| AG-4 | A live agent attached to a Node blocks deleting that Node, also with Force ([DOM-5](domain.md#delete-a-named-node)). Deleting never stops an agent. A disconnected agent blocks nothing. |
| AG-5 | When the session ends, the agent becomes `disconnected`, its open request is cancelled and undelivered messages are dropped. The record stays for ten minutes or until the human dismisses it. The same runtime process reconnecting in that time gets its ID and Node back. |

## Lifecycle

| State | Who establishes it | Meaning |
| --- | --- | --- |
| `connected` | Mothership | The session is open and nothing has been reported. |
| `idle`, `working`, `completed`, `failed` | The agent, or its runtime's hooks | Reported, with an optional activity line and task. |
| `waiting_input` | Mothership while the agent's question is open; otherwise the runtime's hooks | The agent waits for the human. |
| `waiting_approval` | Mothership | A command or attach request waits for the human's decision. |
| `disconnected` | Mothership | The session connection closed. |

Every record carries `source`: `mothership` (observed), `runtime` (the
runtime's lifecycle hooks, matched by process tree) or `agent`
(self-reported). An open request keeps the observed waiting state until it
is settled; the agent then returns to what it last reported. Text is
flattened to one line and bounded before it is published. Activity-only
updates are published at most five times a second per agent, and more
than twelve state changes a second are refused.

## Who may do what

An agent asks for a registry command by name
([command registry](../../architecture/README.md#user-commands)). The
command's access class decides:

| Access | Commands | For an agent |
| --- | --- | --- |
| human | Boards, settings, screenshots, lock, radio power, volume, history, loadout preferences, `nodes sleep` and `nodes wake`, every `agents` command | Refused. These open or steer a surface for the person at the seat. |
| node | `apps`, `terminal`, `files`, `nodes launch`, `nodes silent` | Runs at once in the Node it works in or created. Another Node needs approval. A command that names a Node in its arguments acts on that Node and is authorized against it, whatever Node the call came from. |
| fleet | `nodes new`; `nodes rename`, `nodes delete`; `windows move`, `windows home` | Creating up to four Nodes runs at once. Rename and delete run at once only for a Node it created. A window moves at once only between its own Nodes. Everything else, and `nodes force-delete` always, needs approval. |
| view | `home`, `nodes connect`, `windows` (focus), `layout`, `windows next`, window close, minimize, restore, maximize, float, pin and reorder | Always needs approval: it changes what the human sees or where keys go. |
| system | `systems mute`, `systems mic-mute`, `media` transport | Always needs approval, and runs only where the person could run it. |

| Rule | Invariant or allowed change |
| --- | --- |
| AG-6 | A command the policy does not allow outright opens an approval request that stores the exact command and arguments. On approval desktopd runs that stored command, not a new submission. The request stays open until it has run, and the agent learns the result with the decision. |
| AG-7 | An agent has one open request. A newer one replaces it. A request expires after ten minutes without an answer and the agent is told. |
| AG-8 | An approved or allowed command runs through the same operation as the human's: desktopd for Node and view changes, the Panel for the commands it owns. The existing rules still apply, such as renaming only on Home or laying out only the shown Node. |
| AG-9 | A process in a live agent's process tree may read state and use the agent methods only. Every other desktopd method, including approving a request, is refused for it. |
| AG-10 | A new registry command is human-only until it is given another access class. |

The process-tree checks keep an agent and its tools from acting as the
human by accident or by simple misuse. They are not a sandbox: a program
running as the same user can leave its process tree. Isolation stays with
the agent runtime's own sandbox, which Mothership does not weaken. See the
[trust boundary](../../architecture/README.md#agent-plane).

## What an agent can observe

The same snapshot and event stream as any client
([local client contract](domain.md#local-client-contract)): Nodes, live
windows with ID, app ID, process ID, Node and mapping, the acknowledged
view and layout, loadouts, agents and open requests. Not available:
window titles (they stay in the Panel), the keyboard target, pixels,
notification text and anything on the machine-wide boards.

Verification: [Work with agents](../flows/work-with-agents.md).


## Home Comms

A managed assignment binds an objective and attempt to a Node identity,
a configured work directory, and one provider. Its native session ID is
opaque and never moves between providers. Home has its own independent
session per provider. The operator can switch Home between turns. A ship
can keep working through the switch.

- Home may start work during an operator turn or extend that same goal when a ship reports back. A follow-up is bound to the source event, original goal and current evaluation. Ship reports count as evidence. Only Home can delegate. At most four ship turns run at a time, and a
  canonical work directory admits one managed turn at a time.
- A native provider permission request identifies one live attempt and one
  decision. A stopped, replaced, expired or recovered request cannot
  approve a new attempt.
- A stop becomes confirmed when the provider confirms it; disconnects and
  restarts can leave an unknown outcome. Retry is explicit and stays
  within the original provider and workspace.
- A direct operator turn can read the desktop and request commands with an
  agent access class. A follow-up from a ship report has no desktop access.
  Comms asks for approval of every desktop change. The command, arguments,
  target Nodes, view and WM session are fixed when the request opens. The
  Panel refuses a stale context and applies the same command checks as Slash.
  Home learns whether the command ran. A launch accepted by the Panel can
  still be waiting for a new window to map.
- Model and reasoning settings remain provider-native. The application
  stores choices by provider and passes supported values through.

A goal decision records the exact revision the operator saw. Acceptance keeps the returned evidence. Feedback and answers append to the journal and resume that goal. A returned text artifact can include a bounded snapshot and digest from the assigned workspace. Later edits leave that recorded version intact.

[Home Comms flow](../flows/work-with-agents.md#home-comms) ·
[Technical contract](../../architecture/README.md#home-comms)
