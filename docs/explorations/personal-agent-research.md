# Personal Agent research

Exploration for product review, 30 November 2026. ChatGPT dots informs the
conversation and continuity model. T3 Code remains the reference for provider
lifecycle and delegation. [Provider research](command-center-research.md) ·
[T3 Code source audit](command-center-t3code.md)

## What ChatGPT dots documents

A dot is a personal agent for ongoing responsibilities. The operator can talk
to the same dot while delegated tasks run, change priorities, and receive a
result or a decision request. Delegated work has its own conversation and receives
instructions and selected context for that work. Activity provides a way to
inspect or steer a specific task. The cloud computer can continue while the
operator's device is off. Access to the operator's local computer is a separate
connection. [Meet dots](https://learn.chatgpt.com/docs/dots) ·
[Tasks and memory](https://learn.chatgpt.com/docs/dots/tasks-and-memory#assigned-work)

OpenAI describes three sources of context for dots: the active conversation,
relevant ChatGPT memory, and the dot's separate notes about preferences,
decisions and ongoing work. A dot can also search eligible past conversations
for a specific question. Notes carry across supported channels while the visible
conversations remain separate. Permission to retrieve information and permission
to disclose it to another audience are evaluated separately. [Context and memory](https://learn.chatgpt.com/docs/dots/tasks-and-memory#context-and-memory)

The documented controls distinguish pausing the dot's main task, stopping a
delegated task, and disabling a future schedule. Proactive research reads
permitted sources and saves private notes. It cannot directly write into those
sources or control a computer. A user-requested event monitor depends on support
from the connected service. Scheduled work and follow-up actions use their own
permissions. [Controls](https://learn.chatgpt.com/docs/dots/controls#stop-work) ·
[Event monitoring](https://learn.chatgpt.com/docs/dots/tasks-and-memory#event-monitoring) ·
[Proactive research](https://learn.chatgpt.com/docs/dots/tasks-and-memory#proactive-research)

OpenAI says individual dot memories currently lack direct view, edit and delete
controls. Disabling ChatGPT Memory stops new sharing with the dot. Disconnecting
an app stops new reads. Both leave previously retained dot context. Dot context,
delegated threads and saved files follow separate retention and deletion rules.
ChatGPT's own Memory has source and correction controls with availability that
varies by account. [Dots privacy FAQ](https://help.openai.com/en/articles/20001529-dots-privacy-security-and-safety-faqs) ·
[Dots data handling](https://learn.chatgpt.com/docs/enterprise/dots-security#review-memory-retention-and-deletion) ·
[ChatGPT Memory](https://help.openai.com/en/articles/8590148-memory-in-chatgpt)

**Design implication.** Put a continuing conversation in Home and show linked work
when it becomes relevant. A message can ask a question, offer a correction, refer
to a previous result, or delegate work. Give the operator direct controls over
Mothership's own saved memory and individual work attempts. These sources describe
the public product behavior of dots. They leave its internal memory format,
retrieval algorithm and scheduling implementation unspecified. The Mothership
review uses a local simulation and makes no claim of interoperability with dots.

## What should carry forward in Mothership

The following is a proposed ownership model. A **ship** is the existing named
Node shown in the fleet. The ship can supply authorized project context to a
conversation or assignment. The personal agent remains the same across ship
visits and supported provider changes.

| Record | Owner and purpose | Access and lifecycle |
| --- | --- | --- |
| Personal memory | Mothership stores operator-approved preferences and standing guidance, with source, scope and update time. | Review and edit from the agent. Apply relevant personal preferences to new turns. Pass preferences to a worker only when relevant to the brief and permitted for that destination. A preference cannot grant a file, tool or account permission. |
| Conversation history | Mothership retains the operator and agent messages it displayed, with turn links to ship, task or result when applicable. | Page and search the visible history. Resume the thread after a UI or desktop restart. A new conversation begins with a clean working history and can use permitted saved memory. |
| Ship context | The named Node owns its workspace association. Project owners control the linked instructions, sources and approved results. | Resolve explicit references for the selected ship before retrieving content. Use a stable context identity for a managed integration so reusing a ship name cannot inherit another project's history. |
| Provider-native history | The runtime owns its native transcript, tool calls, caches, sandbox and credentials. Mothership stores an opaque profile and session locator when supported. | Resume on a compatible profile under the same authorized workspace binding. A provider change can start a new native session with a bounded local brief. Existing provider history stays in its owning store. |
| Task state | desktopd records the objective, assignment, attempt, provider acknowledgements and exact decisions. | Decode status from persisted facts. A request or callback can change only its current scoped attempt. On reconnect, reconcile the provider state where supported and show an uncertain outcome until it is settled. |
| Durable results | The operator's workspace or selected artifact store owns the reviewed files and published changes. Mothership stores the result's brief, review decision and usable source reference. | Open the result through its owning workspace. Record a version or content identity when available. Distinguish an unavailable reference, a provider-reported result and evidence the operator accepted. |

ChatGPT's project-only memory provides a reference for keeping project inputs
inside their project. Codex and Claude each document resumption of their own
saved sessions. Those are separate scopes from the local assistant identity.
Changing a provider can preserve the operator-facing conversation by rebuilding
relevant context from authorized Mothership records. Native state that the new
provider cannot access requires an explicit handoff or a fresh turn.
[Project-only memory](https://help.openai.com/en/articles/10169521-projects-in-chatgpt#memory-in-projects) ·
[Codex session resumption](https://learn.chatgpt.com/docs/app-server#start-or-resume-a-thread) ·
[Claude sessions](https://code.claude.com/docs/en/agent-sdk/sessions)

## Retrieve and summarize within scope

1. Resolve the operator, conversation and explicit ship or task references.
   Ask a focused question when “that change” could refer to more than one
   ship or attempt. The destination and current grants determine eligible
   records before any retrieval runs.
2. Read the current task and decision facts, selected ship instructions,
   applicable saved preferences and the latest relevant turns. Search older
   local messages by scope and phrase on demand. Read linked source excerpts
   only as needed. Display which saved note or source influenced a reply when
   it matters to the operator's decision.
3. Use a bounded context budget for the selected runtime. Preserve exact
   operator constraints, current task status and supporting references. When
   a long conversation needs a checkpoint, summarize older turns with source
   IDs and the range covered. Treat summaries as derived and refresh them when
   their sources are corrected or removed. Keep current task state independent
   of any summary.
4. Send a worker the approved brief, relevant ship rules and exact input and
   result references. Its output can contribute evidence or suggest a memory
   update for operator review. The worker's messages carry no authority to
   add a grant, edit standing instructions or broaden project scope.

Anthropic documents retrieving through lightweight references, compacting long
working histories, and storing durable notes separately. Its memory research
evaluates notes, transcript access and derived representations as distinct
inputs. OpenAI documents provider-specific conversation objects and compaction.
These are precedents for bounded retrieval. A portable first pilot can use
explicit notes, project references, local search and small checkpoints.
[Context engineering](https://www.anthropic.com/research/effective-context-engineering-for-ai-agents) ·
[Anthropic memory research](https://www.anthropic.com/research/components-of-agent-memory) ·
[OpenAI conversation state](https://developers.openai.com/api/docs/guides/conversation-state) ·
[OpenAI compaction](https://developers.openai.com/api/docs/guides/compaction)

## Operator control, privacy and background work

- **Inspect and correct.** Provide an on-demand view of saved memory, including
  whether a note applies personally or to a ship and where it came from. Let
  the operator edit, forget or decline a proposed memory and start a conversation
  without using personal memory. When a source is ineligible, exclude it from
  future local retrieval and invalidate derived summaries that included it.
  If a separate transcript still contains the information, show where it lives
  and give the operator control over that copy when the owning runtime supports it.
- **Keep disclosure explicit.** Native authorization and provider sandbox rules
  remain in force when memory suggests an action. Apply destination-specific
  access checks before using another ship's content, calling an external tool
  or sending context to a new provider. Keep credentials out of chat, memory,
  task records and diagnostics. A local profile can reduce duplication, and
  transmitted context remains subject to the recipient's own data controls.
  [Mothership Agent rules](../software-knowledges/artifacts/agent.md#who-may-do-what) ·
  [Dots security model](https://learn.chatgpt.com/docs/enterprise/dots-security#how-dots-protect-workspace-data)
- **React to significant events.** Let desktopd fold provider facts and record
  state without invoking a model. A new user turn can request reasoning. A named
  task's completion may trigger a summary when the user requested one. A pending
  approval can appear immediately using the event's exact request and source.
  Merge repeated updates and keep a deduplication key tied to the event and
  attempt. Progress output and replayed events need no separate model turn.
- **Give future monitoring a stop condition.** If added after review, a saved
  watch should name its source and permitted read scope, match condition, expiry
  and notification destination. Give it a bounded time or run budget. Pause a
  watch independently of work it already launched, and route consequential
  actions through the existing decision path. A local Mothership session can
  recover recorded facts after restart. Offline work would depend on a runtime
  that demonstrably continues outside that session. [Dots event monitoring](https://learn.chatgpt.com/docs/dots/tasks-and-memory#event-monitoring) ·
  [T3 recovery research](command-center-t3code.md#coordination-events-and-recovery)

Evaluate continuity by reopening Home after a restart, asking about previous
work, using and correcting an explicitly saved preference, switching ship scope,
handling a targeted decision while other work proceeds, and returning to a
reviewed result from its conversation. With synthetic data these checks can
establish the interaction and local recovery semantics. Retrieval quality,
provider switching and actual external retention remain live-pilot questions.
