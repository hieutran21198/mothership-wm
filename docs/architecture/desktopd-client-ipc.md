# desktopd client IPC

The local client contract uses the existing private
`$XDG_RUNTIME_DIR/mothership-desktopd.sock` Unix sequenced-packet socket.
One UTF-8 JSON object per packet, up to 16 KiB; no newline framing
or JSONL. The WM peer uses separate internal packets. The
[Domain artifact](../software-knowledges/artifacts/domain.md#local-client-contract)
owns behavior.

System Tray state does not use this socket. desktopd serves it as
`org.mothership.SystemTray1` on the [private app bus](../software-knowledges/flows/use-system-tray.md):
`GetItems` returns the rows, and `GetItemProcesses` returns `a(su)` pairs of
item ID and the registering connection's process ID, read once at
registration. An item whose process is unknown is omitted. The Panel maps
those processes to Nodes with the Node Volume ownership rule.

## Requests

Open one connection per request. Each request has a positive integer
`id`, a `method`, and an object `body`. The response echoes `id` and
has either a `body` or an `error` with `code` and `message`.

| Method | Request body | Response body |
| --- | --- | --- |
| `snapshot` | `{}` | Current snapshot |
| `shortcuts.get` | `{}` | Saved shortcut table |
| `shortcuts.set` | `{"close_window":"Q","app_grid":"A","node_settings":",","node_keys":"numbers"}` | `{}` after WM applies and desktopd saves the table; `node_keys` can also be `"function"` The legacy `app_grid` field is accepted for compatibility. |
| `subscribe` | `{}` | Initial snapshot, then updates on this connection |
| `create` | `{"domain":"Dev","description":"Backend Platform"}` (description optional) | `{}` |
| `rename` | `{"domain":"Dev","name":"Backend"}` | `{}` after the rename commits on acknowledged Home |
| `delete` | `{"domain":"Dev","force":true}` (`force` optional; false by default) | `{}` after removal; Force waits for WM to return live members to Inbox |
| `assign` | `{"session":"0123456789abcdef0123456789abcdef","window_id":7,"domain":"Dev"}` | `{}` |
| `launch.track` | `{"session":"…","token":"…"}`, both 32 hex digits | `{}` after the current WM registers the one-use activation token |
| `unassign` | `{"session":"0123456789abcdef0123456789abcdef","window_id":7}` | `{}` after the WM applies the return to Inbox; already in Inbox is a no-op. The view does not change. |
| `loadout.set` | `{"domain":"Dev","entries":["com.mitchellh.ghostty.desktop"]}` | `{}` after the loadout file is committed; an empty list clears it. Up to eight desktop entry IDs; repeats allowed. Publishes `node.loadout` with the same body. See [Node loadout](../software-knowledges/flows/launch-node-loadout.md). |
| `node.layout` | `{"domain":"Dev","mode":"flow-vertical"}` | `{}` after the layout a named Node opens in next time is set; refused for the shown Node (use `layout`). Shell only. [Muster](../software-knowledges/flows/muster-fleet-at-login.md) uses it before relaunching. |
| `missions.get` | `{"day":"2026-11-27"}` | `{"day":…,"lanes":[{"node":"Ops"},{"default_node":true}],"segments":[[0,start,end],…],"open":[0,start,0]}`; `merged` is set when short gaps were joined to fit one packet. See [Mission Log](../software-knowledges/flows/review-mission-log.md). |
| `missions.clear` | `{}` | `{}` after every stored day is deleted; an open segment restarts now. |
| `focus` | `{"domain":"Dev"}` | `{}` after WM acknowledgement |
| `focus.window` | `{"session":"0123456789abcdef0123456789abcdef","window_id":7}` | `{}` after the WM applies the window's current named Node with that window as the keyboard target. See [Connect to a window](../software-knowledges/flows/search-windows.md#connect-to-a-window). |
| `focus.prepare` | `{"domain":"Dev"}` | `{"ticket":42}` after WM preparation; no selection change |
| `focus.reveal` | `{"ticket":42}` | `{}` after the first clipped WM output state |
| `home` | `{}` | `{}` after WM acknowledgement of Home |
| `home.node` | `{}` | Legacy WM entry. A WM with Home markers rejects it. |
| `overview` | `{}` | `{}` after selecting Home (legacy alias) |
| `map.show` / `map.hide` | `{}` | `unsupported` error for the retired visibility control |
| `layout` | `{"domain":"Dev","mode":"float"}` | `{}` after applying the mode in the currently selected Node. Use `"mode":"stage"` for Stage. With `"mode":"flow"`, optional `"restore_flow":true` restores the Node’s last acknowledged Flow orientation when leaving Stage. |
| `stack.next` | `{"domain":"Dev"}` | `{}` after advancing only the current Node's Flow or Stack |
| `node.sleep` | `{"domain":"Dev"}` | `{}` after the WM holds the Node's windows and its reactor reports `frozen 1`. Human-only. Rejected for the shown Node, a Node with an attached agent or a window whose app is in `shared/`, and in a session without reactors. See [Cryosleep](../software-knowledges/flows/run-node-reactor-and-cryosleep.md#cryosleep). |
| `node.wake` | `{"domain":"Dev"}` | `{}` after the reactor reports `frozen 0` and the WM releases the hold; an awake Node is a no-op. Human-only. `focus`, `focus.window`, `focus.reveal`, `rename` and `delete` wake a sleeping Node first. |

For example, request `{"id":12,"method":"create","body":{"domain":"Dev"}}`
gets `{"id":12,"body":{}}` on success. Domain names are 1–32 ASCII
letters, digits, underscores or hyphens, as in the CLI. Creation is
idempotent for an existing name and does not alter its metadata. An optional
description is limited to 160 UTF-8 bytes of single-line plain text. No
combined assign-on-create.

Malformed requests use `invalid_request` or `invalid_body`; an unknown
method uses `unknown_method`. State rejections include `wm_unavailable`,
`stale_session`, `unknown_window`, `unknown_domain`, `domain_full`, and
`home_unavailable` for an older WM that does not support Home.
If the WM does not acknowledge after sending a view command, return
`outcome_unknown`, not a claim that the view did not change. If a committed
assignment cannot be confirmed by WM, return `assignment_view_unknown`;
refresh the snapshot to read current membership. An oversized
snapshot or full subscription limit returns `snapshot_too_large` or
`subscription_limit`; the server does not send partial snapshots.

For automatic placement, send `"if_unassigned":true` with `assign` to
preserve a concurrent explicit move. Repeating the same destination succeeds.

In a session advertised by `ready_home_markers`, `assign` can include
`"from_home":true`. Use it from acknowledged Home with a mapped unassigned
window. The first dock is sent to the WM as `docked SERIAL ID`. The window
record includes `"home_marker":true` to indicate that its individual
minimize action returns to Home. The named Node stays assigned. In these
sessions, `focus.window` rejects an unassigned window.

## Snapshot and event stream

The snapshot has `revision`, `wm_ready`, `domains`, `windows`,
`selection`, and `session` when WM is ready. `map_visible` is omitted when
false. This compatibility field is true only on acknowledged Home. Each window has `id`,
`mapped`, `domain` when assigned, and bounded `app_id` if WM has one.
`node_profiles` carries durable `domain`, optional `description`,
`created_at`, optional `last_active`, optional stable `shortcut` (1–9) and
`cryo`, the time the Node went into Cryosleep (session-only, omitted when awake).
Times are Unix seconds. The
selection has `state`
(`not_selected`, `acknowledged`, or `unknown`) and includes `domain`
only for an acknowledged named Domain. Confirmed Home is
`{"state":"acknowledged","view":"home"}`. The internal Default Node is `{"state":"acknowledged","view":"home_node","mode":"flow"}`; it has no named Domain key or profile. Named selection from a current WM adds `mode` (`flow`, `flow-horizontal`, `flow-vertical`, `tiling`,
`float` or `stack`). Mode changes use the existing selection event; Next
does not create a false selection event. A mode command names the Node it
intends to change; a stale target is rejected. Unknown and not selected
retain their existing shapes. Derive Inbox from mapped windows
without a `domain`; entries beyond the Default Node’s projection capacity
remain in the catalog and can be assigned directly.

The subscription emits one snapshot response and then objects of the form
`{"revision":8,"event":"domain.created","body":{"domain":"Dev","created_at":1795500000}}`.

| Event | Body and client action |
| --- | --- |
| `domain.created` | Node profile; add that name and metadata. |
| `domain.renamed` | `domain` and `name` as in the request. Replace the old name in the catalog, its profile and every window with that membership. |
| `domain.deleted` | `domain`; remove that name and profile. An acknowledged Force move publishes affected windows first. |
| `window.updated` | Complete window entry; replace by window ID, or insert it. |
| `window.closed` | `window_id`; remove that entry. |
| `selection.changed` | Complete selection; replace it. If it includes `last_active`, update that Node profile after the acknowledged entry. |
| `wm.changed` | `wm_ready`, optional `session`, and complete `selection`; clear prior window entries. |
| `node.cryo` | `domain` and `since` (omitted on wake); set that profile's `cryo`. A WM disconnect wakes every Node and publishes one event per Node. |

Use a different connection for commands. Each update follows the previous
revision by one. On EOF or a gap, mark the local view stale and subscribe
again. Revisions are scoped to the running daemon; no update replay. The
daemon bounds each subscriber queue and drops a slow subscriber rather
than blocking a writer or losing an event silently.


The matching WM's private text authoring accepts at most eight Window
ID/epoch pairs for a named Node; full-width decimal IDs fit within its
512-byte packet bound for both select and assignment reprojection. The WM
reports optional app metadata with `app WINDOW_ID APP_ID`, or
`app WINDOW_ID` to clear it. Metadata never changes membership.

A WM advertising `ready_cryo` supports everything below and accepts
`cryo SERIAL hold ID…` and `cryo SERIAL release ID…`. A held window gets
no configure, frame callback, keyboard or pointer focus, and a hold clears
the clipboard if that client set it. While a Node sleeps, `assign` and
`unassign` reject its windows.

A WM advertising `ready_launch_tracking` supports the Home marker
actions and accepts `track_launch SERIAL TOKEN`. When a newly created
Brave toplevel presents that token before its first map, the WM sends
`new WINDOW_ID PID TOKEN`. The corresponding window carries
`launch_token` in the snapshot and stream. The Panel uses that marker
to assign the window to the Node captured at launch, subject to the
same conditional assignment and capacity rules. The activation token
expires after 12 seconds. The URL stays on the Panel's separate private
opener connection and the browser launch path.


Animated Connect from Home uses one private, single-use preparation ticket
bound to the current WM peer and acknowledged Home. A new view selection
supersedes a prepared request. Reveal resolves
live membership again; the ticket does not store stale window IDs.
Read selection only from the normal snapshot/subscription, never from the
preparation response. A stale ticket returns `stale_connect`.

The matching WM advertises Inbox moves with `ready_return_inbox`. The
`inbox SERIAL ID ...` command clears the assigned flag for up to eight live
window IDs without opening a view; closed IDs are ignored. Wait for
`applied SERIAL` before removing the durable Node record.


A WM advertising `ready_shortcuts` also supports the earlier Inbox
actions. desktopd restores saved shortcuts on that connection. The
private `shortcuts ID CLOSE GRID SETTINGS NODE_FIRST` packet carries
Linux physical keycodes. WM changes all four bindings before returning
`applied ID`. Raw input and key repeat never cross this socket.


A WM advertising `ready_node_parity` supports all earlier shortcuts and
uses `home_node ID MODE` to enter Default Node. desktopd remembers Default
Node's mode in the live session like other Node views. `layout` or `next`
with an empty Domain targets Default Node only while it is the acknowledged
selection. It does not target Home or an inactive view.
Default Node accepts Flow and Stage modes; an older WM continues to receive
`home_node ID` and does not expose Default Node layout changes.

## Agent sessions

[Agent](../software-knowledges/artifacts/agent.md) owns the rules;
this section is the wire format. The snapshot adds `agents` and `requests`
(open requests only); both are omitted when empty.

An agent record is `{"id":"codex-1","name":"Codex","runtime":"codex","pid":4821,"node":"Dev","window_id":7,"state":"working","source":"agent","activity":"Running tests","task":"Fix the flaky test","since":1795500000,"interrupted":false}`.
A request is `{"request":5,"agent":"codex-1","kind":"approval","title":"Run nodes connect Lab","detail":"…","command":"nodes connect Lab","options":[],"state":"open","created_at":1795500000}`;
`kind` is `input` or `approval`, and `state` ends as `approved`, `denied`,
`answered`, `cancelled` or `expired`.

| Event | Body and client action |
| --- | --- |
| `agent.updated` | Complete agent record; replace by `id`, or insert it. |
| `agent.removed` | `{"agent":"codex-1"}`; remove the record and its request. |
| `request.updated` | Complete request; keep it while `open`, drop it otherwise. |

`wm.changed` and `window.closed` also clear `window_id` on affected agents,
and `domain.renamed` renames their `node`. `Snapshot.Apply` in
`internal/domainipc` is the reducer every client uses.

### Session connection

`agent.connect` is the first request on a connection that then stays open.
The connection is the agent's presence: closing it disconnects. After the
reply, the same connection accepts the other session methods in order,
each with its own `id`.

| Method | Request body | Response body |
| --- | --- | --- |
| `agent.connect` | `{"name":"Codex","runtime":"codex","task":"…"}` (runtime and task optional) | `{"agent":{…},"token":"…","session":"…"}`; `token` authorizes `agent.wait` |
| `agent.status` | `{"state":"working","activity":"…","task":"…"}`; an empty field keeps its value. States: `idle`, `working`, `waiting_input`, `completed`, `failed` | `{}` |
| `agent.attach` | `{"node":"Lab"}`; empty detaches | `{"status":"done"}` or `{"status":"approval_pending","request":5}` |
| `agent.ask` | `{"kind":"input","title":"…","detail":"…","options":["A","B"]}`; up to four options | `{"request":5}` |
| `commands.list` | `{"offset":0}` | `{"commands":[{"name":"nodes new","description":"…","args":[{"name":"name","type":"name"}],"access":"fleet","approval":false}],"next":0}`; a nonzero `next` is the next offset |
| `commands.run` | `{"name":"windows move","args":["Lab","7"],"node":"","session":"…"}`; `node` targets another Node, `session` rejects window IDs from an earlier WM session | as `agent.attach` |
| `snapshot` | `{}` | Current snapshot |

### One request per connection

| Method | Caller | Request body | Response body |
| --- | --- | --- | --- |
| `agent.wait` | Bridge | `{"agent":"codex-1","token":"…","timeout_ms":25000}`; at most 30 s | `{"directives":[…]}`, empty on timeout |
| `agent.report` | Runtime hook | As `agent.status`. The agent is the one whose bridge or runtime process is an ancestor of the caller | `{}` |
| `agents.resolve` | Shell | `{"agent":"codex-1","decision":"approve","text":"","request":0}`; decision `approve`, `deny` or `answer`; a nonzero `request` must be the open one | `{}` after an approved command ran |
| `agents.direct` | Shell | `{"agent":"codex-1","kind":"tell","text":"…"}`; kind `tell`, `interrupt` or `resume` | `{}` |
| `agents.attach` | Shell | `{"agent":"codex-1","node":"Lab"}`; empty detaches | `{}` |
| `agents.disconnect` | Shell | `{"agent":"codex-1"}` | `{}`; closes a live session and removes the record |
| `shell.serve` | Panel | `{}` | `{}`; then desktopd writes `{"run":1,"name":"apps","args":["…"],"node":"Lab","agent":"codex-1"}` and reads `{"run":1,"error":""}` on that connection |

A Home command on the same relay supplies a `view` with the approved WM
session, shown Node, whether that view is inside a Node, and any named
Node targets with their creation times. The Panel checks these values
against its current snapshot before dispatch.

A directive is `{"kind":"answer","request":5,"text":"…"}`,
`{"kind":"approval","request":5,"approved":true,"error":""}` (a nonempty
`error` is the approved command's failure; `text` carries a denial note),
`{"kind":"tell","text":"…"}`, `{"kind":"interrupt"}` or `{"kind":"resume"}`.
A wait that cannot deliver puts its directives back.

Added error codes: `forbidden` (human-only command, or a shell method
called from an agent's process tree), `unknown_command`, `invalid_args`,
`unknown_agent`, `agent_gone`, `agent_limit`, `rate_limited`,
`no_open_request`, `shell_unavailable`, and `outcome_unknown` for a Panel
that did not answer in five seconds.

Subscriptions from clients other than the session's Panel share twelve of
the sixteen places, so agents cannot keep a restarted Panel out.

### Home Comms

When desktopd opens a chat profile, `coordinator_revision` appears in the snapshot.
`coordinator-preview.changed` advances this revision for durable records
and coalesced live updates. The Panel retrieves content with
`coordinator-preview.get`. An empty body returns the compact summary;
`conversation: true` pages Home messages and `objective` plus `node`
selects a ship attempt. Message and request IDs use the durable journal
sequence independent of transient view revisions.

The operator sends `coordinator-preview.command` with an `op`.
`say` requires a request key and text. `provider` chooses a provider
and optionally sets its model, effort, mode and speed. A provider switch
without settings restores that provider's saved choices. `stop-home`
stops the active Home turn. `provider.approval` and `provider.deny`
require its current request ID. Ship `approve`, `deny`, `cancel`,
`retry` and `steer` require the objective, Node and attempt. An approval
also requires the exact request. The response acknowledges the
orchestration change; provider confirmation arrives on the event stream.

The operator can read provider model and reasoning choices on demand with
`coordinator-preview.models` and a provider ID. The response is a bounded
catalogue from the provider and creates no conversation event or model turn.

Provider tools have separate scoped callbacks inside the active turn. They
reach the same desktopd decision and journal boundary without access to
operator IPC. See [Home Comms](README.md#home-comms).
