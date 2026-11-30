# See when an app captures the microphone, camera or screen

**Status:** Design approved by the owner 2026-11-30 ([Panel additions preview](../system/panel-additions-preview.html)); implemented 2026-11-30 in the Panel, awaiting native acceptance. Approved defaults: the lamp lives in the shared [Status slot](../system/home-panel.md#privacy-lamp) at the left of the center display; microphone and camera count now, screen capture is out of scope until Mothership can capture the screen. The microphone uses the Systems `pactl subscribe` (source-output events); cameras use `pw-dump --monitor` (active links out of a v4l2 or libcamera Video/Source). Apps that open `/dev/video*` directly are not seen.

The desktop user needs to know at a glance when any app is recording the
microphone, camera or screen, and which app it is, because capture is
silent and machine-wide. Today the Systems button shows only a struck
microphone when the default input is muted; nothing shows that a stream
is recording.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-PRIV-1 Lit while capturing | An amber lamp shows in the Panel display on Home and in a Node while at least one app captures. It goes out when the last capture ends. | [F-PRIV-1](../flows/show-privacy-lamp.md#scenarios), [F-PRIV-2](../flows/show-privacy-lamp.md#scenarios) |
| G-PRIV-2 Named | Without hover, the user can read which kind is captured (MIC, CAM, SCR) and which app captures it. Assistive technology reads the same. | [F-PRIV-1](../flows/show-privacy-lamp.md#scenarios), [F-PRIV-3](../flows/show-privacy-lamp.md#scenarios) |
| G-PRIV-3 Scope | On Home, clicking the lamp opens the Systems board on Sound. In a Node the lamp is read-only and never opens Systems. | [F-PRIV-3](../flows/show-privacy-lamp.md#scenarios), [F-PRIV-4](../flows/show-privacy-lamp.md#scenarios) |
| G-PRIV-4 Honest | Mothership's own audio monitors do not light the lamp. When the capture watch cannot run, Systems says so instead of showing a dark lamp as safe. | [F-PRIV-5](../flows/show-privacy-lamp.md#scenarios), [F-PRIV-6](../flows/show-privacy-lamp.md#scenarios) |

The lamp is an indicator, not a control. It does not stop, block or mute a
capture. Capture that bypasses PipeWire (an app reading a camera device
directly) is out of scope unless the owner chooses device detection; see
the [Flow decisions](../flows/show-privacy-lamp.md#open-decisions).
