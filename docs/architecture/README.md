# Architecture

## Scope

Build an original Go WM and native shell. GTK4 and wlroots are system
libraries, not the ownership boundary for our application policy. Driftwm
is a reference, not a fork. No 3D space, browser adapter, external broker,
event sourcing, or one daemon per domain in the first milestone.

## Boundaries

| Part | Owns | Connects over |
| --- | --- | --- |
| WM | Live windows, input, focus, window geometry and output composition | Wayland to clients; a local control socket to desktopd |
| Panel | Dock, palette, Home fleet layout and UI state | Wayland layer-shell for placement; local control to desktopd |
| desktopd | Domain names, live Window membership and resolution of Domain commands | Local control socket to WM; no Wayland dependency |

Commands ask for work. Events describe completed state changes. A reconnect
takes a snapshot before consuming updates. Window IDs are scoped to a WM
session; neither PID nor title is a durable key. Frame timing and pixel buffers stay on the drawing path; desktopd does not
receive pointer motion. See [Home fleet rendering and input](center-map-rendering.md)
for the scoped Wayland ship contacts and [Scene glass](shell-scene-glass.md)
for analog popup backdrops. A panel or desktopd failure must not stop
basic window management.

### User commands

The command registry in `internal/command` defines public names, arguments,
scope, availability, confirmation and the access a caller other than the
human needs. It has no UI dependency. Slash uses the same metadata for
discovery, completion and help, and desktopd uses it to list and authorize
commands for [agents](#agent-plane). The execution boundary accepts a command name, resolved arguments and
the acknowledged view. It returns the operation result through a completion
callback. GTK controls and keyboard adapters share the command or call the
same operation when their interaction needs additional state.

desktopd continues to own Node mutations and view selection. The WM continues
to own window operations. An authenticated Panel can request a semantic
window operation against the focused app or an exact Window ID in the active
projection. The reply distinguishes acceptance, an ineligible or stale
target, and an action that made no change. Frame data, gestures and modal
keyboard capture use their existing paths.

Commands use installed desktop entry IDs or live session Window IDs;
display names and window titles are completion labels. A client can use
the registry and typed execution boundary without emulating Slash.
See [Slash in a Node](../software-knowledges/flows/use-command-center.md#slash-in-a-node).

### Agent plane

External agent runtimes take part through desktopd, not through the Panel
or the WM. See the [Agent artifact](../software-knowledges/artifacts/agent.md)
for rules and [agent sessions](desktopd-client-ipc.md#agent-sessions) for the wire.

| Plane | Owner | Decision |
| --- | --- | --- |
| Command | `internal/command` | One registry for Slash, shell controls, desktopd and agents. Each entry carries an access class; a new entry is human-only. No second command list. |
| State | desktopd | The existing snapshot and ordered event stream, extended with agents and their open requests. Clients fold events with one shared reducer. Agent status is coalesced and rate limited before it is published. |
| Integration | `mothership mcp` | A stdio MCP server per runtime (`internal/agentbridge`) that holds the agent's session, follows the stream and exposes seven tools. It carries no policy. Lifecycle hooks report through `mothership agent report`. |
| Presentation | Panel | Agent notices, the Node attention mark and the Slash `agents` commands are derived from the stream. The Panel also executes the commands it owns when desktopd relays them. |

desktopd authorizes every agent command, stores a command that needs
approval, and runs the stored command when the human approves. It runs
Node and view operations through the same serialized WM path as the
shell. For a command the Panel owns it writes one packet on the Panel's
`shell.serve` connection and waits up to five seconds for the result; the
Panel executes it on the GTK thread with the same registry checks as
Slash, for the agent's Node instead of the shown view. Nothing on this
path carries frames or input, and the WM is involved only when an approved
view command runs.

The external presence bridge uses stdio MCP so it can work with multiple
independently started runtimes. Home Comms can also supervise local Codex
App Server and Claude Agent SDK turns in the regular session. The provider
owns sign-in, inference, native sessions, and tool execution. desktopd
owns scoped delegation, operator decisions, attempt state, and the visible
conversation. See [Home Comms](#home-comms).

**Trust boundary.** The socket is private to the user and the session.
desktopd identifies a peer with `SO_PEERCRED` and `/proc`: it places an
agent by its nearest window-owning ancestor, accepts `shell.serve` only
from this session's Panel binary, and refuses shell methods to any process
inside a live agent's process tree. These checks stop an agent and its
tools from acting as the human by accident or simple misuse. They are not
isolation between programs of one user; that remains the job of the
runtime's own sandbox and approvals, which Mothership neither replaces nor
bypasses.

### Node reactors

Design approved 2026-12-02, not built: each Node's processes run in their own cgroup v2
leaf for per-Node accounting and the Cryosleep freezer. See
[Node reactors](node-reactors.md).

### Primary desktop gaps

Proposed 2026-12-02, not approved:
[Screen cast](screen-cast.md) (implemented 2026-12-02) reuses
`xdg-desktop-portal-wlr` with a Panel picker on a private socket and WM
capture globals admitted only to that backend.
[Bridge stations](bridge-stations.md) replace the single native output
with an output list and per-station Node projections. The
[muster roll](../software-knowledges/flows/muster-fleet-at-login.md)
(implemented 2026-12-02) is a Panel-owned state file of entry IDs, layouts
and Flow sizes, never window IDs or app state; the WM reports and applies
sizes over map-pointer v44 and desktopd presets a hidden Node's layout
with `node.layout`. [Night watch](../software-knowledges/flows/control-power.md) (implemented
2026-12-02) is a 3×1D LUT colour transform the WM sets on the native output
when the authenticated Panel sends `set_night_watch`; the Panel owns the
schedule and the WM owns the ramp. Brightness keys reach the Panel as
`brightness_key`; the Panel sets the backlight through logind.
[Window Rules](../software-knowledges/flows/float-windows-by-rule.md)
(implemented 2026-12-09) are Panel-owned user configuration. The
authenticated Panel replaces the WM's table with `float_rules_begin`,
`float_rule` and `float_rules_commit` (map-pointer v46) after each
authentication and Save. The WM matches only at map time and marks a match
as a one-shot Float that survives the first Node assignment.
`window_rule_pick` makes the WM own pointer and keys until a click, Enter,
Escape or a scope change, and `window_rule_pick_result` returns the window
ID, app ID and title to the Panel only. `window_action` kind `float` floats
without toggling. Rule text never reaches desktopd or logs.

### Frame media decks

Implemented 2026-12-11, map-pointer v47. The Panel keeps MPRIS, artwork
and audio capture; the WM keeps the frame and its hit targets. The WM sends
`focused_window` with whether that window shows a deck. The authenticated
Panel sends `set_window_media` (track, state, controls and position, which
the WM advances while playing), `set_window_media_art` (a premultiplied
image of at most 128 px in an fd) and `set_window_media_levels` (24 band
bytes, then smoothed sub-bass and kick bytes, at most 30 per second while
playing). Deck presses and keyboard media keys return as
`window_media_action`; a zero ID means no deck had focus and the Panel uses
its selected player. Wheel steps over a deck return as `window_media_volume`;
the Panel sets that window's streams with pactl and answers with
`set_window_media_volume` for the readout. The WM picks the artwork tint
from the image it already holds. A Panel that leaves takes its decks with it. Levels
are a meter, not frame data; pointer events stay in the WM.

### Window status

Implemented 2026-12-26, map-pointer v52; v53 adds quiet scales. The Panel owns process load, captures
and agents and sends `set_window_status` (lit scale ticks, flags and one note)
for a window when it changes. The WM owns the title and whether a client
answers `xdg_wm_base` pings, and shows its own note first. In v55 the WM names
the windows of each shared frame (`window_unit`), and the Panel returns their
summed load (`set_window_total`). The WM flips between the two on a click and
reports it (`frame_load_total`); the Panel saves it and sends it back at start
(`set_frame_load_total`). See the
[flow](../software-knowledges/flows/show-window-status.md).

### App window tabs

Implemented 2026-12-26, map-pointer v54. The Panel owns the setting and sends
`set_group_by_app`. The WM owns the tab stacks as window state: only the open
tab of a stack takes a slot in Flow or Stage, so layout, groups, pins and the
tray see one window. Opening another tab hands it the frame's bounds, state,
order and tray card. desktopd keeps the Node membership of each window and does
not know about tabs. The joining rules are in `apps/wm/window-tabs.h`. See the
[flow](../software-knowledges/flows/group-app-windows-as-tabs.md).

### Home Comms

The supply of work is the conversation inside the left side of Home. The
Center Map reflows into the remaining frame. A fleet selection and the
matching delegation row address the same Node. Panel keeps the draft
and selected detail locally. The WM changes only authenticated pointer
routing, so a focused composer and fleet contacts can coexist.

desktopd extends its existing Coordinator journal and ordered subscription.
A typed operator command or a scoped provider tool commits intent before
running a provider effect. Provider session IDs, starts, approvals and
outcomes return as facts. Text deltas are coalesced into an in-memory
projection and published at most five times a second per active turn.
Goal, task and conversation queries share this journal. A goal groups delegated attempts under the first task ID and keeps the operator’s intent, completion mode, causal handoff and last decision revision. A scoped goal query pages its member tasks. The Panel can read earlier pending goals by cursor. A task’s returned file locator is scoped to its original workspace, attempt, path and recorded digest. Panel reads and verifies the file locally on demand. Rendering and input stay off this stream. After restart, active runs are recorded as interrupted with unknown
outcomes. Starting another turn is an explicit decision.

| Boundary | Owner |
| --- | --- |
| Runtime | Codex App Server uses stdio JSON-RPC. The optional Claude runner uses the official Agent SDK and in-process MCP tools. Both retain native permission and session semantics. Provider processes are bounded to a turn in this candidate. |
| Coordination | An operator turn creates a goal when Home delegates work. Terminal ship events and operator feedback queue a scoped Home turn for that goal. Home can try a distinct check, send a revision to another ship, request the missing information or deliver the result. desktopd checks the goal, cause, workspace and live work before committing each effect. Older journal entries without a goal keep their summary-only behavior. |
| Switch | Home chooses a provider between turns. The visible conversation remains continuous, with a bounded handoff of up to six recent messages when needed. Each provider resumes its own history. Each ship attempt and retry stays bound to its original provider and workspace. When a Codex Home thread predates the desktop tools, the next operator message starts a thread with the current tools and a bounded handoff. The original native transcript and visible conversation remain in their stores. Existing scoped goal evaluation threads retain their own session. |
| Trust | Only Home has coordination tools. A direct operator turn can also use the desktop command registry through the existing Panel relay. The exact action waits for a Comms approval. Ship runtime processes cannot speak to the private desktop socket as the operator. Provider sandboxes and permission modes govern filesystem, shell and network behavior. |
| Recovery | A local private bounded journal stores orchestration facts, provider session locators, visible messages and compact results. Provider history remains in the runtime's own store. No separate broker, database, or inference service is required. |

See [Work with agents](../software-knowledges/flows/work-with-agents.md#home-comms)
and [Home Comms profiles and setup](../../services/desktopd/README.md#home-comms).

### GTK theme boundary

The Panel pins GTK's built-in `Default` base and color scheme in its own
`GtkSettings` and applies the [shell's styles](../software-knowledges/system/shell-design.md).
It clears the inherited `GTK_THEME` before GTK initializes and passes that
value to apps it launches as a client override.

Each [theme pack](../../themes/README.md) contains the native shell appearance
and a named GTK4 client theme. The WM and Panel resolve one shell selection at
startup. The compositor paints frames and groups from its process-local palette
and cached material images. The Panel applies the same roles and pack CSS on its
pinned GTK base. Shell selection and client GTK selection are independent.
The [Home switcher](../software-knowledges/flows/use-gtk-application-theme.md#switch-the-shell-theme-from-home)
prepares a draft palette, stylesheet and wallpaper in Panel. The switcher
itself keeps the active palette while the rest of Home previews the draft.
Apply sends only a pack locator and a serial over the authenticated Panel
Wayland connection. The WM saves the locator atomically, changes its palette
and acknowledges the result. Cached compositor paint keys include the palette
generation. Panel promotes the prepared draft on success and restores its
previous appearance on failure.

The apply task selects both and publishes the client scheme through the existing
`org.freedesktop.portal.Settings` backend.
The Ghostty launcher also reads the saved theme for each launch when there
is no explicit override. Keep application styling at the theme level. A
shared GTK4 user stylesheet has a higher priority and can override Panel
styles.

### Panel replacement boundary

The session launcher owns a live Panel replacement; see
[Replace the Panel live](../software-knowledges/flows/replace-panel-live.md).
It serves a private `0600` socket, `mothership-session.sock`, in the
session runtime directory for a same-UID `mothership replace-panel`
client. The socket carries one request and one result, never frames,
pointer events or WM state. The launcher stops the old Panel with the
SIGUSR1 handoff, starts the candidate with the session environment, and
writes the new Panel PID on the identity pipe that stays open for the
session. The WM authenticates only the latest PID and replays Panel state
when the new map pointer watches the command-center surface. desktopd
only sees a subscriber reconnect. The launcher is a child subreaper so
apps launched from a replaced Panel keep running and stop with the
session. A candidate must have the same Wayland and desktopd contract
as the running session; WM or desktopd changes still need a new session.

### Wayland input method

The WM relays `zwp_text_input_v3` for the focused surface to Fcitx 5 over
`zwp_input_method_v2` on the existing seat ([relay](../../apps/wm/input-method.c)).
The relay follows the seat's keyboard focus, so a focus change, a closed
window or lost session focus deactivates the field and hides its popup, and
later composition for the old field is dropped. Mothership handles its
shortcuts before passing keys and modifiers to an active input-method grab.
Fcitx uses `zwp_virtual_keyboard_v1` to forward unhandled keys. Those events
go to the current focus target, bypassing the WM shortcut handler and the
grab. The physical keyboard stays on the seat while Fcitx's keymap matches
it, so Wayland keyboard focus and the client keymap stay stable when the
virtual keyboard comes and goes. When Fcitx exits, its grab ends and
ordinary delivery resumes. See the [Fcitx Wayland guide](https://fcitx-im.org/wiki/Using_Fcitx_5_on_Wayland)
and [Fcitx's virtual keyboard lifecycle discussion](https://github.com/swaywm/sway/issues/8143).

The session launcher starts the installed `fcitx5` once the WM is ready, when
the user's environment selects Fcitx (`XMODIFIERS=@im=fcitx` or an `fcitx` IM
module variable). It uses the session's private application bus and the child
display. The launcher writes `i<PID>` on the existing Panel identity pipe;
only that client sees the input-method and virtual-keyboard globals, and
`i0` withdraws it when Fcitx exits. The nested daemon uses a session-local
copy of the user's Fcitx configuration so testing does not write back to the
parent desktop's profile. The native daemon uses the user's normal Fcitx
configuration. A missing daemon or bus is reported and the session starts
without it. On exit the launcher asks Fcitx to quit over the bus, then signals it.

Candidate popups sit in their own scene layer above every other layer. The
WM places each one below the focused client's caret rectangle, flipped above
when there is more room, and slid inside the output ([placement](../../apps/wm/input-popup.h)).
A popup takes pointer input but never keyboard focus. See the
[input method flow](../software-knowledges/flows/use-fcitx-input-method.md).

## First milestones

1. Toolchain: enter the pinned devenv shell and run `task versions`.
2. Panel: prove dock/overlay placement and focus restoration on Niri.
3. Compositor: launch a nested session, open two real Wayland windows,
   focus and pan without the panel or desktopd.
4. Flow: assign two same-app windows to different flows and confirm moving
   one does not change membership. Test restart/reconnect separately.
5. Native runtime: only after nested acceptance, measure frame pacing in a
   separate native session; nested results do not prove native GPU behavior.
