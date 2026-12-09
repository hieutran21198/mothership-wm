# Mothership personal agent

**Product review proposal · 30 November 2026 · supersedes the operator flow of [Command Center](command-center.md)**

Home is the home of one persistent personal agent. The person talks to it. When the conversation turns into work, the agent hands that work to a ship and keeps talking. Results come back into the same conversation. The fleet map shows where work is happening. Delegation is something the agent can do. It is not a screen the person has to operate.

Review the [interactive prototype](personal-agent-prototype.html). It runs a real command → event → projection pipeline. Only the provider transport is mocked.

## What changed from Command Center

| Command Center (earlier today) | Personal agent (this proposal) |
| --- | --- |
| Open a Coordinator overlay from Slash, write an objective, review destinations, then dispatch. | Talk. The agent decides when something becomes a task, picks or creates the ship and dispatches it. Ordinary conversations stay ordinary. |
| Objective → Assignment → Attempt, shown in an objective overview. | One conversation. Each delegated task is one line in the conversation, expandable on demand. Attempts stay internal. |
| A human reviews the returned evidence and completes the objective. | The agent reads the result. It reports, proposes a follow-up or asks. The person can open the ship's own conversation at any time. |
| The coordinator is a temporary surface. | The conversation is always on Home, next to the fleet. The ship conversation opens only on demand. |

Kept from Command Center: the T3 Code engineering patterns, desktopd as the control plane, durable intent before I/O, exact request routing, reconciliation after restart, one active task per ship, and provider-owned transcripts and sign-in. See the [T3 Code audit](command-center-t3code.md) and the [provider research](command-center-research.md).

## Reference: ChatGPT dots

OpenAI launched dots on 29 Sep 2026: always-on agents inside ChatGPT. Facts that shape this proposal:

- **One named agent reached in one conversation.** Background tasks are added "without managing separate threads".
- **Each task has its own conversation.** It does not automatically receive the whole chat. Results and proactive updates appear in the main conversation.
- **Approvals are per-action rules:** allow, ask, or block. Pending approvals appear inside the affected task.
- **The memory is a set of notes, "not a complete transcript".** Users cannot view or delete individual dot notes. Mothership should not copy that gap.
- **A completed run does not by itself confirm the result.** The agent has to evaluate it.

