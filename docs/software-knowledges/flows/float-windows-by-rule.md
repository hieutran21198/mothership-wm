# Float windows by rule

Supports [Float chosen windows automatically](../goals/manage-windows.md#float-chosen-windows-automatically).
**Approved** 2026-12-09 by the owner and implemented 2026-12-09; the
scenarios below have not yet run in a native session. Design: [Window
Rules preview](../system/window-rules-preview.html).

Trigger and preconditions: the user opens **Window Rules** from Home Panel
Settings or Node Panel Settings. **Pick window** needs visible app windows,
so it is available only in a Node; on Home the button says to open a Node.
Participants and outcome: the Panel owns the pane, the draft and the saved
rules. The WM owns the picker, the match at map time and Float placement.
desktopd is not involved. A matching window opens floating in Flow.
Local transaction or state change: Save writes `window_rules.float` in the
user configuration, then sends the whole table to the WM. The WM replaces
its table at once; there is no partial apply.
Failure and recovery: if the write fails, the Panel keeps the draft open,
reports the error and sends nothing. If the WM does not support rules, the
pane reports that and Save stays unavailable. Windows that map before the
Panel sends the table after startup open with normal placement.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Open | Panel | Window Rules lists saved rules: app ID, title condition and text. Add, Edit and Remove change only the draft. At most 32 rules. |
| Pick | Panel → WM | **Pick window** hides the pane and asks the WM to pick. The WM shows a crosshair over app windows and outlines the window under the pointer. Shell overlays, the rail and Home do not respond. |
| Choose | WM → Panel | A click on an app window returns its session window ID, app ID and title over the private Panel–WM protocol, and consumes the click. Escape, any other button, a click outside an app window, leaving the Node or a screenshot cancels. The pane reopens either way. Tab and Shift+Tab cycle visible app windows; Enter or Space picks the outlined one. |
| Draft | Panel | A pick fills a new draft row: the app ID, **Is** and the full title. A window with no title starts as **Any**; a window with no app ID cannot be picked. The user can change the condition to Any, Contains or Starts with and shorten the text. Empty app ID or empty text with a non-Any condition blocks Save. |
| Save | Panel → WM | Panel writes the table, then sends it. Comparison is exact for the app ID and case-sensitive for the title. |
| Float picked | WM | If the draft came from a pick and that window is still mapped, unfloated and in a Flow Node, the WM floats it as the Float button would. |
| Match | WM | When a toplevel maps, the WM checks its app ID and title against the table in order. On the first match it marks the window floated before placing it. Group members, dialogs and PiP players are never matched. |
| Place | WM | In Flow the window opens as a Float at its requested size, centered in the work area and clamped to it. In Stage the mark has no effect until the Node returns to Flow. Later title changes do not re-run the match. |

### F-RULE-1

In a Flow Node with Brave, start a Meet call and open its popup. Open Node
Panel Settings, then Window Rules, and choose **Pick window**. Hover two
windows and see the outline follow the pointer. Click the Meet popup. The
pane returns with `brave-browser`, **Is** and the popup title. Change it to
**Starts with** and `Meet –`, then Save. The popup floats at once. Close
it and reopen it from Meet: it opens floating. Open a normal Brave window:
it tiles. Repeat Pick and press Escape: no draft row appears.

### F-RULE-2

From Home Panel Settings, add a rule by hand for a disposable app ID with
**Any** title. Save, restart the session, and confirm the rule is listed
and new windows of that app open floating. Edit it, then Cancel: the saved
rule is unchanged. Remove it and Save: new windows tile. Trace desktopd's
socket traffic, Panel logs and the Mission Log: no rule title text appears.

### F-RULE-3

Open a window that matches a rule. Use Return: it joins the strip in order.
Float, Maximize and Close it as any Float. Rename a tiled Brave tab so its
title would match a rule: the window stays tiled. Switch the Node to Stage
and open a matching window: it is staged; switching back to Flow shows it
floating.

## Open checks

- Unproven: Brave's Meet popup may set its app ID or title only after its
  first map, which would miss the match. Log the values at map and at the
  first title change before relying on title rules for this popup.
- Unproven: whether Brave sets an xdg parent for the popup. If it does, the
  WM treats it as a dialog and no rule is needed.
