# One interaction model for Home, Nodes and agents

**Approved by the owner on 3 December 2026**, with every recommendation in
[Decisions for the owner](#decisions-for-the-owner) taken as written. The
settled rules now live in the
[interaction model](../../software-knowledges/system/interaction-model.md),
which also tracks what is built. This page keeps the audit and the proposal
as they were reviewed.

Mothership already has the right parts: Home, Slash, a command registry, Meta
chords and agent seats. They were built one feature at a time, so each has
its own keys, names and entry points. This proposal adds no capability. It
gives the existing parts one grammar, removes duplicates, and fills the few
gaps that break a keyboard-only day.

**[Open the interactive prototype](prototype.html)** in a browser at desktop
width. It draws Home, a Node, the dock and Slash in the Classic glass style,
and its Slash runs on the real registry with the proposed changes applied.
Nodes, agents, requests and readings are sample data and every action is
simulated. Alt stands in for Meta.

## What the audit found

The audit read the working tree on 3 December 2026: every key handler in the
WM and Panel, every entry in the [registry](../../../internal/command/command.go),
the Slash parser, the Panel's controls, the agent bridge and both CLIs.
[How this was checked](#how-this-was-checked) says what was and was not run.

| # | Finding | Evidence | What it costs the user |
| --- | --- | --- | --- |
| 1 | **Two keyboards.** Home uses bare keys and a Node uses Meta chords, and the two do not line up. Slash is `/` on Home and Meta + / in a Node; Meta + / does nothing on Home. Notices are N and Meta + N. Settings are `,` and Meta + `,`. Comms has C on Home and no key in a Node. | [Home keys](../../../apps/panel/native.c#L1035), [Node chords](../../../apps/wm/nested-seat.c#L974) | Muscle memory does not carry between the two views a person switches between all day. |
| 2 | **Number 1 means three things.** Meta + 1 returns Home. `nodes 1` names the Default Node, which the Panel disables, so it always fails. Bare 1 on Home is swallowed. | [validation](../../../internal/command/command.go#L298), [Default Node off](../../../apps/panel/native_linux.go#L107) | The first number teaches a rule the next surface breaks. |
| 3 | **Opening and closing differ.** N, L, T, C and `,` toggle. D opens Systems, but inside Systems D means "adjust right". In a Node, Meta + N, Meta + `,` and Meta + / open a surface and cannot close it, because the WM holds those chords back once the Panel has the keyboard. Boards close with Q/N/Esc, L/Q/Esc, T/Esc or Esc only. | [D](../../../apps/panel/native.c#L1041), [Systems keys](../../../apps/panel/systems-board.c#L2064), [WM hold-back](../../../apps/wm/nested.c#L5879) | Each board has its own exit to remember. |
| 4 | **Movement keys vary by surface.** W A S D only (Notification Log, card menu, +N grid), arrows only (Slash, tray), or both (Systems, Muster, Transmit). Tab has six meanings. In the Notification Log, Space opens and Enter marks read; Backspace deletes at once there, needs a second press for a Bluetooth device and asks for a Wi-Fi network. | keyboard inventory, section [checked](#how-this-was-checked) | Keys must be relearned per board. One of them deletes without asking. |
| 5 | **Home's main object has no keyboard path.** Selecting a ship and opening Detail is click only. Tab walks Bluetooth planets and Wi-Fi beacons, not ships. Detail's Silent running, Turn back and Cryosleep are click only. Docking an unassigned window is a drag. | [Tab ring](../../../apps/panel/map_hud.c#L4560), [click](../../../apps/panel/map_hud.c#L2246) | "Keyboard-driven" stops at the fleet. Only the number keys reach a ship, and they connect at once. |
| 6 | **Nothing lists the keys.** The Home guide shows up to eight keys and omits C, the numbers, Enter and Tab. The Node guide shows six bare keycaps without captions. Slash `help` lists commands without keys. The modifier is "Win" in the shortcut editor and frame footer and "Meta" in the guides. | [Home guide](../../../apps/panel/map-guide.c#L161), [Node guide](../../../apps/panel/native.c#L2415) | A key is found by reading docs or by accident. |
| 7 | **The registry is not yet the one door.** It holds 88 commands. WM chords (close, pin, reorder, save loadout) and several controls (Detail's Fly, card-menu Pin and Close, Systems controls) call the operation directly. The theme switcher, input-method switch, ship selection and almost every Comms action have no command. The `mothership` CLI has agent verbs only and cannot run a command. | entry-point inventory, [CLI](../../../cmd/mothership/agent.go#L74) | "Every action is a command" is the stated rule, but Slash cannot reach some actions and cannot name the key for others. |
| 8 | **Agents reach 32 of the 88 commands, unevenly.** `node launch` is allowed and `nodes launch` is not. `nodes delete` is allowed and `nodes sleep` is not. `systems mute` is allowed and `systems volume` is not. desktopd runs eleven command names itself without the scope check Slash applies, so an agent's Home-scope command runs while the person is in a Node, while a relayed one only works when the person is on Home. | [agent path](../../../services/desktopd/internal/adapter/unixapi/agents.go#L340) | The same command gives different results by caller and by where the person happens to be. |
| 9 | **A decision can be made in four places with three vocabularies.** Toast and Notification Log say Approve / Reject. Slash and the CLI say `agents approve` / `deny` and need the agent ID. Comms says Approve / Deny for ships and Allow / Deny for Home. No surface lists everything that waits, and no key reaches it. The [earlier Home audit](../home-operations-audit/README.md) found the same gap: unread count does not say how many decisions are open. | [log](../../../apps/panel/notification-ui.c#L207), [Comms](../../../apps/panel/coordinator_preview_native.go#L704) | The person hunts for the request, then for the right word. |
| 10 | **One concept, many names.** Connect / Fly / Enter Node / Switch to / focus. Home / Disconnect / Return. Node / Domain / ship / workspace / contact. "Comms" is the agent pane, a pinned window ("Pin as comms") and the audio arcs on a ship. "Command Center" is an old form, a command, the Panel binary and a Goal that now means Slash. | [Fly](../../../apps/panel/map-profile.c#L511), [Enter Node](../../../apps/panel/coordinator_preview_native.go#L822), [Pin as comms](../../../apps/panel/card-menu.c#L116) | The mental model has to be rebuilt from labels that disagree. |
| 11 | **Duplicates and leftovers.** Fifteen ways to connect to a Node, sixteen into the Systems board. `nodes` and `nodes number` are one command; `settings` and `settings dock` open one pane; `node launch` and `nodes launch` differ only by scope. The old Command Center form is still reachable through `/command-center`. The `app_grid` shortcut is saved and ignored. `map show` and `map hide` always fail. The guide keeps a "W Default" entry for a key whose handler is gone. | entry-point inventory | Surface area to maintain and to explain, with no user benefit. |

Three documents have drifted from the code: [home-panel.md](../../software-knowledges/system/home-panel.md)
names a `maps` command that is not in the registry, the
[cargo manifest flow](../../software-knowledges/flows/use-node-cargo-manifest.md)
shows a `--from` flag Slash cannot parse, and
[COMMAND_CENTER.md](../../../apps/panel/COMMAND_CENTER.md) says `,` sets the
dock width, which is now automatic.

## Direction

Home is where you stand, Slash is how you speak, Meta is how you reach
Mothership from inside an app, and agents are crew who use the same words.
Eight rules carry that:

| Rule | What changes |
| --- | --- |
| **1. Every action is a command.** | A key, a control, a Slash row and an agent tool name the same registry command. Slash shows the key beside each command, so Slash is also the key reference. |
| **2. Meta is the Mothership key.** | Meta + key works in every view. On Home, where no app is typing, the same key also works bare. One letter per action, not two bindings. |
| **3. The key that opens a surface closes it. Esc goes back one layer.** | No per-board close keys. |
| **4. One movement grammar.** | Arrows or W A S D move, Tab goes to the next target, Enter does the main action, Space peeks or toggles, Backspace removes and asks first when it cannot be undone. A text field keeps its own keys. |
| **5. Select, then Slash.** | Slash opened on a selection starts with that subject and lists what applies to it. Anything typed still searches every command. |
| **6. One queue for what waits on you.** | Approvals, questions, failures and ready results sit in one ranked list called **Attention**, one key away in any view, decided where you are. |
| **7. Home is one key away, and so is the way back.** | Meta returns Home. Meta + Tab returns to the previous view. |
| **8. One word per concept.** | See [Words](#words). |

Agents already follow the rule that matters most: they act from a seat, never
take the person's view without approval, and report their own state. That
stays as it is.

### Keys

| To | Any view | On Home, also | Command |
| --- | --- | --- | --- |
| Open Slash | Meta + / | / | |
| Return Home | Meta tap, Meta + 1 | | `home` |
| Go back to the previous view | Meta + Tab tap | Enter on the ship Home returned you to | `back` |
| Connect to a Node | Meta + 2–9 | 2–9, or Tab then Enter | `nodes connect` |
| Open Attention | Meta + A | A | `attention` |
| Open Comms | Meta + C | C | `comms` |
| Open Notices | Meta + N | N | `notices` |
| Open settings for this view | Meta + , | , | `settings` |
| List commands and keys | Meta + ? | ? | `help` |
| Act on the focused window | Meta + M, Q, P, Shift + 1–9, Shift + arrows | | `windows …` |
| Home boards: Systems, Missions, Themes, Reload | | D, L, T, R | `systems`, `missions`, `theme`, `settings reload` |

- **On Home, Tab walks the fleet.** Ships in number order, then unassigned
  windows, then the Bluetooth and Wi-Fi targets Tab already walks. Enter
  connects, Space opens Detail, `/` opens Slash on the selection. This
  extends the existing ring and keeps D for Systems.
- **Number 1 is Home in every spelling.** Meta + 1, bare 1 and `nodes 1`.
- **The Home guide shows what applies now**, not a fixed list: five items
  when nothing is selected, four for a selected ship. D, L, T, R and G keep
  working and appear in Slash and `help`.
- Meta + Tab already orders Nodes by recency, so a quick tap is nearly
  "back" today. The change is to include Home in that order.

### Slash

- **The empty prompt is contextual.** Attention first, then what applies
  here (the selected ship, or the focused window and this Node), then where
  you can go, then the modules.
- **Rows show keys.** `help`, or `?`, lists every command for the view with
  its key.
- **A subject is a chip.** Slash on a ship, a window or a request starts with
  that chip. Backspace removes it, as it removes any term. The Node card
  menu (Meta + M) becomes Slash on the focused window: one component, not
  two.
- **Plain language is addressed, not rejected.** Text that matches no
  command offers "Tell" rows: the agent in this Node first, then Mothership.
  `@name` narrows the addressee. This is `agents tell` and `comms <text>`
  with nothing new behind it.
- **A Home-only command typed in a Node is shown dimmed** with what Enter
  will do: return Home, then run it there. Today it reads "No matching
  command". See [decision 2](#decisions-for-the-owner).

### Agents

- **Attention is one list.** Rank: approval, question, failure, ready
  result. A ship tag shows the same state as a still mark: `!`, `?`, a cross
  or a tick. A new item sends the existing single amber sweep; nothing
  loops.
- **Decide in place.** Meta + A opens the top request in Slash with the exact
  command and why it needs you. Enter approves. A typed note denies with that
  note, or answers a question. Tab is the next request. "Go and look"
  connects to the agent's window, and Meta + Tab comes back.
- **Requests, not agent IDs.** `approve`, `deny` and `answer` act on a
  request and default to the top one. They replace `agents approve <id>` and
  cover Comms requests as well as bridge requests.
- **Same command, same result.** Scope describes where the caller is: the
  view for a person, the seat for an agent. Every command gets an explicit
  access class, and the uneven pairs in finding 8 are settled on purpose.

### Words

| Concept | Use | Retire |
| --- | --- | --- |
| Where windows live | **Node**. A ship is its picture on the map. | Domain, workspace and contact in UI and agent-facing text |
| Go into a Node | **Connect** | Fly, Enter Node, Switch to |
| Leave to Home | **Home**, "Return Home" | Disconnect |
| The command line | **Slash** | Command Center as a form, a command and a Goal title |
| Talking to Mothership or an agent | **Comms** | Home Chat, `coordinate`. "Pin as comms" becomes **Pin to Home**. |
| What waits on you | **Attention** | waiting, pending, needs you |
| Settle a request | **Approve / Deny** | Reject, Allow |
| Ask an agent to stop | **Stop** | interrupt |
| The log | **Notices** | Notification Log, `notifications` |
| The modifier | **Meta** | Win |
| The Home agent | **Mothership** | Home, coordinator |

### Registry: 88 commands become 87

| Change | Commands |
| --- | --- |
| Renamed | `coordinate` → `comms`; `notifications…` → `notices…`; `node next` → `windows next`; `node layout` → `layout`; `node volume` → `volume`; `agents interrupt` → `agents stop` |
| Merged | `node launch` into `nodes launch [node]`; `node silent` into `nodes silent [mode] [node]`, which also gives Home the command it lacks. The Node defaults to the one you are in, so the singular `node` module goes away. |
| Request-centred | `agents approve`, `deny`, `answer` → `approve [request]`, `deny [request] [text]`, `answer [request] <text>` |
| Removed | `nodes number`, `settings dock`, `command-center` |
| Added | `attention`, `back`, `theme` |
| Widened | `nodes connect` works in every view and takes a name or a number |

Also retire the old Command Center form, the `app_grid` shortcut and the
`map show` and `map hide` verbs. The shortcut editor should refuse a letter a
built-in chord already owns; today only Close = Settings is refused.

## What T3 Code and Orca contributed

Both are sidebar applications for coding agents. Their layout does not fit a
desktop, but several mechanisms do.

| Mechanism | Source | Here |
| --- | --- | --- |
| The palette shows each action's shortcut | T3 Code | Rule 1: Slash rows and `help` carry keys |
| "What needs me" is the palette's empty state, ranked | Orca | Attention section at the top of Slash |
| One ranked status vocabulary; only attention draws the eye | T3 Code | Rank and marks in [Agents](#agents) |
| Approvals answered where you are; a typed reply declines with feedback | T3 Code | Rule 6 |
| Addressing by sigil in one input | T3 Code | `@name` in Slash |
| One chord opens, focuses and dismisses | Orca | Rule 3 |
| One-step back through visited places | both | `back` |
| Agents never take the view; they report their own state | Orca | Already Mothership's rule; kept |

Not taken: a permanent sidebar, a chat-first home, in-app tabs and splits,
status guessed from terminal titles, permissive agent defaults, toast stacks
as the main alert, and T3's Settle / Snooze / Archive triage, which is more
states than a fleet of Nodes needs today.

## Using the prototype

The side column has a seven-step daily loop that ticks itself off, a command
trace showing which registry command each key, control, Slash row or agent
call ran, and the registry diff. **Agent event** steps through an agent
acting in its own Node, asking for a view change, and failing. A link can
open a state directly, for example `prototype.html#keys=2,M+/,type:sys`
(`M+` is Meta, `S+` is Shift, `tap` is a bare Meta tap).

Two open choices are toggles in the top bar:

- **Home-only command typed in a Node:** Return Home and run (proposed) or
  Hidden (today).
- **Walk the fleet with:** Tab (proposed) or W A S D, which takes D away from
  Systems.

Not in the prototype: the Node switcher strip, Alt + Tab, real boards (they
open as labelled placeholders because the proposal does not change them),
the Atlas finish and roaming motion.

## Decisions for the owner

1. **Meta everywhere, bare on Home.** Recommended. It removes finding 1
   without taking any current key away.
2. **Home-only commands from a Node.** Recommended: show them dimmed and
   return Home on Enter. This sits next to the rule set on 27 November 2026
   that system UI must never open in a Node. The board still opens only on
   Home, after a visible view change, but the call is the owner's.
3. **Tab or W A S D for the fleet.** Recommended: Tab. It extends the ring
   that exists and keeps D.
4. **A contextual Home guide** with D, L, T, R and G moved to Slash and
   `help`. Recommended.
5. **Attention's marks.** The count in the Home frame header and the amber
   corner on the bell are new visuals. They need their own shell-design
   preview before native work.
6. **The renames** in [Words](#words) and the registry table: all, or which.
7. **Retiring** the Command Center form and the leftovers in finding 11.

## If approved

Each step is small and useful on its own. Per the
[knowledge workflow](../../software-knowledges/README.md), each updates its
Goal and Flow first.

1. **Words and leftovers.** Labels, registry names, docs; delete dead
   entries. No behaviour changes. Owners: [registry](../../../internal/command/command.go),
   [Command Center flow](../../software-knowledges/flows/use-command-center.md),
   [Home Panel](../../software-knowledges/system/home-panel.md).
2. **Keys.** The Panel accepts Meta + key on Home and while its own overlay
   has the keyboard. The WM already leaves those chords to the focused
   Panel, so rule 3 should need no protocol change; this is read from the
   code, not tested. The WM sends two more Node chords, A and C, the way it
   sends N today. Boards adopt rule 4. Owner: [keyboard navigation](../../software-knowledges/system/shell-design.md#keyboard-navigation).
3. **Fleet walk.** Ships and unassigned windows join the Tab ring; Space
   opens Detail. Owner: [Home fleet contract](../../software-knowledges/system/center-map-ui.md).
4. **Slash.** Keys in rows, the contextual empty prompt, subject chips, Tell
   rows. The card menu becomes Slash on a window.
5. **Attention.** One list over bridge and Comms requests; `attention`,
   `approve`, `deny`, `answer`. Owner: [Work with agents](../../software-knowledges/flows/work-with-agents.md).
6. **Parity.** Route WM chords and controls through the registry, classify
   access for the remaining commands, and add a CLI verb that runs a command.

## How this was checked

- **Audit.** Code was read, not run. Three inventories were compiled (every
  key handler; every registry, Slash, control, bridge and CLI entry point;
  T3 Code's and Orca's public docs and source). The cited lines for findings
  1–3, 5, 6, 8 and 9, and the labels in finding 10, were then re-read.
  Findings 4, 7 and 11 rest on the inventories and were not re-read line by
  line. One inventory claim was wrong and is corrected here: the "W Default"
  guide entry is hidden while the Default Node is disabled, so it is a
  leftover, not a visible dead key.
- **Prototype.** A scripted test drove 47 checks through the prototype's own
  key handlers against a stand-in page, covering each step of the daily
  loop, both toggles and every one of the 87 commands; all pass. Nine states
  were rendered and looked at. Nobody has yet driven it by hand in a browser.
- **Not established.** Native cost and feel of any change; how Meta + key
  behaves under an outer compositor that reserves chords; input-method
  composition while Slash is scoped; whether one Attention list can read
  Comms requests without a desktopd change.
