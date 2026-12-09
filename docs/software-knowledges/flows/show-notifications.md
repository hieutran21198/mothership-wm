# Read notifications by Node and application

## Ingress

The Panel service receives Mothership notices and direct desktop
notifications from owned apps on one private D-Bus for the nested session.
It never replaces the host's notification service or monitors the host bus.
If the private service cannot start, owned launches retain their unavailable
bus and internal Mothership notices still work. Portal forwarding and app
notification actions are not supported in this slice.

An [agent](work-with-agents.md#what-the-person-sees) is a third sender.
Its notices are filed under the Node it works in, or Home when it has
none, with the agent's name as the app. A request from an agent shows its
toast in any view unless toasts are off or the current Node runs silent
(open decision in that Flow).

Mothership notices have an explicit source. For app notices, resolve the
credential PID against the current WM session's mapped window list. Several
windows of one PID must agree on the Node. A mapped window with no named
Node belongs to Default Node. Missing or conflicting matches use **From the
Void**.
Do not use focus or the displayed app name as evidence. Store the source
when the notification first arrives; moving a window does not relabel old
entries. Replacements for the same live sender/ID update the existing entry.
If exactly one mapped window matches the sender, retain its session and
window ID in memory for toast activation. A replacement keeps that target.

## Reading

- **Show toasts** in [Home Settings](../system/home-panel.md) is
  **Current Node** by default. **All Nodes** also shows notices from other
  Nodes, Home and From the Void. **Off** never shows a toast. Save stores
  `home_panel.show_toasts` as `current_node`, `all_nodes` or `off`.
- Center the toast over the Home or Node dock bell, clamped to the viewport,
  with a 16 logical px gap above the dock. If a Panel dialog would leave
  less than 8 logical px of clearance at this spot, center the toast above
  the dialog with that gap. When there is too little space above, use the
  nearest side that fits with the same gap. If neither side fits, hide the
  toast until space is available or it expires. Recompute the position
  when the dialog resizes or the dock moves the bell. Keep the same
  expiry when a dialog opens, resizes, or closes.
  The toast uses local wallpaper blur and thin analog corner marks. A
  darker 28 logical px header band across the top shows the bell glyph,
  **NODE · APP** or **HOME · SYSTEM** in capitals with the source in the
  accent color, the arrival time and the dismiss control. One seam under
  the band stops 12 px short of each side. The title and up to two lines
  of body text sit below the band ([reviewed concept](../system/notification-toast-preview.html)).
  It does not acquire keyboard focus when it appears. Its dismiss control joins the
  input region while visible. The body joins it for toasts backed by a
  log record. The Silent running digest has only the dismiss action.
  Its footprint is 336 × 104 logical px, reduced in width only to fit
  the viewport. The source and title each use one line; the body uses
  at most two. End-ellipsize long text. Open the log to read the full
  stored description.
- Approval notices keep that width and add a command strip and an action
  row; the toast grows in height to fit them, and the actions keep 16
  logical px from the right and bottom edges, clear of the corner marks. The toast offers **Approve** and **Reject** without taking keyboard
  focus. Use the Notices board for keyboard decisions or to read a
  request that exceeds the toast's space. Dismissing the toast leaves the
  request open. The dock bell goes to the newest pending approval across
  Nodes, and clearing history keeps open approvals available.
- Click the toast body to dismiss it and use [Connect to a window](search-windows.md#connect-to-a-window).
  The Panel sends the original window reference. The WM focuses it in
  its current Node and restores it if minimized. When there is no exact
  target or the request fails, the Panel opens the Notices board in the
  current view, scoped to the notification's recorded source, and opens
  that record for reading. If the record was cleared, the toast simply dismisses. Use
  **×** to dismiss the toast alone. Neither click marks the entry read.
- Toggle the analog Notices board from the rightmost physical dock bell
  or **N** on focused Home. **N**, its opener, or **Esc** closes it, as does **Meta + N** in any view;
  show these three keycaps in that order in the log footer without captions.
  Clicking outside the log dismisses it without activating a control
  behind it. The separate toast dismiss button keeps its own action.
  Align the panel's horizontal center to the bell where the viewport allows,
  clamping to keep it readable. Leave a 16 logical px gap above the dock.
  Use the [Systems board's sideways clip](control-devices.md) to unfold
  from the dock bell and fold back to it. Release input as soon as closing
  starts. Reverse from the current clip when toggled mid-animation. Open and
  close immediately when animations are off, and skip the fold when another
  shell view or Node change takes over.
  **All Nodes** groups records by their recorded Node and then by their app
  name. Order the Node and app groups by their newest record, and list each
  app's records newest first. **System** appears alongside apps in the same
  Node. Use the ship name for each heading and label Home's group **Mothership**.
  Use the [Systems board's ship mark and 45° bend](control-devices.md) to
  connect each ship to its app groups. Light the branch to the selected
  record's app and keep the other branches subdued. **From the Void** has
  no ship mark or connecting line. Keep the unread count at Node level.
  Filter by Node, Default Node, Home or From the Void on Home. Inside a Node, the bell or
  **Meta + N** opens the same log locked to that Node without a filter
  dropdown, including in Default Node. **Meta + N** takes precedence over
  a custom shortcut on the same chord inside a Node. **Mark all read**
  clears unread indicators only in the displayed scope without deleting
  rows. Closing the toast or log is not a read.
  When both are open, each close button dismisses only its own surface.
  **Clear** immediately removes notifications in the displayed scope, with
  no confirmation. With **All Nodes** selected, it removes the entire history.
  Keep other groups and their read state intact. Disable Clear for an empty view.
  Show **No notifications yet.** for an empty log, or **No notifications
  for this Node.** when the selected group is empty.
- Give the log up to 728 × 536 logical px and keep the dock and top tray
  clear.
  At 560 logical px or wider, put the record list on the left and the
  reader on the right. Each scrolls independently. A list row shows the
  unread mark, title, timestamp and up to one line of its description.
  Selecting a row updates the reader. The reader shows the source, app,
  timestamp and full stored description with its line breaks. At narrower
  widths, selecting a row opens the reader in place of the list. **Back to
  list** returns to the selected record. Reading leaves the unread state
  intact. Use **Mark read** or **Delete** in the reader to act on that record.
- Open with focus on the first visible record. **W** or **A** moves to the
  previous record and **S** or **D** to the next, in visible order, without
  wrapping at the ends. Scroll to keep the focused record in view. Use a
  narrow dark scrollbar track and a restrained cyan thumb with brighter
  hover and drag states. Show it only when the list overflows. Wheel and
  touchpad scrolling stay available.
- **Space** opens the focused record for reading. **Enter** marks the focused
  record read. **Backspace** deletes it and moves focus to the next visible
  record or, at the end, the previous one. **Shift + Enter** marks all
  records in the displayed scope read. **Shift + Backspace** directly deletes
  all records in that scope. Home with **All Nodes** selected includes every group.
  Handle these keys only while the log owns keyboard focus. Each action
  runs once per press. Keep the close keycaps visible and put the other
  shortcuts under **Keyboard shortcuts** in the footer. On deletion failure,
  report the error and keep the records. Hover and selection use the shared
  [analog item highlight](../system/shell-design.md#analog-item-highlights).
- Keep the latest 200 entries or the file-size bound, whichever is smaller,
  in the user's private local state file. No notification text is sent to
  desktopd. If the state file cannot be written, the current in-memory log
  remains usable and the shell logs the write error.

### Grouping checks

- With two apps in one Node and one of those apps in a second Node, open the
  log from Home. Each app is listed under its recorded ship, with its records
  together and newest first. Move selection between apps and verify the lit
  branch follows it.
- Filter to one Node, navigate between its app groups, then mark all read or
  clear. Verify that the other Node's records and unread count are intact.
  At narrow widths, open a record and return to its position in the list.

### Toast activation checks

- From Home with **All Nodes** enabled, click a toast from a single-window
  app in another Node. Move that window to a different Node or minimize it
  after the toast appears. Clicking the toast opens the window in its
  current Node and it receives the next keystroke.
- Repeat with two windows from the same process in one Node, with a system
  notification, and after closing a uniquely matched window. Each click
  opens and focuses the exact log row while the current view stays selected.
- Click **×** while the log or another dialog is open. Only the toast
  closes and the entry stays unread. Press the body of one toast and
  release after a different toast arrives. The replacement does not open.

## Home fleet feedback

On entering Home, after any opening radar, one short solid-cyan pulse
per newly notifying visible Node travels toward Mothership (owner-approved
2026-11-30; it was lavender). The head is
brighter than its fading, gently bent tail. A tiny ring at Mothership fades
on arrival; the count in the Node's unread compartment then rolls up and
flashes once, and the compartment remains until read (see the
[HUD language](../system/center-map-ui.md#hud-language)). Send only one packet at a
time. Keep the ship positions and route color fixed. Deliver each new arrival once. With motion off, show only the badge.
