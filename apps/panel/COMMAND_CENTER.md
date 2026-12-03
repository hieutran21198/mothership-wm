# Native Command Center

See the [goal](../../docs/software-knowledges/goals/use-command-center.md) and
[one-command launch](../../README.md#run-inside-cosmic).

```sh
devenv shell --profile panel-native -- task panel:build
```

Use the WM and desktopd [local run instructions](../../services/desktopd/README.md).
When the managed WM reports its child socket, use the same runtime directory
and run `bin/mothership-command-center --nested YOUR_CHILD_SOCKET`. Do not
replace your parent `WAYLAND_DISPLAY` in that terminal. The Center is a
singleton inside Mothership, not an app in Home. The old Command Center icon is not shown on the [Home Panel](../../docs/software-knowledges/system/home-panel.md). Press Escape to close it.
On Home, **/** opens Slash. In a Node, use **Win + /**. Escape closes
Slash and returns keyboard focus to the current view.
On Home, drag an [unassigned window marker](../../docs/software-knowledges/flows/use-home-inbox.md)
onto a named ship to assign it. Connect to that Node to open it. Tap
**Meta** without another key to return to Home.

Press **,** on Home to preview and save its width.
The optional override is `"home_panel": {"width": 960}` inside
`~/config/.mothership/config.json`. Defaults stay in the app, and **R**
reloads the configuration on Home only. Choose **Fleet Settings** there to adjust the Home frame.

Create a named Node, select a live Window ID and a destination, then
**Attach / Move**. Use **Connect** to enter the workspace. Escape releases input to the current
view. **Disconnect** returns to Home, where a click on any ship opens Detail. In a Node,
choose **Stack**, **Float** or **Flow**. Use **Next window** in Stack; drag
a Float window's top bar to move it or its bottom-right grip to resize it.
See [Reorder windows in Flow](../../docs/software-knowledges/flows/view-node-layouts.md#f-view-6)
for the keyboard shortcuts that move a focused window in its current Node.
Closing the
managed WM also closes its nested Command Center.

Use **Screenshot** to open the [snipping overlay](../../docs/software-knowledges/flows/capture-screenshot.md).
In a Node, **Win + /** opens Slash. Enter `screenshot` there.

**Terminal** starts an installed Ghostty with single-instance mode off.
**File Manager** starts installed COSMIC Files without daemonizing.
Neither is installed by this project. A window launched on Home appears
as an unassigned marker until you dock it. These actions do not run arbitrary commands. The apps remain ordinary
Linux apps with access to your normal files, not sandboxes.

To add another disposable native application for a test, use the
`MOTHERSHIP_WAYLAND` absolute socket path printed by the launcher:

```sh
env -u WAYLAND_SOCKET -u DISPLAY WAYLAND_DISPLAY=YOUR_PRINTED_PATH YOUR_TEST_APP
```

Do not export the child's socket to the host session. The launch command
does not open apps automatically.

### Use Slash

Enter `help` to browse commands available in the current view. Type
`help windows` to filter the list. Use **Up** and **Down** to select a
row, **Tab** or click to complete it, and **Enter** to submit. Backspace
in an empty entry removes the last completed term.

| Example | Action |
| --- | --- |
| `nodes new Review` | Create a Node and stay on Home. |
| `nodes rename Dev Backend` | Rename a Node on Home. Tab completes the old name. |
| `nodes delete Review` | Confirm deletion of an empty inactive Node. Use `nodes force-delete Review` to keep its windows open on Home. |
| `nodes sleep Research` | Put a Node into [Cryosleep](../../docs/software-knowledges/flows/run-node-reactor-and-cryosleep.md#cryosleep): its apps freeze until you enter it. `nodes wake Research` wakes it without entering. |
| `nodes 2` | Connect to the Node assigned shortcut 2. |
| `windows browser` | Find a window by title or app, then focus the selected result. |
| `windows move Review` | Choose a window to move to Review. The current view stays selected. |
| `windows close` | Ask the focused app in the current Node to close. Add a window search or ID to choose a different member of that Node. |
| `node layout stage` | Switch the current Node to Stage. Use `node layout restore-flow` to restore its previous Flow layout. |
| `screenshot window` | Open snipping in Window mode. Click the target and use the existing copy or save controls. |
| `agents approve codex-1` | Approve the request a connected [agent](../../docs/software-knowledges/flows/work-with-agents.md) is waiting on. `agents deny` refuses it and `agents answer codex-1 <text>` answers a question. Tab completes the agent. |
| `agents tell codex-1 <text>` | Send a goal or guidance. `agents interrupt` asks it to stop, and `agents codex-1` goes to its window. |

The app catalog uses the active Node at launch. A window launched from
Home appears as an unassigned marker. Brave opens a new window in the
private nested profile while its existing windows keep their assignments.

See the [Command Center flow](../../docs/software-knowledges/flows/use-command-center.md)
and the [rename and deletion rules](../../docs/software-knowledges/artifacts/domain.md#rename-a-named-node).
