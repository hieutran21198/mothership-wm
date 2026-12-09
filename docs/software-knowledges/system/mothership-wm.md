# Mothership

A desktop built for humans and AI agents to work together. The
[README](../../../README.md) carries the product statement. This page states
what each principle commits the product to, who takes part, and which part
owns each commitment. The [architecture](../../architecture/README.md) owns
technical boundaries and their rationale.

**Status:** direction set by the owner 2026-12-03. The commitments below
interpret it for review; they do not add behavior beyond the linked Goals.

## Direction

| Principle | Commitment | Owner |
| --- | --- | --- |
| Native | Applications are ordinary Wayland clients and keep their own toolkits, windows and files. Mothership adds no browser adapter or app wrapper. | WM; [Window](../artifacts/window.md) |
| Home-first | Home is the one space to navigate, notice and coordinate: the fleet of Nodes, their state and attention, the agents at work and Comms. | Panel; [Home fleet UI](center-map-ui.md) |
| Keyboard- and command-driven | A user action is a named command in one registry, reachable from the keyboard and Slash. Shell controls run the same command or operation. | `internal/command`; [Command Center](../goals/manage-windows.md#organize-open-windows-from-slash) |
| Agents have their own seats | An agent is a participant with its own session, identity, state and Node. It reads structured state and acts through the same commands as the human, without taking the human's input, focus or view. A change outside its seat waits for the human's approval. | desktopd; [Agent](../artifacts/agent.md) |
| Connect, don't replace | Mothership does not host models, run agent harnesses or replace the user's tools. Codex, Claude Code and other runtimes connect through `mothership mcp`; each keeps its own model, credentials, sandbox and transcript. | [agentbridge](../../../internal/agentbridge/README.md) |
| Desktop first | Mothership is a complete desktop with no agent connected. A stalled, failed or missing agent never stops window management or the human's work. | WM, Panel |
| Shared goals | A person gives Home one goal and follows the participating Nodes, agents and handoffs to an exact result they accept or revise. | desktopd, Panel; [Home Comms](../flows/work-with-agents.md#home-comms) |

A **seat** is a product term for an agent's place on the shared desktop. It
is not a Wayland `wl_seat`: an agent gets no pointer or keyboard and never
needs the screen ([G-SESSION-AGENT-2](../goals/run-mothership-session.md#work-alongside-external-agents-on-one-desktop)).

## Participants

| Actor | Purpose | Boundary |
| --- | --- | --- |
| Human | Directs the work, owns their view and approves changes outside an agent's seat | Uses keyboard, Slash, Home and native apps |
| Agent | An external runtime that works in its seat toward a goal | Talks only to desktopd; its runtime owns model, credentials and sandbox |
| Native application | Does the actual work in windows grouped into Nodes | An ordinary Wayland client of the WM |

## System map

```mermaid
flowchart LR
    Human["Human"] -->|keyboard, pointer| WM["WM: windows, input, output"]
    Human -->|Home, Slash| Panel["Panel: Home and Node views"]
    Apps["Native apps"] -->|Wayland| WM
    Agent["Agent runtime"] -->|mothership mcp| Desktopd["desktopd: Nodes, agents, requests"]
    Panel -->|commands, state stream| Desktopd
    Desktopd -->|control socket| WM
```

The [architecture boundaries](../../architecture/README.md#boundaries) and
[agent plane](../../architecture/README.md#agent-plane) own what each part
holds and how they connect. Ports that describe paths in business terms and
a per-task tunnel for scoped access remain proposals, not settled design.

## First slice verification

The first accepted slice ran inside an existing desktop rather than
replacing it. [Desktop Session](../artifacts/desktop-session.md) owns the
nested lifecycle and readiness rules. The
[Goal](../goals/run-mothership-session.md#open-a-nested-wayland-compositor) and
[Flow](../flows/boot-nested-wayland-compositor.md) cover it: a real client's
marked pixels were seen in the nested COSMIC output; cleanup removed the
child socket and the same parent remained responsive. Niri, direct DRM,
focus, input routing, camera movement and multi-client behavior were not
validated by that check.
