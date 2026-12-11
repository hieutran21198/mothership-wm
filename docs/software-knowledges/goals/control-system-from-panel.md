# Control the system from the Panel

The desktop user needs to see and control notifications, capture, sound,
Bluetooth, Wi-Fi, playback and power from the shell instead of the host's
settings app.

## Success criteria

| ID | Criterion | Proven by |
| --- | --- | --- |
| G-PANEL-NOTICE-1 | **Source.** A toast names the Node and app. Ambiguous senders do not borrow the selected Node or Home. | [Ingress](../flows/show-notifications.md#ingress) |
| G-PANEL-NOTICE-2 | **History.** The Home bell exposes one history grouped by Node and then by application. Dismissing a toast or turning toasts off does not delete history. | [Reading](../flows/show-notifications.md#reading) |
| G-PANEL-NOTICE-3 | **Map feedback.** New Node activity has a short, distinct signal and an unread badge without moving the camera. | [Map feedback](../flows/show-notifications.md#home-fleet-feedback) |
| G-PANEL-PRIV-1 | **Lit while capturing.** An amber lamp shows in the Panel display on Home and in a Node while at least one app captures. It goes out when the last capture ends. | [F-PRIV-1](../flows/show-privacy-lamp.md#scenarios), [F-PRIV-2](../flows/show-privacy-lamp.md#scenarios) |
| G-PANEL-PRIV-2 | **Named.** Without hover, the user can read which kind is captured (MIC, CAM, SCR) and which app captures it. Assistive technology reads the same. | [F-PRIV-1](../flows/show-privacy-lamp.md#scenarios), [F-PRIV-3](../flows/show-privacy-lamp.md#scenarios) |
| G-PANEL-PRIV-3 | **Scope.** On Home, clicking the lamp opens the Systems board on Sound. In a Node the lamp is read-only and never opens Systems. | [F-PRIV-3](../flows/show-privacy-lamp.md#scenarios), [F-PRIV-4](../flows/show-privacy-lamp.md#scenarios) |
| G-PANEL-PRIV-4 | **Honest.** Mothership's own audio monitors do not light the lamp. When the capture watch cannot run, Systems says so instead of showing a dark lamp as safe. | [F-PRIV-5](../flows/show-privacy-lamp.md#scenarios), [F-PRIV-6](../flows/show-privacy-lamp.md#scenarios) |
| G-PANEL-DEV-1 | **Output.** From Home, choose the output device, then set its volume and mute. Playing audio follows the choice. | [F-DEV-1](../flows/control-devices.md#f-dev-1) |
| G-PANEL-DEV-2 | **Input.** Choose the microphone and set its level and mute. A muted microphone is visible on the dock. | [F-DEV-1](../flows/control-devices.md#f-dev-1) |
| G-PANEL-DEV-3 | **Bluetooth.** Turn Bluetooth on or off, connect or disconnect a paired device, and pair a new one after confirming its code. A connected headset can then be chosen as the output. | [F-DEV-2](../flows/control-devices.md#f-dev-2) |
| G-PANEL-DEV-5 | **On the map.** Home shows planets with pulses for connected paired devices. A Bluetooth scan also shows disconnected paired planets and reveals Nearby bubbles. | [F-DEV-4](../flows/control-devices.md#f-dev-4) |
| G-PANEL-DEV-6 | **Planet detail.** From a paired planet on Home, read the device state, connect or disconnect it, and confirm before removing its pairing. | [F-DEV-5](../flows/control-devices.md#f-dev-5) |
| G-PANEL-DEV-4 | **Honest.** A missing sound server, Bluetooth adapter or blocked radio is named in the board with what still works. Nothing claims success before the system reports it. | [F-DEV-3](../flows/control-devices.md#f-dev-3) |
| G-PANEL-WIFI-1 | **Scan.** From Home, start a scan and see each network in reach with its name, security, band and signal. Hidden networks are counted, not listed. | [F-WIFI-1](../flows/control-wifi.md#f-wifi-1) |
| G-PANEL-WIFI-2 | **Join.** Join an open or a saved network in one action, or a new secured network after entering its password. A wrong password is reported as one and can be retried. | [F-WIFI-2](../flows/control-wifi.md#f-wifi-2) |
| G-PANEL-WIFI-3 | **On the map.** A Wi-Fi scan shows as green sonar and reveals beacons at free spots on Home. Disconnected saved networks appear during the scan. The connected network is a relay beacon that pulses with real traffic like a music relay, and goes dark when there is no internet. | [F-WIFI-1](../flows/control-wifi.md#f-wifi-1), [F-WIFI-3](../flows/control-wifi.md#f-wifi-3) |
| G-PANEL-WIFI-4 | **Honest.** Connected is shown only after the network manager reports it. A captive portal and a network without internet are named as such. A missing NetworkManager, missing adapter or blocked radio is named with what still works. | [F-WIFI-4](../flows/control-wifi.md#f-wifi-4) |
| G-PANEL-WIFI-5 | **Leave.** Disconnect, or forget a saved network after confirming. | [F-WIFI-2](../flows/control-wifi.md#f-wifi-2) |
| G-PANEL-MEDIA-1 | **Reach playback.** Read and control playback from the analog tray. Open and dismiss details with the active desktop view available again and the rail footprint fixed. | [F-MEDIA-1](../flows/control-media-playback.md#f-media-1) |
| G-PANEL-MEDIA-2 | **Control a known player.** See the selected player and track, switch between players, and play, pause, skip, or seek where the selected app allows it. | [F-MEDIA-2](../flows/control-media-playback.md#f-media-2) |
| G-PANEL-MEDIA-3 | **Read limited or missing playback.** Read the playback state when cover art or seeking is unavailable. If a player exits, controls for it disappear and the board hides entirely when no app has media. | [F-MEDIA-3](../flows/control-media-playback.md#f-media-3) |
| G-PANEL-MEDIA-4 | **See playback activity.** The expanded player and the full tray show a frequency spectrum while audio is playing, and the tray makes the bass and its kicks visible. Pausing settles it. Reduced motion keeps it still. | [F-MEDIA-4](../flows/control-media-playback.md#f-media-4) |
| G-PANEL-MEDIA-5 | **Keep the source in its Node.** Playback continues across views. Home offers session players, and each Node offers the players that belong to it. | [F-MEDIA-5](../flows/control-media-playback.md#f-media-5) |
| G-PANEL-MEDIA-6 | **Control playback at its window.** A Node window that plays or pauses media shows its track and controls in its own frame, and the Panel's Now Playing steps aside while that window has focus. | [F-MEDIA-6](../flows/control-media-playback.md#f-media-6) |
| G-PANEL-PWR-1 | **Read.** On Home, a **PWR** readout shows the system battery as five cells and a percentage, with a charge or plug mark, only when the machine has a system battery. Opening it shows the Systems board on **Power** with the level, state, time to empty or full, and the last two hours of charge with a projection to empty, full or the critical action, as UPower reports them. | [F-PWR-1](../flows/control-power.md#f-pwr-1) |
| G-PANEL-PWR-2 | **Warn.** At 20% and 10% while discharging, Mothership posts one Mothership · System notice each; the readout turns amber at 20% or less. Plugging in clears the amber state. Mothership never suspends or powers off by itself. | [F-PWR-2](../flows/control-power.md#f-pwr-2) |
| G-PANEL-PWR-3 | **Profile.** **Power saver**, **Balanced** and **Performance** are chosen on the board; the selection shows only after power-profiles-daemon reports it. A missing daemon names itself and hides the control. | [F-PWR-3](../flows/control-power.md#f-pwr-3) |
| G-PANEL-PWR-4 | **Brightness.** The board level and the brightness keys change the built-in panel's backlight through logind, without root and without a helper. The level shown is the one the kernel reports. | [F-PWR-4](../flows/control-power.md#f-pwr-4) |
| G-PANEL-PWR-5 | **Night watch.** Night watch warms every managed output in the native session, on demand or on a fixed daily schedule, with a ramp. Screenshots and screen casts keep the true colors. In a nested session the control says the host desktop owns it. | [F-PWR-5](../flows/control-power.md#f-pwr-5) |
| G-PANEL-PWR-6 | **Home only.** Power is a Mothership-scope board like the rest of Systems: nothing in a Node opens it, and Node Slash has no `systems power`. | [F-PWR-6](../flows/control-power.md#f-pwr-6) |

## Flows

- [Read notifications by Node and application](../flows/show-notifications.md).
- [Show the privacy lamp](../flows/show-privacy-lamp.md).
- [Control devices from the Systems board](../flows/control-devices.md).
- [Join Wi-Fi from the Systems board and the Home map](../flows/control-wifi.md).
- [Use Now Playing in the Panel](../flows/control-media-playback.md).
- [Control power from the Systems board](../flows/control-power.md).

## Identify and revisit notifications

The desktop user can tell where a notification came from and read it
later without letting pop-ups interrupt every view.

## See when an app captures the microphone, camera or screen

The desktop user needs to know at a glance when any app is recording the
microphone, camera or screen, and which app it is, because capture is
silent and machine-wide. Today the Systems button shows only a struck
microphone when the default input is muted; nothing shows that a stream
is recording.

The lamp is an indicator, not a control. It does not stop, block or mute a
capture. Capture that bypasses PipeWire (an app reading a camera device
directly) is out of scope unless the owner chooses device detection; see
the [Flow decisions](../flows/show-privacy-lamp.md#open-decisions).

## Control sound and Bluetooth devices from the shell

The desktop user needs to change the speaker or microphone, set their
levels and connect Bluetooth devices without leaving Mothership for the
host's settings app. Today Home shows only a read-only output level, and
[Node Volume](../system/home-panel.md#node-volume) changes app streams,
not devices.

Not a replacement for the host's settings: no Wi-Fi, display, power
profiles, per-port routing, codec choice or audio effects in this slice.
Device changes are machine-wide, so in a nested session they also change
the host desktop. Because they are wider than any Node, the board is
Mothership (Home) scope only; no Node panel opens it.

## Join Wi-Fi networks from the shell

The desktop user needs to see which Wi-Fi networks are in reach, join one
(with its password when it is secured), and tell whether the connection
actually reaches the internet, without leaving Mothership for the host's
settings app. The [device part](#control-sound-and-bluetooth-devices-from-the-shell) left Wi-Fi out of the
Sound and Bluetooth slice.

Not in this slice: wired, VPN, hotspot, enterprise (802.1X) sign-in, static
IP or DNS settings, and per-connection proxy. Wi-Fi is machine-wide, so in a
nested session it also changes the host. Like the Systems board, it is Home
(Mothership) scope only; no Node panel opens it.

## Control media playback from the Panel

A person needs to see and control the current track from Home and from the
Node playing it. They need to tell which application a control
will affect.

## Read and control power from the Systems board

The desktop user on a laptop needs to see the battery, choose a power
profile, set the display brightness and turn on **Night watch** (night light) without
leaving Mothership, because a primary desktop that hides the battery or
needs a host tool for brightness cannot be used unplugged.
Today the only battery in the shell belongs to Bluetooth devices
([Control devices](#control-sound-and-bluetooth-devices-from-the-shell)).

Not in scope: suspend and lid policy (logind keeps them), screen lock before
sleep (a native-session gap of its own), external monitor brightness over
DDC/CI, and sunset times from a location.
