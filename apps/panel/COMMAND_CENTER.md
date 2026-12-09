# Local Shell guide

See the [goal](../../docs/software-knowledges/goals/manage-windows.md#organize-open-windows-from-slash),
the [interaction model](../../docs/software-knowledges/system/interaction-model.md)
and [one-command launch](../../README.md#run-inside-cosmic).

```sh
devenv shell --profile panel-native -- task panel:build
```

Use the WM and desktopd [local run instructions](../../services/desktopd/README.md).
When the managed WM reports its child socket, use the same runtime directory
and run `bin/mothership-command-center --nested YOUR_CHILD_SOCKET`. Do not
replace your parent `WAYLAND_DISPLAY` in that terminal. The shell is a
singleton inside Mothership, not an app in Home. Closing the managed WM also
closes its nested shell.

On Home, **/** opens Slash. In a Node, use **Meta + /**. Escape closes
Slash and returns keyboard focus to the current view.
On Home, drag an [unassigned window marker](../../docs/software-knowledges/flows/use-home-inbox.md)
onto a named ship to assign it. Connect to that Node to open it. Tap
**Meta** without another key to return to Home.

Press **,** on Home for Home Panel Settings. Defaults stay in the app, and
**R** reloads the configuration on Home only. Choose **Fleet Settings**
there to adjust the Home frame. User preferences live in
[`~/config/.mothership/config.json`](CENTER_MAP.md#user-configuration).

Slash is the entry point for organizing work. The earlier Command Center
form is no longer a command. In a Node, drag a Float window's top bar to
move it or its bottom-right grip to resize it. See
[Reorder windows in Flow](../../docs/software-knowledges/flows/view-node-layouts.md#f-view-6)
for the keyboard shortcuts that move a focused window in its current Node.

`screenshot` opens the [snipping overlay](../../docs/software-knowledges/flows/capture-screenshot.md)
in any view.

`terminal` starts an installed Ghostty with single-instance mode off.
`files` starts installed COSMIC Files without daemonizing.
Neither is installed by this project. A window launched on Home appears
as an unassigned marker until you dock it. These commands do not run
arbitrary shell text. The apps remain ordinary Linux apps with access to
your normal files, not sandboxes.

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
| `nodes Review`, `nodes 2` | Connect to a Node by name or by its shortcut number, from any view. `nodes connect` is the same command. Number 1 is Home. |
| `nodes rename Dev Backend` | Rename a Node on Home. Tab completes the old name. |
| `nodes delete Review` | Confirm deletion of an empty inactive Node. Use `nodes force-delete Review` to keep its windows open on Home. |
| `nodes sleep Research` | Put a Node into [Cryosleep](../../docs/software-knowledges/flows/run-node-reactor-and-cryosleep.md#cryosleep): its apps freeze until you connect to it. `nodes wake Research` wakes it without connecting. |
| `nodes launch`, `nodes launch Research` | Start the missing apps of a Node's loadout: the Node you are in, or the one you name. |
| `nodes silent notices`, `nodes silent toggle Research` | Set Silent running for the Node you are in, or for the one you name. |
| `windows browser` | Find a window by title or app, then focus the selected result. |
| `windows move Review` | Choose a window to move to Review. The current view stays selected. |
| `windows close` | Ask the focused app in the current Node to close. Add a window search or ID to choose a different member of that Node. |
| `windows next` | Focus the next window in the current Node. |
| `layout stage` | Switch the current Node to Stage. Use `layout restore-flow` to restore its previous Flow layout. |
| `screenshot window` | Open snipping in Window mode. Click the target and use the existing copy or save controls. |
| `notices`, `comms`, `theme`, `wallpaper` | Open the Notices board, Comms, or (on Home) the theme switcher or wallpaper picker (`B` on Home). `wallpaper next`, `previous`, `pause` and `resume` steer an active folder slideshow in any view. |
| `agents approve codex-1` | Approve the request a connected [agent](../../docs/software-knowledges/flows/work-with-agents.md) is waiting on. `agents deny` refuses it and `agents answer codex-1 <text>` answers a question. Tab completes the agent. |
| `agents tell codex-1 <text>` | Send a goal or guidance. `agents stop` asks it to stop, and `agents codex-1` goes to its window. |

The app catalog uses the active Node at launch. A window launched from
Home appears as an unassigned marker. Brave opens a new window in the
private nested profile while its existing windows keep their assignments.

See the [Slash flow](../../docs/software-knowledges/flows/use-command-center.md)
and the [rename and deletion rules](../../docs/software-knowledges/artifacts/domain.md#rename-a-named-node).
