# Show the privacy lamp

**Status:** Design approved by the owner 2026-11-30 ([Panel additions preview](../system/panel-additions-preview.html)); implemented 2026-11-30 in the Panel, awaiting native acceptance. Approved defaults: the lamp lives in the shared [Status slot](../system/home-panel.md#privacy-lamp) at the left of the center display; microphone and camera count now, screen capture is out of scope until Mothership can capture the screen. The microphone uses the Systems `pactl subscribe` (source-output events); cameras use `pw-dump --monitor` (active links out of a v4l2 or libcamera Video/Source). Apps that open `/dev/video*` directly are not seen.
Supports [See when an app captures the microphone, camera or screen](../goals/control-system-from-panel.md#see-when-an-app-captures-the-microphone-camera-or-screen).

Trigger and preconditions: an app starts a microphone, camera or screen
capture stream on the user's PipeWire server. The Panel is running; it
needs no Fcitx, BlueZ or desktopd state.
Participants and outcome: PipeWire reports streams; the Panel shows an
amber lamp naming the capturing apps on Home and in a Node.
Local transaction or state change: none. The Panel only reads PipeWire
state and keeps the lamp state in its own process. desktopd and the WM
take no part, and nothing crosses service IPC.
Failure and recovery: if the watch cannot start or its source exits, the
lamp stays off, the Systems board names the problem, and the watch
restarts with back-off like the [Systems sound watch](control-devices.md).

The PipeWire server is per user, so in a nested session the lamp also
lights for apps on the host desktop. That is intended: capture is
machine-wide.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Watch | Panel → PipeWire | One watch runs for the Panel session and reacts only to stream and link events, coalesced for 120 ms. No timer samples it. The mechanism (native registry listener, `pw-dump --monitor`, or `pactl subscribe` source-output events for the microphone only) is an open decision. |
| Classify | Panel | A capture is a running client input stream linked to a source. **MIC**: an audio source that is not a sink monitor. **CAM**: a video source from a camera device. **SCR**: any other video source, such as a portal screen cast. Paused or corked streams do not count. Streams owned by Mothership's own processes, and any capture of a sink monitor (the Panel's music bass and spectrum readers), do not count. |
| Name | Panel | Group captures by app. Use the stream's application name, then the process name. Order apps by when their capture started, newest first. |
| Light | Panel | The lamp turns on steady amber, with no idle animation. With GTK animations on, a newly capturing app sends one amber ring out from the lamp (300 ms); nothing repeats. Placement on Home and in a Node is an open decision; the lamp stays inside the display glass, not on the rail metal. |
| Caption | Panel | Beside the lamp, paint the kinds in use and the newest app: **MIC · Firefox**, **CAM MIC · Zoom +1**. On a narrow display drop the app name, then the kinds; the lamp stays. The lamp's accessible name states every kind and app, for example **Capturing: microphone by Firefox, screen by OBS Studio**. No tooltip. |
| Open (Home) | Panel | On Home the lamp is a button. Click, or Enter while it has keyboard focus, opens the [Systems board](control-devices.md) on Sound. Under **Input** the board lists **In use by** with each app and its kinds. **D** still opens Systems as before. |
| Read only (Node) | Panel | In a Node the lamp and caption do not take pointer input or focus, and nothing opens Systems. To see the full list, return to Home. |
| Clear | Panel | When PipeWire reports the last capture ended, the lamp fades out in 140 ms (at once without animations) and the caption goes. The **In use by** list empties. |

## Scenarios

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| F-PRIV-1 | Home is open, no capture runs | Start a voice recorder that records the default microphone | The lamp turns amber with one ring and reads **MIC · Recorder**. Stop recording: the lamp goes out. Nothing moves between those events. | G-PANEL-PRIV-1, G-PANEL-PRIV-2 |
| F-PRIV-2 | A browser in Node Ops shares the screen and camera | Enter Ops, then return to Home | The lamp stays lit in both views and reads **CAM SCR · Browser** in each. | G-PANEL-PRIV-1 |
| F-PRIV-3 | Firefox records the microphone and OBS records the screen | Click the lamp on Home | Systems opens on Sound. **In use by** lists OBS Studio (screen) and Firefox (microphone). A screen reader reads the same list from the lamp. | G-PANEL-PRIV-2, G-PANEL-PRIV-3 |
| F-PRIV-4 | The same captures run, Node Ops is active | Click the lamp, then press Tab through the dock | Nothing opens, the lamp is never focused, and the view is unchanged. | G-PANEL-PRIV-3 |
| F-PRIV-5 | Music plays with the music zone and Now Playing spectrum active | Watch the dock | The lamp stays off: the Panel's own monitor captures do not count. | G-PANEL-PRIV-4 |
| F-PRIV-6 | The PipeWire watch cannot start (tool missing or server down) | Open Systems on Home | Sound reads **Capture watch unavailable** with the reason; the rest of Sound still works. When the server returns, the watch restarts and the lamp reflects live captures. | G-PANEL-PRIV-4 |
| F-PRIV-7 | GTK animations are off | Start and stop a capture | The lamp turns on and off at once with no ring. | G-PANEL-PRIV-1 |

## Open decisions

- **Placement.** On Home: before the clock column, or under the time in
  place of the date while capturing. In a Node with telemetry off (the
  default): at the left end of the preview lane, or on the Node readout
  only when telemetry is on.
- **Kinds.** Count all three, or start with microphone only. Inside a
  Mothership session no app can screen-cast today: the private portal
  offers only FileChooser and Settings, and the WM has no screen-copy
  protocol. SCR would light only for host apps in a nested session until
  Mothership offers screen cast.
- **Direct camera access.** Many apps open `/dev/video*` without
  PipeWire. Detecting them needs a scan of the user's open device files,
  which no Panel watch does today. Accept the gap or add that check.
- **Watch mechanism.** `pactl subscribe` already runs but covers only
  audio. `pw-dump --monitor` covers all three kinds but reports every
  parameter change. A native PipeWire registry listener is cheapest but
  adds a library to the Panel build.
- **Unavailable state.** Show nothing on the dock, or a dim hollow lamp,
  when the watch cannot run.
- **Node scope.** The lamp shows captures from every Node and the host.
  Confirm the Node caption names apps outside that Node.
