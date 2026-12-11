# Open native apps inside the nested session

Supports [Open a terminal or file manager from Command Center](../goals/use-apps-and-input.md#open-a-terminal-or-file-manager-from-command-center).

### F-APPS-1

The user clicks one of two fixed Shell actions. The Shell starts the
installed application as a distinct process on the exact child Wayland
socket, without an inherited connection, host activation, or X11 fallback.
The WM and desktopd observe its real Window lifecycle through the existing
path. Process start alone does not confirm that the app mapped.

### F-APPS-2

With Dev selected, open Terminal, then start a graphical app from that
terminal. Both windows join Dev and the view stays in Dev. Repeat by
opening a second independent window from an app. A child process that maps
after switching to another Node still joins Dev when its live parent window
identifies Dev. A parented dialog follows its existing dialog placement.

Launch from Home and verify the new window appears as an Inbox marker.
If Dev already has eight members, a new window stays available in Inbox
and Dev stays selected. See the [launch placement rules](../system/app-launch.md).

### F-APPS-3

Without the supported executable or a live child socket, the Shell reports
which app cannot open and does not fall back to the host. On session exit
the Shell stops and reaps its own processes without terminating an
already-running external instance.

### F-APPS-4

Launch a terminal from Mothership in Node 2. From that terminal run a
command that uses `BROWSER`, such as `aws sso login`. The shell resolves
the terminal's live Node when it receives the request and passes the
HTTP(S) URL to Brave in a new window. The WM identifies that window by
its request's Wayland activation token. The shell assigns the window
through desktopd.

Repeat with Brave already playing audio in Node 3. The new window joins
Node 2, and the existing tab, window and playback stay in Node 3. If the
user selects another Node before the browser window appears, the launch
still targets Node 2 and leaves the newly selected view active. A full
Node uses the existing Inbox fallback.

### F-APPS-5

From a terminal opened inside Mothership, run a standard Secret Service
client such as `pass-cli info`. The app reaches the user's existing desktop
keyring using the inherited environment. A locked collection uses the
provider's unlock prompt. A missing provider returns an app error and the
session stays usable. See the [Secret Service integration](../../architecture/secret-service.md).
