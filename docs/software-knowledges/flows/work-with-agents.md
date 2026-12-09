# Work with agents

**Status:** implemented 2026-11-30 for owner review. Verified by unit
tests, a headless session smoke and one real Codex run (see
[Verification](#verification)). Not yet verified on a real display: the
look and placement of agent toasts, the amber Node mark raised by an
agent, and the `agents` rows in Slash. New map and panel visuals are only
proposed in the [Agent presence preview](../system/agent-presence-preview.html).

Supports [Work alongside external agents](../goals/run-mothership-session.md#work-alongside-external-agents-on-one-desktop).
[Agent](../artifacts/agent.md) owns the rules; the
[agent contract](../../architecture/desktopd-client-ipc.md#agent-sessions)
owns the wire format. Setup for a runtime is in the
[bridge README](../../../internal/agentbridge/README.md).

Trigger and preconditions: an agent runtime runs in a Mothership session
and starts `mothership mcp` as its MCP server.
Participants: the runtime and its bridge, desktopd, the Panel, the WM and
the person.
Local transaction or state change: desktopd owns the agent record, its
request and the decision to run a command. The Panel only presents them.
Failure and recovery: see [F-AGENT-6](#f-agent-6).

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Connect | Bridge → desktopd | Open one session connection. desktopd assigns the ID and places the agent from the process tree ([AG-2](../artifacts/agent.md#identity-and-place)). Closing the connection is the disconnect. |
| Observe | Bridge ← desktopd | Subscribe once and fold events into a local view. Tools answer from that view; nothing polls. |
| Report | Bridge → desktopd; runtime hook → desktopd | The agent reports its state and one activity line. A runtime hook reports with `mothership agent report` and is matched by process tree, so the record says who established the state. |
| Organize | Bridge → desktopd → Panel | Ask for a registry command. An allowed one runs at once: desktopd runs Node changes itself and relays the commands the Panel owns, such as launching an app into the agent's Node. The person's view stays where it is. |
| Ask | Bridge → desktopd → Panel | A question, or a command that needs approval, opens one request. desktopd shows the agent as waiting. The Panel logs a notice in the agent's Node, shows its toast in any view unless toasts are off or the Node runs silent, and marks the Node as needing attention. |
| Decide | Person → Panel → desktopd | Choose **Approve** or **Deny** on the request in the toast or Notices board. The Panel submits the exact request ID shown. Slash and the terminal continue to support decisions and answers. An approved command runs as stored, then the request closes and the agent gets the decision and the result together. |
| Steer | Person → Panel → desktopd | `/agents tell`, `stop`, `resume`, `attach`, `detach`; `/agents <id>` goes to the agent's window. Messages reach the agent with its next call or wait. Interrupt is a request to the agent, not a signal to its process. |
| Result | Bridge → desktopd → Panel | The agent reports `completed` or `failed` with a result line; the Panel logs it in the agent's Node. |
| Leave | Bridge, or Person → desktopd | The session closes: the record turns `disconnected`, then expires. `/agents disconnect` ends a session and removes the record at once. |

## What the person sees

Agent presence uses surfaces the shell already has; nothing new is drawn.

- **Notices board and toast.** Arrival, a request, a wait in the
  runtime's own window, the result, a failure and the disconnect are
  notices from the agent, filed under the Node it works in (Home when it
  has none). Progress while working is not a notice. Approval notices show
  the command and the request number, with a direct decision on the open
  request. Input requests name the Slash command that answers them.
- **Node attention.** While an agent waits for the person, its Node shows
  the existing amber attention state on Home
  ([HUD language](../system/center-map-ui.md#hud-language)).
- **Slash.** `agents` commands complete agent IDs; each row reads
  **Name · Node · state · activity**. `approve`, `deny` and `answer` list
  only agents that wait for that reply.

### F-AGENT-1

Start the runtime in a terminal window in Node Dev. Its bridge connects
and `mothership agent list` shows the agent in Dev, state `connected`,
source `mothership`, with no setup beyond the runtime's MCP entry. Start a
second runtime outside any window: it connects with no Node.

### F-AGENT-2

The agent reads state once and gets its own record, the person's view,
every Node with its windows and agents, and the Inbox. Open, move and
close a window and switch Nodes as the person: the agent's next wait
reports each change without another state read. Window titles are absent.

### F-AGENT-3

With the person on Home or in another Node, the agent creates Node Lab,
attaches to it and launches an installed app into it. The window appears
in Lab, the person's view does not change, and no approval is asked.
Launching into a Node that is not its own asks for approval.

### F-AGENT-4

The agent asks to connect the person to Lab. Nothing changes until the
person approves; then the view switches and the agent learns the result.
Deny a second request: nothing changes and the agent is told. From the
agent's own process tree, `mothership agent approve` and a direct desktopd
`delete` are both refused. A human-only command is refused without a
request. While the agent is attached to a Node, deleting that Node is
refused with the agent's name.

### F-AGENT-5

Each of arrival, question, approval request, result and disconnect adds
one notice under the agent's Node. Answer the question with `/agents
answer`, send guidance with `/agents tell` and a stop with `/agents
stop`: the agent receives all three, and the record shows **stop
requested** until the agent reports it stopped.

### F-AGENT-6

- A storm of status calls is coalesced and rate limited; other clients
  keep their subscriptions and the Panel and WM do no extra work.
- Close the runtime mid-request: the request is cancelled, the Node's
  attention clears, the record shows `disconnected`, and the Node can be
  deleted again.
- Restart the bridge under the same runtime: it gets its ID and Node back.
- With the Panel down, Node commands still run and Panel-owned commands
  fail with `shell_unavailable`. A Panel that does not answer in five
  seconds yields `outcome_unknown`, never success. A replacement Panel
  takes over the relay without a desktopd restart.
- After a WM restart, a command carrying the earlier session's window ID
  is refused as stale.
- A request with no answer expires after ten minutes and the agent is told.

### F-AGENT-7

Codex CLI, started inside a window of Node Dev, uses only the Mothership
tools to read the desktop, create and attach to Lab, launch an app there,
ask the person a question, request the switch to Lab, and report the
result. A stand-in for the person answers and approves with
`mothership agent`.

## Verification

- `task desktopd:test`, `task panel:test`, `task panel:test-native`,
  `task panel:test-slash`: policy matrix, session lifecycle, approvals,
  process-tree guard, relay, limits, expiry, the bridge over MCP, Panel
  notices and Slash rows. Race detector clean on the Go suites.
- `task mothership:smoke-agent CANDIDATE=…`: F-AGENT-1 to F-AGENT-5 and
  the disconnect in a headless session against the real WM, desktopd and
  Panel, with the kernel's process tree. Passed 2026-11-30.
- `scripts/mothership-demo-codex CANDIDATE [OUTPUT_DIR]`: F-AGENT-7 with
  codex-cli 0.172.0. Passed 2026-11-30: 17 tool calls, question answered,
  view change approved, window launched into Lab.
- `scripts/mothership-agent-load CANDIDATE [BASELINE]`: F-AGENT-6 load.
  2026-11-30, software rendering, 8 s windows: idle is unchanged from the
  previous build (WM 80 vs 100 ms, Panel 210 vs 220 ms). At about 3,200
  status calls a second desktopd used 760 ms, the Panel 560 ms against
  520 ms with one unread notice, and the WM was unchanged.

Unproved: everything on a real display and GPU, a nested COSMIC session
and a native login; Panel-down and WM-restart cases beyond unit tests;
Claude Code and other runtimes, which use the same bridge.

## Open decisions

- Whether an agent's request should toast in every view (implemented), or
  follow **Show toasts**.
- Whether an agent wait should raise the Node's amber attention state
  (implemented), which until now meant a System Tray item.
- Which, if any, of the [preview](../system/agent-presence-preview.html)
  proposals to build: an agent compartment on ship tags, agent rows in
  Node Detail, actions on the request toast, a mark inside a Node.
- Whether desktopd should publish window titles to agents. They stay in
  the Panel today.

## Home Comms

Open **Comms** on Home with **C** or `comms` in Slash. Select a
provider and send an ordinary question. The conversation stays in the
left bay and the fleet remains usable on the right. Clear work can be
delegated directly from the conversation to configured workspaces.

Open **Options** next to the selected provider. **Model** and **Effort**
stay visible. **Advanced** reveals **Mode** and **Speed**. Open a choice
list inside Comms without shifting the form or composer. Custom choices
show their text field. **Apply** saves the provider settings, while
**Cancel** discards the edits. The completion policy list also opens
inside Comms and preserves the message draft. Escape closes an open choice
list first.

| Step | Executor | Observable outcome |
| --- | --- | --- |
| Talk | Operator → desktopd → Home session | A message appears once and the reply streams in place. An ordinary reply creates no ship work. |
| Delegate | Home tool → desktopd → ship provider | Desktopd commits an attempt before starting the provider. The row in Comms selects the same Node and route as its tag on the fleet. Up to four ships can run while Home accepts more messages. |
| Inspect | Operator → Panel | Select a ship to see its Detail. Open its activity to review the assignment and provider events. Draft text stays in Home. |
| Decide | Operator → desktopd → provider | Approve or deny the exact live request. Stop one turn independently. Retry a failed or interrupted attempt, or send guidance for a new turn in the same workspace. |
| Follow a goal | Operator → Map | Open the goal, select a participating ship and inspect its exact task, attempt and returned report. The handoff and state remain readable with motion off. |
| Evaluate | Ship → desktopd → Home | A returned result or failure wakes Home for the original goal. Home can delegate another distinct check or send a revision for verification. Progress alone updates the view. Once the available checks are exhausted, Home records the evidence and asks for the missing information in Comms. |
| Finish | Home → operator | Choose the completion mode at dispatch or let Home choose. A goal set to automatic can close on a ready evaluation. For human review, read the returned version, accept it or give feedback in Comms. An answer or revision continues the same goal. Tool permission applies only to the requested action. |
| Switch | Operator → desktopd | After Home settles, select the other provider. Home keeps its conversation, each provider keeps its native history and ships finish with their original provider. |
| Restart | desktopd → Panel | Restore the conversation and attempts. A cut-off turn reports an unknown outcome and waits for the operator to retry. |

### Use the desktop from Comms

| Step | Executor | Observable outcome |
| --- | --- | --- |
| Observe | Home → desktopd | On an operator turn, Home reads the current view, Nodes and live window IDs and discovers the existing agent commands. It needs no ship workspace. |
| Request | Home → desktopd → Comms | A request shows the command, arguments and destination. For example, ask Home to open Brave or move a window to a named Node. |
| Decide | Operator → desktopd | Approve runs the displayed command once. Deny, expiry, withdrawal before dispatch or a stale desktop context leaves the action unrun. If the session stops after dispatch, check the result before asking again. |
| Report | Panel → desktopd → Home | The Panel runs the command through the same dispatcher as Slash. Home reports its result and can check the live windows for a launch. |

The [Agent rules](../artifacts/agent.md#home-comms) define the permission and
scope. App launch uses the [installed app policy](../system/app-launch.md).

[Candidate setup](../../../services/desktopd/README.md#home-comms) ·
[Approved Comms and Map flow](../../explorations/home-operations-audit/concept.html)