Sources: [Introducing dots](https://openai.com/index/introducing-dots/), [Tasks and memory](https://learn.chatgpt.com/docs/dots/tasks-and-memory), [Getting started](https://help.openai.com/en/articles/20001530-getting-started-with-your-dot), [Privacy FAQ](https://help.openai.com/en/articles/20001529-dots-privacy-security-and-safety-faqs). The DevDay launch venue is unverified.

## Home experience

- **Conversation column.** It sits on the left of the Home frame as one analog glass panel and is always present on Home. The fleet keeps the rest of the frame. A routine answer adds text only, with no cards and no controls.
- **Delegated work.** A task appears as one line under the agent message that mentions it most recently: ship, title, state. Clicking the line expands it to show the latest milestone, evidence, provider and attempt, with **Open ship** and **Stop**. Older messages do not repeat the line.
- **Decisions.** An approval or a proposed follow-up is a short question from the agent with one or two buttons, such as **Allow / Deny** or **Run integration suite / Not now**. Answering in words works too ("yes, go ahead").
- **Inspection.** **Open ship** or a click on the ship opens that ship's own conversation over the fleet: the provider-native history, auto-allowed actions, policy errors, and a box that redirects a running turn. Esc closes it.
- **Map.** A delegation sends a comms pulse and a packet from Mothership to the ship. A new ship is summoned. A result sends a packet back. A waiting ship shows the approved amber `!`. Drones show sessions: cyan with thrust while working, amber while waiting, dim when idle. Progress never animates the map.
- **No dashboards.** There is no mission list, task form, roster panel or telemetry. `/agents` in Slash remains the full list.

Visual detail follows the [shell design](../software-knowledges/system/shell-design.md). Native review against the [fleet contract](../software-knowledges/system/center-map-ui.md) is still pending.

## Conversational delegation, step by step

| # | What the person sees | Underneath (prototype event names) |
| --- | --- | --- |
| 1 | Talks to Mothership. | `conversation.user_message` wakes the Home session. |
| 2 | The agent says it is handing the work out. | The Home session calls `ships.find`, then `ships.create` if no ship fits (a new worktree and provider), then `delegate`. |
| 3 | A task line appears; a packet flies to the ship. | The decider checks the policy, the duplicate key and whether the ship is busy, then commits `delegation.committed`. The intent is durable before any I/O. |
| 4 | — | The effect reactor reuses the ship's session or starts one (`session.started`), then starts the turn (`task.started`). |
| 5 | Keeps talking about other things. | Provider events normalize to milestones (`task.progress`, at most one per 1.5 s). They never wake Home. |
| 6 | A ship asks to push; the agent relays the question. | Routine actions are auto-allowed by the autonomy policy and logged in the ship transcript. A push opens `task.request_opened`, which wakes Home. The answer is bound to the exact request ID and attempt. |
| 7 | The result arrives in the conversation. | `task.completed` wakes Home with a digest. The agent evaluates it and may propose a follow-up in the same session. |
| 8 | Failure or restart: the agent explains and offers to resume. | `task.failed` or the restart path. A resume is a new attempt on the saved native session (`task.retry_committed`). |
| 9 | "Stop the billing one" or **Stop**. | `task.interrupt_requested`, then `task.interrupted` only when the provider confirms. An open request closes with it. |

## Context and memory

| State | Owner | What enters a Home turn |
| --- | --- | --- |
| Personal memory | Saved notes with source and date. The person can see and delete each note. | Retrieved notes only (the prototype matches keywords; production uses relevance search). |
| Conversation history | Home messages in the durable log. | A rolling summary of older topics plus the last six messages. |
| Ship working context | The ship record: repo, worktree, provider, sessions. | A one-line catalog entry per ship, only when the agent must choose one. |
| Provider session history | The provider (Codex thread, Claude session). Mothership stores the native ID. | Nothing. The person opens it from the ship. |
| Delegated task state | `task.*` milestones in the durable log. | A digest of the tasks that woke this turn. |
| Durable results | `task.completed` with a summary and evidence references. | The summary, when the result wakes the agent. |

This follows the patterns the providers document: a small always-loaded index with details on demand, retrieval only when relevant, summaries plus recent turns verbatim, and a separate thread per task. Sources: [Claude memory tool](https://platform.claude.com/docs/en/agents-and-tools/tool-use/memory-tool), [compaction](https://platform.claude.com/docs/en/build-with-claude/compaction), [Claude Code memory](https://code.claude.com/docs/en/memory), [Codex app-server](https://learn.chatgpt.com/docs/app-server), [ChatGPT memory FAQ](https://help.openai.com/en/articles/8590148-memory-faq), [Letta](https://www.letta.com/blog/agent-memory).

The Home session itself uses the provider's native compaction and resume. Mothership rebuilds the context from the log only when it has to start a fresh Home session.

## Autonomy and guards

| Guard | Rule |
| --- | --- |
| Autonomy policy | Reads, edits and tests inside the ship's worktree run without asking. Push, deploy, delete and anything that leaves the machine asks the person. Desktop commands keep the [Agent policy](../software-knowledges/artifacts/agent.md#who-may-do-what). |
| Recursive delegation | Only the Home session holds `delegate`. A ship session that tries it gets a tool error, and the rejection is logged. |
| Duplicate dispatch | Each delegation carries a key derived from the wake event. A repeated key is rejected. |
| One task per ship | A busy ship rejects a second dispatch. The agent picks another ship or creates one. |
| Wake budget | Home reasons only on a user message, a result, a failure, an escalated request or a restart. Progress and auto-allowed actions never wake it. Several wakes are coalesced into one turn. |
| Stale decisions | An approval that is bound to an earlier attempt or a closed request is rejected. |
| Restart | Live turns that were cut off are marked interrupted with an unknown outcome. Nothing re-sends by itself. The agent offers to resume. |

## Engineering shape

- **Home agent.** A provider-backed session: the Claude Code Agent SDK or Codex app-server, chosen by the person and signed in through the provider's supported login. Mothership-native tools reach it over the existing `mothership mcp` bridge, extended with `ships.find`, `ships.create`, `delegate`, `task.status`, `task.interrupt`, `task.resume`, `memory.search` and `memory.save`. Mothership does not build a harness.
- **Control plane in desktopd.** Typed commands go to a deterministic decider. The decider writes a durable log, then projections, then a bounded revision on the existing subscription. Effect workers drive the provider adapters. The native coordinator preview already has the journal, the attempt model and stale-callback rejection to build on.
- **Ship sessions.** One provider adapter per runtime with the verified operations: start, resume, send, steer, respond, interrupt, reconcile. The provider keeps transcripts and credentials.
- **Panel.** It renders the conversation and task lines from the projection and submits commands. The WM has no agent policy.

## Assumptions this revises

- [Agent artifact](../software-knowledges/artifacts/agent.md): "Mothership does not start, prompt … the runtime". Starting and prompting ship sessions is now in scope.
- [Work alongside external agents](../software-knowledges/goals/run-mothership-session.md#work-alongside-external-agents-on-one-desktop): orchestration, task queues, agent memory and a chat surface are listed as out of scope. They come into scope. External agents connecting over MCP stay supported.
- [Command Center](command-center.md): the Slash-opened coordinator and the Objective → Assignment workflow become internal or are removed.
- The Fleet Ops board and on-ship request cards in [home-agent-ops-preview.html](../software-knowledges/system/home-agent-ops-preview.html) are superseded by the conversation.

## Prototype

Open [personal-agent-prototype.html](personal-agent-prototype.html) in a browser from the repo. The **Try** prompts follow the review script:

1. Talk with no delegation.
2. Delegate to an existing ship and reuse its session.
3. Delegate work that needs a new ship and a new worktree.
4. Keep talking while both run.
5. Approve a push.
6. Receive a result and accept the proposed follow-up.
7. See a ship fail and resume it.
8. Ask for status.
9. Stop a task.

**Restart Mothership** reloads the page and recovers from the stored log. **Under the hood** shows the live event log, the exact context of the last Home turn, the guards and the memory.

**Mocked:** the Home model's reasoning (keyword-scripted replies and tool calls), the provider transports (scripted runs), and memory retrieval (keyword tags).

**Real in the page:** the command decider and its rejections, the durable event log, the projections, the effect reactor, the wake policy and its coalescing, the autonomy policy, the exact-ID approvals, interrupt, resume and restart recovery.

**Validated** 2026-11-30 by driving the page headlessly in jsdom through all nine steps and a restart. Results:
- No page errors.
- One recursive delegation was rejected.
- Six progress events were recorded, and none of them woke Home.
- Fifteen Home turns ran.
- A restart left the cut-off task stopped with **Resume it** offered. Resuming worked, and a later stop was confirmed.

**Not covered:** a real browser run by the owner, native GTK, real providers.

## Decisions for the review gate

1. Is a conversation column that is always present on Home right? Or should it open on demand and leave the fleet full-frame?
2. Which provider powers the Home session first: Claude Code (Agent SDK) or Codex app-server?
3. Is the autonomy default right? Proposed: ship-local read, edit and test are allowed; anything leaving the machine asks.
4. Should the agent create ships, meaning Nodes plus worktrees, without asking, or ask once per new ship?
5. Is it approved to revise the Agent artifact and the Goal boundary listed above before any native work?
