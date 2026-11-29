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
On Home, **/** opens a focused Node search; Enter uses an exact or
unique-prefix match, and Escape closes it without leaving Home.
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

### Create a Node from Slash

At Home, enter `nodes new <name>` in Slash and press Enter. The new Node
appears in the fleet while Home stays selected.

Use `nodes <number>` to switch from Home or from another Node. The number
matches the displayed Node shortcut.

### Delete a Node from Slash

At Home, enter `/ nodes delete <name>` to remove an empty Node or
`/ nodes force-delete <name>` to return its windows to the Home map.
Enter on the named result displays a confirmation; press Enter again to
confirm or Esc to cancel. Tab only completes. Both actions require that
the Node is no longer active. See the [deletion rules](../../docs/software-knowledges/artifacts/domain.md#delete-a-named-node).

Slash opens a new Brave window in the Node that was selected at launch.
Brave reuses its private nested profile, so existing Brave windows stay in
their own Nodes. A Brave window launched from Home appears as an unassigned marker.
