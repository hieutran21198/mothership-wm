# Show what a window needs on its frame

**Status:** design chosen by the owner 2026-12-26 from the [five compared
styles](../system/window-frame-status-preview.html): style C, engraved scales
and lamps, shown only when it matters, with icons for the microphone and
camera. The owner then asked for the CPU and RAM scales at all times where the
frame has room. Implemented the same day in the Panel (`apps/panel/window_status.go`)
and the WM (`apps/wm/window-status.h`); awaiting native acceptance.
Supports [Use apps, input and appearance](../goals/use-apps-and-input.md).
[Window frame](../system/window-frame.md#status) owns the look.

Trigger and preconditions: a window has a [Mothership frame](../system/window-frame.md)
in Flow or Stage and its app works hard, records, stops answering, or hosts an
agent that waits for the person.
Participants and outcome: the Panel reads load, captures and agents and sends
one status per window; the WM checks whether the focused app answers and draws
the frame. The user sees which window needs them and why.
Local state: Panel and WM memory only. Nothing is saved and nothing crosses
service IPC.
Failure and recovery: a source that cannot be read shows nothing. A Panel that
leaves takes its statuses with it, and its replacement sends them again.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Title | WM | The window title follows the app name. Drop a trailing " - App name" and a terminal program's animated spinner. A title that repeats the name is not shown. |
| Load | Panel sampler | On the existing one-second tick, and only while a Node is shown, read `/proc` for the process tree of each window. While the whole host is below 15% CPU no app can reach the mark, so read once every 5 s. |
| Quiet scales | Panel | Below the mark, both scales follow the app with one reading every 5 s. The ten ticks light at 1, 2, 5, 10, 15, 25, 35, 50, 70 and 90% of the host, finer at the low end where most apps are. A lit tick stays until the share is a fifth below its step. A new app shows no scales until its first CPU reading, within about 6 s. After Home the last quiet reading shows at once. |
| Mark | Panel | A scale turns high by the [fleet mark's rule](run-node-reactor-and-cryosleep.md#reactor): CPU at or above 15% of the host for 10 s, changing at most every 5 s. RAM turns high at 15% of host memory and quiet below 14%; it counts only memory no other process shares, so it can be lower than the Load bay's figure. At 50% a scale is hot. |
| Capture | Panel | The [privacy lamp's](show-privacy-lamp.md) live streams, matched to a window through the process tree, show a microphone or camera icon. A stream without a process ID marks no window. |
| Agent | Panel | An [agent](../artifacts/agent.md) that waits for input or approval shows **Name needs you** on its host window. |
| Send | Panel → WM | Send a window's status only when it changes: `set_window_status`, private shell protocol v53. |
| Answer | WM | Input to the focused window pings its client at most every 2 s. After 5 s without an answer the frame shows **Not responding** with the time, and the WM asks again until the client answers. An idle session sends no pings; an app frozen by Cryosleep is never marked. |
| Draw | WM | Show one note: Not responding before a waiting agent. A note replaces the title; the icons stay beside either. Quiet scales show only where they leave [enough room](../system/window-frame.md#status) for the name and title; a high scale takes room from the title. |

Load and captures belong to a process, so every window of one app process shows
the same ones. Killing an app, network and disk use, and a setting to turn the
status off are outside this flow.

## Scenarios

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| <a id="f-wstat-1"></a>F-WSTAT-1 Quiet | A Node with idle windows | Work in one of them | Each frame with room shows its icon, name, title and two dim scales; nothing is lit in color. A narrow frame shows the icon, name and title only. | G-APP-STATUS-1 |
| <a id="f-wstat-2"></a>F-WSTAT-2 Busy | A terminal in a Node | Run a build that uses 40% of the host for 30 s | About 10 s in, its CPU scale shows seven ticks in the focus color, also on a narrow frame. It is dim again, or hidden on a narrow frame, a few seconds after the build ends. Other frames do not change. | G-APP-STATUS-1 |
| <a id="f-wstat-3"></a>F-WSTAT-3 Recording | A browser with two windows | Join a call with microphone and camera, then leave it | Both icons show on both windows while the call runs and go out when it ends. | G-APP-STATUS-2 |
| <a id="f-wstat-4"></a>F-WSTAT-4 Agent | An agent connected from a terminal window | It asks for approval; answer it | That window alone shows **Name needs you** until the request is answered. | G-APP-STATUS-3 |
| <a id="f-wstat-5"></a>F-WSTAT-5 Stuck | A focused app | Stop its process with SIGSTOP and type; then continue it | About 5 s after the first key its frame shows **Not responding** and counts. It clears within about a second of the app answering. | G-APP-STATUS-4 |
| <a id="f-wstat-6"></a>F-WSTAT-6 Narrow | A window with a note, both icons and both scales | Make it narrower | Quiet scales go first, then high ones, the lower before the higher, then the name shortens. The note and icons stay and the actions never move. | G-APP-STATUS-1 |
