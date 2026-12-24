# Mark windows that need attention in the preview lane

**Status:** Design approved by the owner 2026-11-30 ([Panel additions preview](../system/panel-additions-preview.html)). Implemented 2026-11-30 on private shell protocol v37: activation and single-window notification marks, the card corner and sweep, the `+N` corner, sweep and description, the grid tile corner and description, focus and unmap clearing, Panel restart replay, and no pulse in a silent Node. Per-card accessible names remain an open decision. Native acceptance (F-ATTN-1 to F-ATTN-4) is pending.
Supports [Notice which window in a Node needs attention](../goals/manage-windows.md#notice-which-window-in-a-node-needs-attention).
Surface: the [Node Panel preview lane](../system/home-panel.md#node-panel).
Color and event tiers follow the [HUD language](../system/center-map-ui.md#hud-language):
amber is reserved for attention, events play once and settle.

Trigger and preconditions: a mapped app window in any Node asks for
attention while it is not the focused window of the active view.
Participants and outcome: the app, the WM and the Panel. The window's card
(or `+N`) shows a steady amber corner mark until the window is focused.
Local transaction or state change: the WM owns one attention flag per live
window, beside its focus and mapping state. The Panel owns only the source
policy for notifications and the `+N` button paint. desktopd is not involved
and receives no notice text.
Failure and recovery: a stale or unmapped window ID marks nothing. A Panel
restart replays the WM's current marks. A WM restart clears all marks with
the session.

## What the WM knows today

- The WM creates `xdg_activation_v1` but only honours tokens it issued for
  tracked launches; every other `activate` request is dropped
  (`apps/wm/nested.c` `on_launch_activation`). No request moves focus or
  marks a window. There is no Xwayland and `xdg_toplevel` has no urgency
  hint, so activation is the Wayland attention signal (for example a
  terminal bell or an app calling present without focus).
- The Panel already resolves an app notification to one exact window when
  a single mapped window matches the sender
  ([Ingress](show-notifications.md#ingress), `notificationOrigin` in
  `apps/panel/notification.go`).
- The Panel resolves System Tray **NeedsAttention** items only to Nodes,
  not windows (`apps/panel/tray_attention.go`). This slice does not use it.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Request | App → WM | The app sends `xdg_activation_v1.activate` with a valid token for its toplevel. If the window is already the focused window of the active view, nothing happens. A tracked launch token keeps its current catalogue behavior and marks nothing. Otherwise the WM does not move focus and sets the window's attention flag. |
| Notify | App → Panel → WM | An app notification arrives on the Panel's private bus. When [Ingress](show-notifications.md#ingress) resolves it to exactly one mapped window, the Panel asks the WM to mark that window ID. Mothership notices, **From the Void** and multi-window senders mark nothing. The WM ignores the request for a focused, unmapped or unknown window. |
| Hold | WM | The flag records when it started. It survives Node moves, layout and Flow/Stage switches, minimize, reorder and group changes. A second request while marked changes nothing and does not pulse again. |
| Report | WM → Panel | On the private shell connection the WM sends each change with the window ID and state, and replays current marks when the Panel starts watching. With the existing `+N` count it sends how many hidden windows are marked. No pixels or pointer positions are sent. |
| Draw card | WM | On a visible card of the active Node, draw a solid amber 45° triangle filling the card's top-right corner, inside its clipped painted bounds. It scales with the card height, rides reorder and Stage motion, and clips with the card at the lane edges. In a group tile, mark only the member that asked. The focus corners and underline stay cyan and unchanged. |
| Pulse card | WM | When the flag starts while the card is visible, one amber sweep crosses the card once (about 700 ms) and the corner mark holds still. With motion off, show only the mark. Entering a Node whose windows are already marked shows steady marks without a pulse. |
| Draw `+N` | Panel | While any hidden window is marked, `+N` shows the same amber corner on its face and its accessible description adds **N need attention**. One sweep plays when a hidden window starts attention, not when a marked card scrolls out of view. In the `+N` grid the WM draws the corner on the marked tile and the Panel adds **Needs attention** to that tile's accessible description. |
| Clear | WM → Panel | Any path that gives the window keyboard focus clears the flag: a card or grid click, Alt+Tab commit, a toast or Slash connect, a pin tile, or focus restored on Node entry. Unmap or close removes it. The mark fades with the focus-marker crossfade (150 ms), immediately with motion off. |

Alt+Tab uses the lane as its carousel, so marks stay on their cards there.
The projected copy above the rail shows only the thumbnail. Home shows no
per-window mark; its Node badges and tray attention are unchanged.

### F-ATTN-1

In Node Ops with three windows, focus the editor. Run a terminal command
that rings the bell through `xdg_activation_v1` in the second window. Its
card pulses once and then shows a still amber corner. The editor keeps
keyboard focus and the lane does not scroll. Hover the marked card: the
card and its corner stay still. Swap the order with **Meta + Shift + Left**:
the mark rides the card. Repeat with Motion Off: no pulse, mark only.

### F-ATTN-2

Open enough windows that two have no visible card. Ring the bell in one
hidden window: `+N` pulses once and shows the amber corner, and its
accessible description reports **1 needs attention**. Scroll the lane until
the window's card is visible: the card shows the mark and `+N` drops it,
with no new pulse. Scroll back and open `+N`: the grid tile shows the
corner and announces **Needs attention**.

### F-ATTN-3

Mark a window, then click its card: the mark fades and does not return.
Mark another and commit Alt+Tab to it: cleared. Mark a third, move it to
Research with **Meta + Shift + 3**, then enter Research: the mark shows
steady with no pulse until the window is focused. Close a marked window:
the mark and the `+N` count update. Restart the Panel while a window is
marked: the mark is still drawn and `+N` recovers its count.

### F-ATTN-4

Send a notification from a single-window app in Ops while another window
has focus: its card is marked. Send one from an app with two windows in Ops,
a Mothership System notice and an unresolvable sender: none marks a card.
Send a notification from the focused window: nothing is marked. With Motion
Off, check that each new mark appears without a pulse.

## Contract changes

Private shell protocol version 37:

- Event `window_attention` (window ID high/low, marked). Replayed oldest
  first on `watch`, like `pin_map_window`.
- Event `window_overflow_attention` (count, pulse): hidden marked windows,
  computed with the existing `window_overflow`. Pulse is set only when a
  hidden window just started attention.
- Request `mark_window_attention` (window ID high/low) from the
  authenticated Panel for notification-sourced marks.
- Request `set_attention_quiet` (quiet): the Panel sets it while the
  current Node runs silent, so new marks arrive without a pulse.

## Open decisions

- Whether an activation request backed by recent input from the focused
  window should move focus (sway-like) instead of only marking. This draft
  never moves focus.
- Whether a Node running [silent](run-silent.md) keeps notification marks.
  The implementation follows this draft: it keeps the steady mark and drops
  the pulse.
- Whether System Tray **NeedsAttention** should mark a card when its
  process owns exactly one window in the Node.
- The lane cards have no per-card accessible objects (the lane is one
  `GtkDrawingArea`). Decide whether to announce a new mark or add an
  accessible list of cards.
