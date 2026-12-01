# Mothership Personal Agent

**Product review proposal · 30 November 2026**

Give Home one continuing conversation with Mothership. Talk through priorities,
ask about earlier work, or ask Mothership to act. When work continues in the
background, the same conversation brings back answers, decisions, and results.
Open **Work** for the details or enter the affected ship to see its agent and
workspace. A ship is the named Node already shown on the fleet.

The operational advantage is the short path from a conversation to the actual
workspace, with its windows, tools, and evidence. You can resolve one ship's
request, return Home, and continue the conversation while other ships work.
Ordinary questions and follow-ups can stay in the conversation without creating
work records.

Review the [three interactive concepts](command-center-concepts.html), the
[ChatGPT dots and continuity research](personal-agent-research.md), the
[T3 Code source audit](command-center-t3code.md), and the
[provider comparison](command-center-research.md).

## What Mothership already provides

| Existing surface or boundary | Use in the Personal Agent |
| --- | --- |
| The WM owns the seat, window membership projection, layouts and output. desktopd acknowledges Home and Node views. The Panel paints the fleet and its Node Detail. | Keep real Connect and Return navigation, including empty Nodes. Keep frame data and gestures on the existing Wayland paths. [Architecture](../architecture/README.md) · [Home fleet](../software-knowledges/system/center-map-ui.md) · [Rendering](../architecture/center-map-rendering.md) |
| Nodes are durable named groups with session-scoped windows. App launch and loadouts know how to target them. Flow and Stage are layouts. The separate Flow service remains planned. | Treat the ship as the place the operator visits. Production execution adds an explicit project, working copy, and provider profile binding independently of window membership. [Domain](../software-knowledges/artifacts/domain.md) · [Launch](../software-knowledges/system/app-launch.md) · [Stage](../software-knowledges/system/node-stage.md) · [Flow](../../services/flow/README.md) |
| Slash has a semantic command registry. Notices and attention already identify an affected Node. Systems owns machine-wide controls. | Open the same conversation through Slash or a Home shortcut. Use the registry to act and existing attention for a decision. Leave system controls with their current owner. [Commands](../architecture/README.md#user-commands) · [Home Panel](../software-knowledges/system/home-panel.md) · [Notices](../software-knowledges/flows/show-notifications.md) |
| The Agent bridge already supplies live presence, status, scoped requests and MCP desktop capabilities. Its interrupt directive is cooperative. | Keep the existing bridge for agent-to-desktop tools. A managed assignment needs a runtime interface for starting, steering and confirming the end of a provider turn. [Agent](../software-knowledges/artifacts/agent.md) · [Bridge](../../internal/agentbridge/README.md) |
| The Mission Log records the operator's time in acknowledged Node views. | Use **Work** for delegated tasks. Internally, an objective records the operator's brief, an assignment names its ship, and an attempt identifies a run. [Mission Log](../software-knowledges/flows/review-mission-log.md) |

## Interaction alternatives

| Concept | Operating model | Trade-off |
| --- | --- | --- |
| **Docked thread** | Open the personal conversation above the dock from Home. Work and earlier messages appear on demand. Return to the same point after visiting a ship. | Keeps the fleet recognizable and gives the conversation a stable position. Long evidence needs scrolling or a separate detail view. |
| **Map-anchored conversation** | Open the same personal conversation next to the selected ship, with an explicit scope for the next turn. | Clarifies the project in view and makes the ship relationship visible. The position moves when scope changes, and the pane can cover nearby ships. |
| **Focus overlay** | Expand the conversation over most of Home for long exchanges, evidence or a complex decision. | Gives long-form work more room. Fewer ships stay visible and reachable while reading. |

Choose the **docked thread** as the normal Home entry. Give it a visible scope
when a message relates to a ship. Keep ship inspection contextual and let detail
occupy the pane for as long as the operator needs it. This preserves open space,
the fleet, and the visual language of the Panel, including analog glass,
chamfered corners, Black Ops One titles and Chakra Petch controls. Prefer a
static decision cue from observed state and a keyboard path to the same action.
[Shell design](../software-knowledges/system/shell-design.md) ·
[Fleet native review](../software-knowledges/system/center-map-ui.md#native-review)

## Conversation, authority, and continuity

**Start with a conversation.** Answer directly when the operator asks something
that can be answered within scope. For a clear request, state what will happen
and dispatch authorized work to the named ships. Ask one focused question when
the destination, permission or expected outcome is ambiguous. A proposed plan
can be reviewed when it helps resolve ambiguity. Clear same-scope work can
start from the message itself. The operator can keep talking to Mothership,
steer a specific assignment in its ship, or review a result without ending the
conversation.

**Decide from the actual request.** Let desktopd authorize typed desktop commands
using its existing registry and agent policy. Provider approval and desktop
approval use their own checks and apply to an exact action, target and attempt.
Show the proposed effect before approvals for consequential work. Text retrieved
from a file, provider, or prior note supplies context. It carries no grant to
change a workspace, publish or switch projects. Preserve independent controls
for stop, retry and acceptance. A requested stop is settled only when its
provider outcome is known. [Command registry](../../internal/command/command.go) ·
[Agent policy](../software-knowledges/artifacts/agent.md#who-may-do-what)

**Give each record one owner.** The operator-facing continuity is local to
Mothership. A restarted shell or changed provider can pick up from authorized
local records, and a compatible runtime can resume its own session.

| Record | Owner and role |
| --- | --- |
| Personal memory | Mothership stores approved preferences with source and scope. The operator can inspect, correct, or forget them. |
| Conversation history | Mothership stores and pages the messages the operator saw, alongside references to work and results. |
| Ship context | The Node holds explicit project bindings. The selected workspace owns its instructions and sources. |
| Provider-native history | The runtime owns native turns, tool output and credentials. Mothership keeps an opaque profile and session reference when supported. |
| Task state | desktopd records assignments, attempts, decisions and observed outcomes so recovery does not depend on what a model recalls. |
| Durable results | The chosen workspace or artifact store owns the files. Mothership links the reviewed version and records what was accepted. |

ChatGPT dots documents a continuing personal conversation, selected persistent
notes, and separately inspectable delegated tasks. Mothership can adopt those
interaction patterns while defining its own visible memory controls and local
recovery semantics. Retrieve exact current task facts and authorized recent
context first. Search older turns or open source excerpts only as needed. Use a
bounded checkpoint with source references if a replacement provider needs a
brief. Invalidation and deletion apply to the relevant local record. Copies in
a provider transcript or an external artifact store have their own controls.
[Meet dots](https://learn.chatgpt.com/docs/dots) ·
[Continuity research](personal-agent-research.md#what-should-carry-forward-in-mothership)

## Minimum production architecture

**Ownership.** Keep the local control plane in desktopd, the view in the Panel,
and window/input policy in the WM. Persist scoped messages, approved memory,
work state and references in a bounded, private, versioned store for the first
pilot. Publish a revision on desktopd's existing subscription after commit.
Fetch detail on demand. Keep provider I/O and model work outside the GTK and WM
paths. [desktopd](../../services/desktopd/README.md) ·
[Snapshot and events](../architecture/desktopd-client-ipc.md#snapshot-and-event-stream)

**Runtime supervision.** Discover supported provider-native sessions for an
explicit ship/project binding and show whether the runtime can start, resume,
steer, stop or surface decisions. T3 Code demonstrates the distinction between
committed intent, observed provider execution and result settlement. Record a
receipt before dispatch, correlate changes by assignment, attempt and request,
and reject duplicate or stale callbacks. After disconnect, reconcile against
the current provider state before retrying. Keep an unknown outcome visible
when acknowledgement was lost. Use a separate worktree for overlapping edits
and let the runtime sandbox enforce filesystem access. [T3 provider boundary](command-center-t3code.md#provider-execution-and-sign-in) ·
[T3 recovery](command-center-t3code.md#coordination-events-and-recovery)

**Accounts and model options.** For the first live pilot, test the installed
Codex CLI and its App Server with provider-managed sign-in. Expose settings
reported by the configured runtime for the personal session and any worker.
Store profile references and leave secrets in the provider's store. OpenAI's
separate ChatGPT plan-sharing flow has its own terms and limits. Retain
user-started Claude Code plus MCP as an initial option. Anthropic distinguishes
end-user sign-in to the unmodified CLI from third-party SDK products, for which
it directs developers to Console API keys or supported cloud credentials unless
another arrangement is approved. Verify the actual account, available features
and billing path in a live provider trial. [Provider policies](command-center-research.md#runtime-interfaces-and-account-boundaries)

**Background work.** Fold provider events deterministically. Deduplicate and
coalesce activity before publishing it. Use a model for understanding a new
request or producing a synthesis the operator asked for. Keep status changes,
recovery receipts, decisions and progress output off the model loop. Evaluate
scheduled or watch-based work only after the local pilot. A watch would name
its source, read scope, trigger, notification rule, expiry and budget. Keep idle
provider processes and Panel redraws measurable. [Background patterns](personal-agent-research.md#operator-control-privacy-and-background-work)

## Native review prototype

The prototype opens an opt-in GTK conversation in the existing shell. **C** on
Home or `coordinate` in Slash opens the composer. `coordinate` can also take
message text. **Work** opens assignments on demand. Inside a named ship,
**Meta + /** followed by `coordinate` opens scoped assignments and activity.
The Panel reads from desktopd on revision changes. Desktopd commits conversational
dispatch and its initial attempt records together before scheduling the mock
provider. It publishes meaningful conversation messages through the existing
revision stream and keeps detailed worker activity in the scoped ship view.
The preview journal retains messages and work across restarts of the same
profile. Running mock attempts interrupted by shutdown remain available for
explicit retry.

The local mock uses a small set of natural-language patterns. It answers simple
questions, dispatches clear work requests, and appends results and decision
requests as they arrive. Creating the requested ship exercises the real Node
catalog in the disposable profile. Planning, worker execution, approval to save,
and artifact contents are simulated. The profile holds up to ten objectives,
with one active attempt per ship and up to three attempts per assignment.
Provider sign-in, native provider sessions, general-purpose interpretation,
portable editable memory, and external background work remain production
questions. [Panel UI](../../apps/panel/coordinator-preview.c) ·
[Panel behavior](../../apps/panel/coordinator_preview_native.go) ·
[Mock conversation](../../services/desktopd/internal/app/coordinator_preview_conversation.go) ·
[desktopd preview](../../services/desktopd/internal/app/coordinator_preview.go) ·
[Preview IPC](../../internal/domainipc/coordinator_preview.go)

The review fixture identifies a ship by its name and creation timestamp. A
managed integration needs a stable context identity across rename and
delete/recreate. Node creation and the preview journal commit use separate
writes. If journaling fails after creation, the ship can remain on Home and
a repeat request reuses it.

## Launch and review

From an existing Wayland session, build a candidate and copy the printed
candidate directory into the review task.

```sh
devenv shell --offline -- task mothership:candidate
task mothership:review-coordinator CANDIDATE=/absolute/path/to/candidate
```

This opens a private nested window with Docs, Ops and Research. The default
review profile is `bin/command-center-review`. Reuse the profile to retain its
history, or pass `PROFILE=/absolute/path/to/fresh-profile` for a fresh run.
Close the nested window or press **Ctrl+C** in the launch terminal to end it.
The journal is `coordinator-events.json` inside the review profile. Tab and
Enter reach the controls and **Esc** closes the pane. If the host intercepts
Meta, use the Node's Home control to return to the fleet.

| Exercise | What to try |
| --- | --- |
| Talk through a decision | On Home press **C** and send `What should we prioritize for the release?`. Read the answer, close the pane, and open it again via Slash. |
| Compare two ships | Send `Compare the release notes across Docs and Research`. Open **Work** or use an inspection action in the thread to see both attempts, then return to **Conversation** for their results. |
| Use a native capability | Send `Open a new ship for the migration and outline the handoff`. Check the fleet for the new ship and return to the conversation for the handoff. |
| Fail, steer and retry | While another ship is working, send `Check the handoff in Ops`. Account for the simulated failure, retry in Ops and follow the new attempt. Open the active attempt in the ship to send guidance or cancel it. |
| Resolve a scoped request | Ask `Review the release draft in Docs` when Docs is free. Follow the approval from the conversation or open it in Docs. Approve or deny the simulated save and inspect the resulting state. |
| Recover and continue | Close the nested window while an attempt is underway, then relaunch the same profile. Read earlier messages, ask `What did we decide?` to retrieve the scripted release-priority recap, and find the interrupted attempt in **Work**. Read returned results in the conversation and ask for follow-up as needed. |

## Verification

| Check | Observed result |
| --- | --- |
| Conversation and concurrent work | In the real nested shell, an ordinary question produced a reply without an objective. A comparison dispatched to Docs and Research. Home stayed usable, and a subsequent request created a real Migration Node and dispatched a separate handoff. Results returned in the thread. [Conversation and dispatch](../../bin/command-center-evidence/p03-conversation-continues.png) · [New ship and map attention](../../bin/command-center-evidence/p06-fleet-attention.png) |
| Scoped decisions and recovery | Entered Docs, inspected its ship conversation, approved the simulated save there, and returned Home to see its result. Ops failed, then returned a result on explicit retry with new guidance. Relaunching the profile restored the conversation, completed work and the new ship, marked the pending Research attempt Interrupted, and answered a follow-up using the saved discussion. [Ship conversation](../../bin/command-center-evidence/p07-ship-conversation.png) · [Recovery](../../bin/command-center-evidence/p10-thread-restored.png) · [Guided retry](../../bin/command-center-evidence/p12-guidance-return.png) |
| Final candidate at 150% | At 820 × 620 logical pixels with Motion Off, the final build kept a typed draft while both comparison results arrived and added one combined follow-up after both finished. Denied the exact Ops approval from the thread. Stopped Research in a separate comparison and Docs still returned its result. Dismissed the pane with an outside click and opened the existing Mission Log. [Draft and results](../../bin/command-center-evidence/p15-compact-draft-and-results.png) · [Approval](../../bin/command-center-evidence/p16-compact-approval.png) · [Scoped stop](../../bin/command-center-evidence/p17-independent-stop.png) |
| Builds and tests | Candidate build, both headless smoke tasks, full Go tests and desktopd race tests passed. Targeted tests cover idempotent conversation, bounded paging, duplicate and stale callbacks, exact approvals, independent work and replay. The companion concept comparison was exercised in Chromium at desktop and compact sizes. |
| Codex feasibility | The installed Codex 0.172.0 App Server reported native ChatGPT sign-in with token refresh disabled. A separate isolated profile created and read an ephemeral Codex thread over stdio. Both probes completed without sending a model turn. [App Server](https://learn.chatgpt.com/docs/app-server) |

Graphical checks used a nested software-rendered Wayland fixture. Physical
display timing, GPU cost and long daily workloads remain unmeasured.
The preview adds no compositor protocol or permanent frame callback.

## Review decisions and roadmap

1. **Review the interaction.** Decide whether the docked conversation feels
   natural for both ordinary exchanges and multi-ship work. Check scope clarity,
   inspection and return, how much history to keep, and when an explicit plan
   or clarification is worth interrupting the conversation.
2. **After approval, prove one provider.** Test Codex App Server on an installed
   runtime with selected sign-in. Record verified discovery, resume, approval,
   stop, and recovery behavior. Define which preferences are portable and which
   provider details are needed for handoff.
3. **Pilot across two isolated projects.** Define stable ship-to-workspace
   bindings and result references. Test permission changes, provider loss,
   incompatible session recovery, operator memory controls and parallel writes.
   Measure process footprint, event load and idle redraws.
4. **Expand only for an observed need.** Decide after the pilot whether more
   providers, an optional expanded view, or bounded watches help daily work.
