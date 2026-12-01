# Command Center research

Exploration for product review, 30 November 2026. This document compares
published interfaces with the current Mothership code. The local Codex check
generated a protocol schema with an empty profile, then created and read an
ephemeral thread through App Server stdio. A separate passive `account/read`
reported ChatGPT sign-in using the installed CLI's existing provider
configuration with token refresh disabled. These probes sent no turns and
establish neither available account options nor observed billing.

## Primary reference: T3 Code

T3 keeps execution on the environment that owns the project. Its server owns
agent processes, terminals, Git and durable thread state. Desktop, web and mobile
clients subscribe to the relevant state through authenticated RPC. A provider
adapter translates native protocols and declares what the provider supports.
This lets the client expose a common session workflow while preserving differences
in provider controls. [T3 architecture](https://github.com/pingdotgg/t3code/blob/main/docs/internals/01_architecture.md),
[provider boundary](https://github.com/pingdotgg/t3code/blob/main/docs/internals/03_providers.md)

| Capability | Documented behavior in T3 Code | Implication for Mothership |
| --- | --- | --- |
| Setup and discovery | Provider installation and sign-in belong to the execution environment. An instance can point to an installed CLI and a specific account profile. ACP agents can report models, options, and importable sessions when they implement those features. [Installation](https://github.com/pingdotgg/t3code/blob/main/docs/user/install.md#providers), [ACP providers](https://github.com/pingdotgg/t3code/blob/main/docs/user/providers-acp.md#models-commands-and-native-sessions) | Discover explicitly attached sessions and configured runtime profiles. Show where a provider is installed, whether it is available and which actions it supports. |
| Continuity and isolation | A T3 thread can have its own worktree. T3's Codex account-switching recipe shares a compatible session store and uses separate credentials. Claude threads can switch only between instances sharing their configuration directory. [T3 README](https://github.com/pingdotgg/t3code#what-you-get), [Codex setup](https://github.com/pingdotgg/t3code/blob/main/docs/user/providers-codex.md#use-multiple-accounts), [Claude setup](https://github.com/pingdotgg/t3code/blob/main/docs/user/providers-claude.md#multiple-accounts-and-presets) | Record the runtime profile as part of the session reference. Treat session history, account and filesystem isolation as different concerns. Start a fresh session for work that crosses a project or provider boundary. |
| Model controls | T3 selects a provider instance, model and supported options for each thread. Project defaults take precedence over the remembered selection. The documented CLI accepts provider, model and named options, with distinct effort option IDs for Codex and Claude. [Composer](https://github.com/pingdotgg/t3code/blob/main/docs/user/composer.md#model-defaults), [host CLI](https://github.com/pingdotgg/t3code/blob/main/docs/user/outside-agents.md#host-scripts-t3-thread) | Keep the objective composer short. Expose the chosen provider/model and applicable options on the coordinator or worker session, using the runtime's defaults when omitted. Keep coordinator and worker selections independent. |
| Delegation and intervention | External MCP clients can read project/thread state and launch, message or stop threads within their permission grant. In-process delegates have additional tools. Thread permission modes govern commands and edits, with adapter-specific behavior. Subagent requests identify their originating agent. [Outside agents](https://github.com/pingdotgg/t3code/blob/main/docs/user/outside-agents.md#available-tools-and-limits), [permission modes](https://github.com/pingdotgg/t3code/blob/main/docs/user/permission-modes.md) | Use one targeted delegation and intervention path with explicit Node and session references. A permission label needs a concrete action, target and source. Retain each runtime's approval semantics. |
| Events and recovery | T3 commits intent, dispatches effects, observes provider completion and settles workspace artifacts as separate operations. It retires effects tied to lost provider processes on recovery. Its outside-agent event surface buffers bounded milestones in memory. [Architecture](https://github.com/pingdotgg/t3code/blob/main/docs/internals/01_architecture.md#durable-intent-and-side-effects), [outside events](https://github.com/pingdotgg/t3code/blob/main/docs/user/outside-agents.md#available-tools-and-limits) | A start or stop acknowledgement, observed terminal state and human acceptance are separate facts. Restore scoped state, reconcile against the provider, and present unresolved effects for review. |

T3 also adds database-backed projections, a transactional outbox, environment
relays, Git checkpoints and opt-in usage scans. Those mechanisms support T3's
cross-client and recovery guarantees. Mothership's local shell can test the
interaction with desktopd's existing snapshot and event flow and a small
durable coordination record in a later implementation. A native differentiator
is reaching the actual workspace and its apps from a pending decision or result,
then returning to the same fleet. [T3 architecture](https://github.com/pingdotgg/t3code/blob/main/docs/internals/01_architecture.md),
[usage access](https://github.com/pingdotgg/t3code/blob/main/docs/user/usage.md#understand-your-usage),
[Mothership architecture](../architecture/README.md)

## Runtime interfaces and account boundaries

**Codex.** App Server supports listing and reading threads, creating or
resuming a saved thread, and starting, steering and interrupting a turn.
Notifications carry turn/item events. Provider approval requests carry thread,
turn and action references so a client can route a response to the correct
request. `thread/resume` restores saved conversation state. Reattaching a
client after disconnection and recovering a live tool process after restart are
separate cases to test. The installed Codex CLI 0.172.0 generated schemas containing
these methods, `thread/goal/get`, and `account/login/start`. [App Server methods](https://learn.chatgpt.com/docs/app-server#api-overview),
[resume](https://learn.chatgpt.com/docs/app-server#start-or-resume-a-thread),
[approvals](https://learn.chatgpt.com/docs/app-server#approvals)

Codex offers native ChatGPT subscription sign-in and usage-based API-key auth.
T3 documents two Codex paths. One starts from the user's existing CLI login, and
one connects through its managed ChatGPT plan sharing flow, with different
speed options. OpenAI separately documents a preview consent flow for eligible
open-source and locally hosted apps using ChatGPT plan access, with its own
limits and token renewal obligations. Prefer provider-managed CLI sign-in for
an initial local proof. Confirm account and workspace policy, model availability
and actual billing in any subsequent provider trial. [OpenAI authentication](https://learn.chatgpt.com/docs/auth),
[T3 Codex setup](https://github.com/pingdotgg/t3code/blob/main/docs/user/providers-codex.md),
[ChatGPT plan access](https://developers.openai.com/siwc/token-sharing-open-source),
[plan access limits](https://developers.openai.com/siwc/token-sharing-open-source/preview-limitations)

**Claude Code.** The Agent SDK can enumerate saved sessions, read their
messages, resume or fork them, and send input through a running session's
stream. It can interrupt a response while keeping the session open. Its
permission callback can surface a tool approval or a clarification, subject to
the provider's permission rules. Saved session history and filesystem state have
separate lifecycles. [SDK sessions](https://code.claude.com/docs/en/agent-sdk/sessions),
[streaming and interruption](https://code.claude.com/docs/en/agent-sdk/streaming-vs-single-mode),
[approval and user input](https://code.claude.com/docs/en/agent-sdk/user-input)

Anthropic directs third-party SDK products to Claude Console API keys or
supported cloud credentials unless approved for another arrangement. It forbids
third-party Claude.ai login or token intermediation. It explicitly distinguishes
an end user signing into the unmodified Claude Code binary through Anthropic's
own flow, including when a product runs the published binary under the stated
commercial and credential conditions. T3 describes using the user's installed
and authenticated Claude Code. Its documentation establishes T3's setup, and
Anthropic's terms govern a separate Mothership integration. Keep user-started
Claude Code with MCP as the initial fit. Before a managed Claude adapter, confirm
the intended distribution, invocation and authentication path against those
conditions. [T3 Claude setup](https://github.com/pingdotgg/t3code/blob/main/docs/user/providers-claude.md),
[Anthropic terms and authentication policy](https://code.claude.com/docs/en/legal-and-compliance#authentication-and-credential-use),
[Agent SDK quickstart](https://code.claude.com/docs/en/agent-sdk/quickstart)

**OpenCode and ACP.** OpenCode documents location-scoped session creation and
listing, asynchronous prompts, message retrieval, permission replies, and
interrupts in the owning process. Its current HTTP API is marked experimental.
Its event subscription has no replay or automatic reconnection. After a break,
read current state and reattach. OpenCode documents provider-specific sign-in,
including optional ChatGPT plan access and local model providers. ACP separately
defines a client–agent protocol with working directory and MCP configuration
at session creation, capability-gated session loading, and reported settings
such as model and permission mode. Test the features on the chosen runtime and
protocol version before adopting another adapter. [OpenCode API](https://opencode.ai/docs/api),
[event behavior](https://opencode.ai/docs/build/client#stream-events),
[providers](https://opencode.ai/docs/providers/),
[ACP session setup](https://agentclientprotocol.com/protocol/v1/session-setup),
[ACP configuration](https://agentclientprotocol.com/protocol/v1/session-config-options)

**MCP and desktop tools.** MCP supports tool discovery and calls. Mothership's
stdio bridge uses it to offer desktop capabilities to an executing runtime.
It maintains a live desktopd session and follows events. The existing interrupt
is a message to the agent, and the bridge exposes no provider turn-control
method. Apple App Intents illustrates exposing typed application actions through
the OS. The XDG RemoteDesktop portal exposes device control and optional capture
through a separate interactive consent flow. Mothership already has the useful
semantic path through its command registry, desktopd and owned parts.
[MCP tools](https://modelcontextprotocol.io/specification/2025-11-25/server/tools),
[Mothership bridge](../../internal/agentbridge/README.md),
[App Intents](https://developer.apple.com/documentation/appintents.md),
[RemoteDesktop portal](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.RemoteDesktop.html)

## Coordination patterns to carry forward

- **Delegate bounded work.** Claude Code Agent Teams provides a lead, separate
  context windows, a shared task list and direct messages. In-process teammates
  do not survive lead resumption, and each adds context and token overhead.
  Use model reasoning for unclear task decomposition and result synthesis.
  Route an explicit assignment, completion event or stop acknowledgement with
  deterministic code. Pass the assigned Node's brief and context reference.
  [Claude Agent Teams](https://code.claude.com/docs/en/agent-teams),
  [Anthropic orchestration patterns](https://www.anthropic.com/research/building-effective-agents)
- **Make each decision local to the affected work.** Codex worktrees isolate
  parallel checkouts and let the user move work to the foreground. GitHub's cross-repo
  agent view offers session inspection, stop and follow-up steering for supported
  agents. Apply the useful interaction to the fleet. Surface the affected Node,
  exact decision and consequence, then let the operator return to the previous
  context. Ask a targeted question when intent or destination is unclear. Give
  the operator a clear way to correct the selection or defer a decision.
  [Codex worktrees](https://learn.chatgpt.com/docs/environments/git-worktrees),
  [GitHub session management](https://docs.github.com/en/copilot/how-tos/copilot-on-github/use-copilot-agents/manage-and-track-agents),
  [Human–AI interaction study](https://www.microsoft.com/en-us/research/publication/guidelines-for-human-ai-interaction/)
- **Recover by inspecting the last acknowledged work.** `tmux` illustrates
  a live process surviving detached clients. LangGraph illustrates persisted
  human decisions and re-execution hazards when a checkpoint resumes. These
  are different guarantees. Store the accepted brief, attempt ID, provider
  locator and review evidence. Reconcile the running turn and pending request
  after reconnect. Show uncertainty after an ambiguous submission or stop.
  Avoid replaying side effects after a crash.
  [tmux session lifecycle](https://man.openbsd.org/tmux.1#DESCRIPTION),
  [LangGraph interrupts](https://docs.langchain.com/oss/python/langgraph/interrupts#side-effects-called-before-interrupt-must-be-idempotent)
- **Keep runtime activity off the drawing path.** Share one subscription per
  connected runtime instance where practical, page history on inspection, and
  fold or coalesce status updates before publishing to Home. Change the fleet
  only for accountable changes such as work started, a decision became due, or
  evidence arrived. Report provider errors and rate limits where they affect a
  mission. Measure per-provider process footprint and GTK frame cost in a later
  live pilot. No comparable overhead figure was established for the providers
  reviewed here. [OpenCode event subscription](https://opencode.ai/docs/build/client#stream-events),
  [Mothership agent load baseline](../software-knowledges/flows/work-with-agents.md#verification)

## Mothership ownership and evidence

Mothership should own the local Node association, operator intent, delegation
and review state, request routing and authorization of native commands. A runtime
should own its model, agent loop, terminal/tools, credentials, transcript,
compaction, sandbox and provider-specific permissions. A Node organizes the
human's workspace. A working directory or worktree separates changes, and the
runtime's sandbox governs access. Use only the already-authorized project context
when delegating. Use receipt and result identities so a duplicate callback can
settle one recorded attempt without affecting another project's work.
[Mothership Agent rules](../software-knowledges/artifacts/agent.md),
[T3 ownership boundaries](https://github.com/pingdotgg/t3code/blob/main/docs/internals/01_architecture.md#ownership-boundaries)

The repository records one real Codex CLI smoke through the existing MCP bridge.
That demonstrates desktop commands and an approval in a headless session. The
schema check in this exploration establishes method availability in the installed
binary. Managed provider sign-in, full recovery of in-flight work, Claude/OpenCode
end-to-end behavior, and subscription billing from a new Mothership adapter
remain open. The prototype can test the interaction with deterministic local
workers while those integration decisions stay at the review gate.
[Existing agent verification](../software-knowledges/flows/work-with-agents.md#verification)
