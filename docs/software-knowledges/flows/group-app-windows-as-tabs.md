# Group an app's windows as tabs

**Status:** Design approved by the owner on 2026-12-26: plate style **C** in the
[tab concept](../system/window-frame-tabs-preview.html), with one setting for
every app instead of a choice per app. Implemented the same day on private
shell protocol v54. Native acceptance (F-TABS-1 to F-TABS-6) is pending.
Surface: the [window frame](../system/window-frame.md#tabs) in Flow and Stage,
in a named Node or Default Node.
Goal: [Manage windows across Nodes](../goals/manage-windows.md).

Trigger and preconditions: **Group windows by app** is on in Node Panel
Settings. It is off until the user turns it on.
Participants and outcome: the Panel owns the setting. The WM decides which
windows share a frame and draws the tabs. Several windows of one app take one
place in the Node.
Local transaction or state change: tab membership is WM window state. It is not
saved, and desktopd still owns the Node membership of each window.
Failure and recovery: without a Panel the WM keeps the last setting it
received, and starts with separate windows.

## Which windows share a frame

- Windows with the same app ID in the same Node share one frame, up to the
  Node's eight windows. Apps without an app ID are never grouped.
- Dialogs, picture-in-picture and windows matched by a
  [float rule](float-windows-by-rule.md) never become tabs.
- Windows already placed side by side stay side by side. A frame inside a
  side-by-side group can hold tabs.
- A window that the user separated stays separate until the user joins it
  again, moves it to another Node, or it is the app's only window there.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Join | WM | A new window opens as a tab in the most recently used frame of its app, and takes focus. The frame keeps its place and size. |
| Switch | WM | Click a tab, or press **Meta + `** for the next and **Meta + Shift + `** for the previous one. **Alt + Tab** also lists every tab. The frame stays where it is; only the open window is resized and drawn. |
| Separate | WM | Drag a tab off the lower edge, or press **Meta + T**. The window gets its own frame after the old one and takes focus. |
| Rejoin | WM | Drop a tab on the lower edge of a frame of the same app. In Flow, a separated window can also be dragged by its own lower edge. **Meta + T** on a separate window joins it to the most recently used frame of its app. |
| Act | WM | Float, Minimize, Maximize, resize and side-by-side placement apply to the frame. Close, Pin and Move to Node apply to the open window. |
| Close | WM | The ✕ on a plate closes that window only, also a hidden one. When the open tab closes, the most recently used tab opens in the same frame. |
| Attention | WM | A hidden tab that [asks for attention](mark-window-attention.md), or whose window has a [status note](show-window-status.md), shows the slanted lamp on its plate. The tray card shows the attention corner. |
| Tray | WM | The frame has one card with the open window's preview, and a small count of its windows. |
| Setting | Panel → WM | **Save** applies the setting at once. On gathers the open windows of each app; off gives each window its own frame again. |

## Scenarios

### F-TABS-1

With the setting on, open two windows of one app in Ops, then another app. The
Node has two frames and two tray cards; the first card shows **2**. The second
window opened as a tab with focus, and the frame did not move or change size.

### F-TABS-2

Click the first tab, then press **Meta + `** twice. The open window, the filled
plate and keyboard input change together, in one step: no dimmed or half-drawn
window appears in between. Hold **Alt** and press **Tab**: both
tabs and the other app are offered.

### F-TABS-3

Drag a tab above the lower edge and release. It becomes its own frame beside
the old one. Open another window of the app: it joins the old frame. Drop the
separate window's tab, or press **Meta + T**: it is a tab again.

### F-TABS-4

Press ✕ on a hidden tab: only that window closes. Close the open tab: the other tab opens in the same place. Float, minimize and
restore, then maximize the frame: the tabs stay together, and switching keeps
the state. Repeat in Stage and in a side-by-side group.

### F-TABS-5

Turn the setting off: every window has its own frame. Turn it on: they gather
again. Windows that were side by side do not move.

### F-TABS-6

Ask for attention from a hidden tab. Its plate and the tray card show the mark.
Open the tab: both clear.

## Limits

- A hidden tab that plays media shows no deck until it is open. The Panel's
  player still controls it.
- Holding **Meta** lists the tab keys on the focused frame. Without tabs, **Meta + `**
  and **Meta + T** reach the app as before.
- Load scales and recording marks belong to a process, so tabs of one process
  show the same ones. Tabs of different processes also get a
  [switch to their total](show-window-status.md).
