# Create a Node, move a window and Connect

Supports [Organize open windows from Slash](../goals/manage-windows.md#organize-open-windows-from-slash).
The Panel reads live state from desktopd. WM owns visible windows and
keyboard input; the shell itself is not assignable to a Node. Slash is the
entry point. The earlier Command Center form is retired and is no longer a
command.

| Step | Part | Action |
| --- | --- | --- |
| Read | Panel | Subscribe to the private snapshot and updates. The current view is confirmed only by desktopd state. |
| Create | Panel → desktopd | Create an empty Node. Slash `nodes new <name>` leaves the current selection unchanged. |
| Attach or move | Panel → desktopd → WM | Submit one live session and Window ID and a target Node. Reconcile the current view if affected, without selecting the destination. Confirm after the WM applies the change. |
| Connect or Home | Panel → desktopd → WM | Explicitly select the named Node or Home. Slash `nodes connect` takes a Node name or its shortcut number in every view, and `nodes <name-or-number>` is the same command. A name wins over a number, and number 1 is Home. Return input to the eligible destination window or clear focus. |

### F-COMMAND-1

With two live same-app windows in Home, create Dev and Review while Home
remains selected. Select each distinct Window ID and attach both to Dev.
A stale ID is rejected, not replaced by another window.

### F-COMMAND-2

With A and B in Dev and B focused, move B to Review without connecting. Dev stays
selected; B loses visibility and input; the next key goes to A. Moving
the last eligible focused window clears input. Do not report success if
the WM projection is not acknowledged.

### F-COMMAND-3

Connect to Review and confirm it contains the same B and its in-window state.
Use Home separately to return. No command restarts a window. When the UI
is dismissed it does not retain keyboard focus.

## Delete a Node

See the
[Domain deletion rules](../artifacts/domain.md#delete-a-named-node).
At Home, use `/ nodes delete` or `/ nodes force-delete`. [Turn back](show-center-map.md#f-map-7)
uses the same normal Delete command. The service guard takes manager
ownership from live [agents](work-with-agents.md) attached to the Node.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Confirm | Shell | Show the exact Node name. For Force Delete, state that its windows move to Default Node and stay open. Cancel changes nothing. |
| Check | desktopd | Recheck the current view, live membership and agent management at execution. If a manager blocks deletion, identify the manager so the user can detach it or end its session. Force does not bypass this check. |
| Move | desktopd → WM | For Force only, clear membership for all live members into Inbox. Wait for WM acknowledgement if the move affects its projection. Do not delete the Node if the move fails or its outcome is unknown. |
| Delete | desktopd | Persist the removal before reporting success and publish the updated Node catalog. On failure, do not report successful deletion. |
| Notify | Shell | After a successful Delete, Force Delete or Turn back, log one Home · System notification naming the deleted Node. Show the toast only when the current notification setting permits it. |

### F-COMMAND-4

Release an empty user-created Node with no attached manager, then confirm
Delete. The Node disappears and stays absent after restart. Other Node
shortcuts do not change and existing notifications remain in the log.
The reserved Mothership and Default Node cannot be deleted.

### F-COMMAND-5

With a mapped and an unmapped window in a released Node, normal Delete
is rejected. Force Delete preserves both window IDs and moves them to
Inbox; mapped windows appear in Default Node subject to its normal
projection limit. If the move fails or is unconfirmed, the Node remains.

### F-COMMAND-6

With an agent still managing a Node, both Delete and Force Delete are
rejected, even if it is empty. The agent is named and neither it nor the
windows are stopped or moved. After the user explicitly detaches or ends
the manager, check the remaining deletion conditions again.

## Slash in a Node

Press **Meta + /** in any Node, including Default Node. The palette uses
the same entry and completion as Home. It offers app launch, window search, view changes, and commands for the
current Node. Node management, Display, and global Shortcuts stay on Home.
Use `nodes <name-or-number>` to switch directly to another Node, or `home`
to return to Home. `nodes launch` and `nodes silent` act on the Node you are
in unless you name another. Slash filters discovery, Tab completion and help using
the same scope check that execution uses. A Home-only command is found by
typing and returns Home before it runs; a machine-wide board never opens in
a Node.

Launch an app in the current Node without changing Nodes. Press Esc or
click outside the palette to close it and return keyboard focus to the
active window. Switching views closes the palette instead of changing the
scope of a command being typed. A plain slash in an app remains app input.

## Rename a Node

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Complete | Panel | On Home, open Slash and enter `nodes rename <old-name> <new-name>`. Click, Tab, or Enter on an old-name suggestion fills the source name. Enter on the full command submits it. |
| Commit | desktopd | Check acknowledged Home and apply the [rename rules](../artifacts/domain.md#rename-a-named-node). Commit the durable rename before publishing one update for the Node and its memberships. Home stays selected. |
| Reflect | Panel | Close the command on success and show the renamed Node from the subscription. Keep the command visible and editable on failure. If apps are still launching into the source Node, ask the user to retry when they settle. |

### F-COMMAND-7

On Home, rename a Node with mapped and unmapped windows, a shortcut and a
saved loadout. The fleet shows the new name, and the same shortcut opens the
same windows in their saved session layout. Restart desktopd with the same
state directory. The new name and loadout persist. Try an existing destination
name and verify that both Nodes keep their original names and windows.


### F-COMMAND-8

Open Slash on Home and type `help`. Inspect a command's usage, description
and scope. Connect to a Node and check that Home-only commands leave the
empty prompt and Node commands become available. Type a Home-only command
in that Node: its row reads **Returns Home**, and Enter returns Home and
runs it there. A command that needs confirmation still asks before the view
changes. Use Tab or click to complete a row.
Use Enter separately to submit. Explicit confirmation is required for
Node deletion and clearing a log from Slash.

### F-COMMAND-9

Open two windows with the same title. Choose one in `windows move <node>`
and verify its Window ID is the one moved. Close the chosen client before
submitting a stale selection and verify no other window is affected.
In a Node, use `windows close` with no ID to request a normal app close
for the current focus, and use `windows restore` with a chosen window to
restore a minimized member. Repeat window navigation from the existing
keyboard shortcut and preview tray. Check that the active application
receives the next key when the palette dismisses.
