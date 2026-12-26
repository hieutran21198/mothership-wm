# Interaction model

One grammar for Home, Nodes and agents. It owns the rules that every key,
control, Slash row and agent tool follows. The surfaces keep their own
documents: [Home Panel](home-panel.md) for the dock and Slash,
[Home fleet](center-map-ui.md) for the map, [shell design](shell-design.md)
for visuals, and the [command registry](../../../internal/command/command.go)
for names, arguments, scope and access.

**Status:** approved by the owner 2026-12-03, from the
[audit and prototype](../../explorations/interaction-model/README.md).
[Implementation status](#implementation-status) says what is built.

## Rules

| Rule | Commitment |
| --- | --- |
| IM-1 Every action is a command | A key, a control, a Slash row and an agent tool name the same registry command. Slash shows the key beside each command, so Slash is also the key reference. |
| IM-2 Meta is the Mothership key | Meta + key works in every view. On Home, where no app is typing, the same key also works bare. A Home-only board has a bare key only. |
| IM-3 The opener closes; Esc goes back | The key that opens a surface closes it. Esc closes one layer. No board has its own close key. |
| IM-4 One movement grammar | Arrows or W A S D move. Tab goes to the next target. Enter does the main action. Space peeks or toggles. Backspace removes, and asks first when it cannot be undone. A text field keeps its own keys, and there the arrows move. |
| IM-5 Select, then Slash | Slash opened on a selection starts with that subject and lists what applies to it. Typed text still searches every command. |
| IM-6 One queue for what waits on you | Approvals, questions, failures and ready results are one ranked list, **Attention**, one key away in any view and decided where you are. |
| IM-7 Home and back are one key each | Meta returns Home. Meta + Tab returns to the previous view. |
| IM-8 One word per concept | See [Words](#words). |

Agents act from a seat. They use the same commands, never change what the
person sees without approval, and report their own state. The
[Agent rules](../artifacts/agent.md) own that.

A machine-wide board still opens only on Home
([Home Panel](home-panel.md#actions-and-readouts)). Slash in a Node lists a
Home-only command dimmed; Enter returns Home and runs it there.

## Keys

| To | Any view | On Home, also | Command |
| --- | --- | --- | --- |
| Open Slash | Meta + / | / | |
| Return Home | Meta tap, Meta + 1 | | `home` |
| Go back to the previous view | Slash `back`; Meta + Tab tap for the previous Node | | `back` |
| Connect to a Node | Meta + 2–9 | 2–9, or Tab then Enter | `nodes connect` |
| Open Attention | Meta + A | A | `attention` |
| Open Comms | Meta + C | C | `comms` |
| Open Notices | Meta + N | N | `notices` |
| Open settings for this view | Meta + , | , | `settings` |
| List commands and keys | Meta + ? | ? | `help` |
| Act on the focused window | Meta + M, Q, P, Shift + 1–9, Shift + arrows | | `windows …` |
| Next or previous [tab](../flows/group-app-windows-as-tabs.md) of a frame | Meta + `, Meta + Shift + ` | | |
| Separate a tab, or join it again | Meta + T | | |
| Home boards | | D Systems, L Missions, T Themes, B Wallpaper, R Reload | `systems`, `missions`, `theme`, `wallpaper`, `settings reload` |

- Number 1 is Home in every spelling: Meta + 1, bare 1 and `nodes 1`.
- On Home, Tab walks the fleet: ships in number order, then unassigned
  windows, then Bluetooth and Wi-Fi targets. Enter connects, Space opens
  Detail and `/` opens Slash on the selection.
- A guide shows what applies now. It never creates a binding.

## Slash

- The empty prompt is contextual: Attention, then what applies here, then
  where you can go, then the modules.
- A subject is a chip. Backspace removes it like any term.
- Text that matches no command offers Tell rows: the agent in this Node
  first, then Mothership. `@name` narrows the addressee.
- A Node argument defaults to the Node you are in.

## Attention

Rank: approval, question, failure, ready result. A ship tag shows the same
state as a still mark. A new item sends the existing single amber sweep and
nothing loops. Enter approves. A typed note denies with that note, or
answers a question. Tab is the next request.

## Words

| Concept | Use | Not |
| --- | --- | --- |
| Where windows live | **Node**. A ship is its picture on the map. | Domain, workspace or contact in UI and agent-facing text |
| Go into a Node | **Connect** | Fly, Enter Node, Switch to |
| Leave to Home | **Home**, "Return Home" | Disconnect |
| The command line | **Slash** | Command Center |
| Talking to Mothership or an agent | **Comms** | Home Chat, coordinate |
| A window shown beside its ship on Home | **Pinned**, "Pin to Home" | Pin as comms |
| What waits on you | **Attention** | waiting, pending |
| Settle a request | **Approve / Deny** | Reject, Allow |
| Ask an agent to stop | **Stop** | interrupt |
| The log | **Notices**, the Notices board | Notification Log |
| The modifier | **Meta** | Win |
| The Home agent | **Mothership** | Home, coordinator |

Model and wire names such as `Domain` and the `interrupt` directive stay as
they are; they are not shown to a person or an agent.

## Implementation status

Everything marked built is from 2026-12-03 and awaits native acceptance: it
compiles, the unit and headless checks pass, and nobody has yet used it in a
session.

| Step | Built | Not built |
| --- | --- | --- |
| 1. Words and leftovers | Registry: `comms`, `notices`, `layout`, `volume`, `windows next`, `agents stop`, `theme`; `nodes launch [node]` and `nodes silent [mode] [node]` replace the `node` forms; `nodes connect` works in every view by name or number, and number 1 is Home; `nodes number`, `settings dock` and `command-center` are gone. Labels follow [Words](#words). | The old Command Center form is still the fallback shown when no dock is up. The `app_grid` shortcut, `map show`, `map hide` and the `node_apps` and `legacy_pin` protocol entries remain, because removing them changes a contract between parts. |
| 2. Keys | Meta + `/`, `?`, N, `,` and C work on Home, from a shell text field, and over an app in a Node; the chord that opened a surface closes it. `?` opens Slash on `help`. Q no longer closes the logs. `back` returns to the previous view. Arrows join W A S D in the Notices board, the card menu, the window grid and the theme switcher. | Meta + A waits for Attention. Meta + Tab still lists Nodes only, so Home is reached with a Meta tap. |
| 3. Fleet walk | Tab walks ships, then planets and beacons, then the dock. Space opens Detail. The Home guide shows the keys for what is selected. | Unassigned window markers are not in the ring. |
| 4. Slash | A command's row shows its key, and so does `help`. A Home-only command typed in a Node reads **Returns Home**; Enter returns Home and runs it there. | The contextual empty prompt, subject chips, Tell rows and `@name`. The card menu is still its own component. |
| 5. Attention | | All of it. Its marks need a shell-design preview first. `agents approve`, `deny` and `answer` remain until then. |
| 6. Parity | An agent's `nodes launch` or `nodes silent` is authorized against the Node the command names. | Routing WM chords and the remaining controls through the registry, an access class for every command, and a CLI verb that runs a command. |

Known exceptions to the rules:

- **IM-3, Systems.** D opens the Systems board, and inside it D adjusts to
  the right as part of W A S D. Esc closes it.
- **IM-3, arcade.** G starts the arcade and only Esc ends it.
- **IM-4, Notices.** Backspace deletes one notice at once, and Shift +
  Backspace deletes all in view, without asking.
- **IM-4, settings scales.** On a focused scale, Left / Right and A / D
  adjust the value, while Up / Down and W / S move to the previous or next
  target. On the Home Settings rail every movement key walks the rail and
  the lit section follows the focus. `[` and `]` page between sections.
- **IM-2, rebinding.** The shortcut editor still accepts a letter a built-in
  chord owns. A custom key wins over Meta + C, M and S; Meta + N and P win
  over a custom key.
