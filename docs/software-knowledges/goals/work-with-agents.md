# Work alongside external agents on one desktop

**Status:** implemented 2026-11-30 for owner review. The richer map and
panel visuals in the [Agent presence preview](../system/agent-presence-preview.html)
are proposals and are not built.

A person who runs agent runtimes such as Codex or Claude Code needs them to
work on the same desktop without taking it over: to see where each agent
is and what it is doing, to answer it without hunting for its window, and
to stay in charge of their own view. An agent needs to read the desktop
and act on it through the same commands the person uses. Mothership owns that environment. The runtime owns the agent
session and its model.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-AGENT-1 | An agent runtime started inside Mothership connects with a documented local interface and appears as an agent in the Node its window is in, with no manual pairing. | [F-AGENT-1](../flows/work-with-agents.md#f-agent-1) |
| G-AGENT-2 | The agent reads Nodes, windows, the person's view, commands, agents and requests as structured state that updates by event, and never needs the screen. | [F-AGENT-2](../flows/work-with-agents.md#f-agent-2) |
| G-AGENT-3 | The agent prepares its own Node, including launching apps into it, while the person keeps working elsewhere and their view does not change. | [F-AGENT-3](../flows/work-with-agents.md#f-agent-3) |
| G-AGENT-4 | Anything that changes the person's view, another Node or the machine happens only after the person approves that exact command. The agent and its tools cannot approve for them. | [F-AGENT-4](../flows/work-with-agents.md#f-agent-4) |
| G-AGENT-5 | The person sees an agent arrive, need them, finish, fail and leave on the surfaces they already use, and answers, steers, stops or dismisses it from Slash in any view. | [F-AGENT-5](../flows/work-with-agents.md#f-agent-5) |
| G-AGENT-6 | A stalled, flooding or vanished agent, a restarted Panel and a restarted WM leave the desktop usable and the agent's record truthful. | [F-AGENT-6](../flows/work-with-agents.md#f-agent-6) |
| G-AGENT-7 | One real runtime completes the whole path. | [F-AGENT-7](../flows/work-with-agents.md#f-agent-7) |
| G-AGENT-8 | A person gives Home one goal, follows the participating Nodes and their handoffs on the Map, and accepts or revises the exact result when the goal requires review. | [Home Comms](../flows/work-with-agents.md#home-comms) |
| G-AGENT-9 | A person can ask Home what is open, launch installed apps, organize Nodes and windows, and control available media through Comms. Every change shows the exact action for approval. | [Use the desktop from Comms](../flows/work-with-agents.md#use-the-desktop-from-comms) |

Rules and permissions: [Agent](../artifacts/agent.md). In Home Comms, the
operator can talk to a provider-backed personal agent, inspect delegated
work on the fleet, and switch the Home provider without interrupting a
ship. See the [Home Comms flow](../flows/work-with-agents.md#home-comms).
Model hosting, agent memory management, runtime sandboxing, remote and
cross-user access remain outside this scope.
