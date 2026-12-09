# Join Wi-Fi from the Systems board and the Home map

**Status:** design approved by the owner 2026-11-28 (sonar scan, Wi-Fi green and Bluetooth purple, beacons at random free spots, relay satellite connect, burst-ring relay beacon, motion at 0.35× the first draft). Implemented in the working tree the same day (`apps/panel/systems-wifi.c`, `map-wifi.c`, `map-wifi-detail.c`, the Network module in `systems-board.c`, Slash in `slash-ui.c`); awaiting native acceptance.
Supports [Join Wi-Fi networks from the shell](../goals/control-system-from-panel.md#join-wi-fi-networks-from-the-shell).
Preview: [Wi-Fi map preview](../system/wifi-map-preview.html). Map rules: [Wi-Fi networks](../system/center-map-ui.md#wi-fi-networks).

Trigger and preconditions: the user is on Home, NetworkManager runs on the
system bus and a Wi-Fi device exists.
Participants and outcome: the Panel talks to NetworkManager directly, like it
talks to BlueZ in [Control devices](control-devices.md). desktopd and the WM
take no part: network state is machine state, not Node state.
Local state: NetworkManager owns connections and saved secrets; a new password
is stored in the connection profile system-wide, so any user of the machine can
join that network. The Panel keeps only beacon spots and the open card for the session.
Failure and recovery: every error shows on the card or row that caused it,
keeping the last reported state, with retry enabled.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Open | Panel | The Systems board gains a **Network** module on its rail, below Bluetooth, with a one-line status (**Hangar-5G · 82%**, **Not connected**, **Off**). Slash adds `systems network` and `systems wifi scan`. Home only; entering a Node closes the board and any Wi-Fi card. |
| Watch | Panel → NetworkManager | One GDBus watch of `org.freedesktop.NetworkManager` runs for the Panel session: the Wi-Fi device, its access points, the active connection and its state, `Connectivity`, and `WirelessEnabled` / `WirelessHardwareEnabled`. It starts no scan. |
| Module | Panel | A **Wi-Fi** Off / On control. The connected network first, then saved networks in reach, then the rest by signal. A row shows the SSID, signal bars, security and band, with **Connect** or **Disconnect**. Access points with the same SSID and security are one row with ×N. Hidden networks are counted only. **Scan** requests one scan. |
| Scan | Panel → NetworkManager | `Device.Wireless.RequestScan`. NetworkManager reports the scan done when `LastScan` changes (the Panel waits at least 2 s and at most 15 s). A rate-limit refusal is shown as **Scanned moments ago** and the current list is kept. |
| Map scan | Panel | While the Panel's own Wi-Fi scan runs, the Home map shows the [Bluetooth sonar](../system/center-map-ui.md#bluetooth-devices) in Wi-Fi green at Wi-Fi speed: a ring every 6.9 s at 126 logical px/s, fading with distance, and four transponder ticks a little wider than the Bluetooth ticks. Each named network becomes a beacon at a random free spot. Saved networks appear when listed by the scan and brighten when a ring reaches them. Unsaved beacons appear when their ring arrives. After NetworkManager reports the scan, no new ring starts, but the sonar keeps running until a ring has reached every network found. Disconnected saved beacons leave when the sonar ends, including a beacon with an open card. Other disconnected beacons fade 30 s after the scan ends unless selected. The Network module keeps the saved networks in reach available between scans. When the frame is at least 480 logical px tall, the bottom edge shows the channel ruler, one peak per visible network. |
| Card | Panel | Selecting a beacon or a row opens a card shaped like the [Bluetooth planet detail](../system/center-map-ui.md#bluetooth-planet-detail): SSID, security, band and channel, ×N access points, status, signal, and when connected the address and live traffic. Actions: **Connect** / **Cancel** / **Disconnect**, **Sign in…** for a portal and **Forget…** for a saved network. |
| Password | Panel | A secured network without a saved connection asks for its password in the card. The field receives W / A / S / D as text. **Show** toggles visibility. Fewer than 8 characters is refused locally for WPA-PSK. |
| Connect | Panel → NetworkManager | `AddAndActivateConnection` for a new network, `ActivateConnection` for a saved one. The card status follows the device state at once: PREPARE / CONFIG **Associating…**, NEED_AUTH **Authenticating…**, IP_CONFIG / IP_CHECK **Getting address…**, ACTIVATED **Connected**. The map plays the relay satellite: Mothership launches a small satellite on a curved course with a dotted wake (associating, 2.6 s), it orbits the beacon while the lock glows (authenticating, 3.4 s a lap), the beacon grows into the relay beacon (getting address, 1.3 s), and only after ACTIVATED the link draws back from the beacon to Mothership while the satellite docks into the beacon (1.7 s), then the link fades. Map phases play in order; when NetworkManager is ahead, the remaining phases run at 3× until they catch up. **Cancel** deactivates the pending connection. |
| Settle | Panel | `Connectivity` FULL: the relay beacon with burst rings. PORTAL: amber relay beacon, no rings, **Sign in…** opens the check URL in the default browser. LIMITED or NONE: the relay beacon goes dark (dim core) with an amber rim, **No internet**. |
| Relay beacon | Panel | The connected network's beacon grows into a 9 logical px (half-diagonal) diamond with an inset rim and a core light, in place. Nothing rotates and nothing connects it to Mothership. A traffic burst (the byte rate jumping well above its recent average) flashes the core and sends one ring that reaches further for a bigger burst (up to 34 px) and lasts 2.3 s; steady heavy traffic sends a soft ring about every 3.4 s; idle is still. Rates come from the same counters as NET telemetry. Follows Fleet motion and freezes with the fleet; Motion Off shows no rings. |
| Fail | Panel | A wrong password (state reason NO_SECRETS or SUPPLICANT_DISCONNECT during auth): the satellite drifts off and fades, the beacon shakes, and the card shows **Wrong password. Try again.** with the field focused. Not found or timeout: **Could not connect: the network is out of reach.** NetworkManager removes a connection created by a failed `AddAndActivateConnection`. |
| Leave | Panel → NetworkManager | **Disconnect** deactivates the active connection: the rings stop and the relay beacon shrinks. A saved beacon remains available on the map during a scan and leaves outside it. **Forget…** asks for confirmation (Cancel has initial focus) and deletes the saved connection. |

Failure and recovery: without NetworkManager the module reads **Network
unavailable: NetworkManager is not running** and the other modules work. With
no Wi-Fi device it reads **No Wi-Fi adapter**. A hardware or rfkill block
reads **Wi-Fi is blocked by the system (airplane mode or a hardware switch)**
with no On control. A polkit refusal is shown as returned.

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| <a id="f-wifi-1"></a>F-WIFI-1 | Wi-Fi on, several networks in reach | Press Scan in Network | Green sonar rings leave Mothership; each named network appears as a row and a beacon; hidden networks are counted; the sonar stops once every found network is shown; the disconnected saved Hangar beacon leaves when sonar stops and its card closes. Unsaved scan results fade after 30 s unless selected. On a frame under 480 px tall there is no channel ruler | G-PANEL-WIFI-1 |
| <a id="f-wifi-2"></a>F-WIFI-2 | A new WPA2 network in reach | Connect, enter a wrong password, then the right one | **Wrong password** after the first try with the field focused and the satellite gone; after the second, **Connected** only once ACTIVATED is reported, and the satellite docks into the relay beacon. Disconnect shrinks the relay beacon and it leaves outside a scan. Forget asks first and removes the saved network | G-PANEL-WIFI-2, G-PANEL-WIFI-5 |
| <a id="f-wifi-3"></a>F-WIFI-3 | Connected, motion on | Load a page, play a video, then start a large download | Each page load sends a burst ring; the video sends one about every chunk; the download sends soft rings about every 3.4 s. When traffic stops, the rings stop. Unfocused Home freezes them. Motion Off shows no rings | G-PANEL-WIFI-3 |
| <a id="f-wifi-4"></a>F-WIFI-4 | A café network with a captive portal | Connect | **Connected · sign-in required**, an amber relay beacon and **Sign in…**. With no internet, the relay beacon goes dark. Stop NetworkManager: the module names it and Sound and Bluetooth still work. Block the radio with rfkill: the blocked message replaces the On control | G-PANEL-WIFI-4 |

## Implementation notes

Differences from the steps above, found while building (2026-11-28):

- The board shows each network as a row with inline status, error, password
  field and Forget confirmation rather than a separate card; rows show no live
  traffic. Forget is also Backspace on a saved row.
- Password fields on the board and on the map card are drawn by the Panel and
  fed by its key handler: W / A / S / D, digits and Space type as text; there is
  no input method or compose support. The map card field has no caret movement.
- The channel ruler hides once the scan results fade. Only disconnected
  beacons shown as scan results blink.
- With several Wi-Fi devices, the Panel uses the one carrying NetworkManager's
  primary connection, else one that is connecting or connected.
- The orbit and lock glow play only when NetworkManager reports NEED_AUTH;
  otherwise the satellite holds at the end of its course until the address
  phase. A failed connect deletes a profile the Panel created for it.

## Decisions

- 2026-11-28, owner: the Wi-Fi scan uses the Bluetooth sonar; each radio has its own color (Bluetooth purple, Wi-Fi green). Bluetooth purple changes the approved [Bluetooth map](../system/center-map-ui.md#bluetooth-devices); it was cyan before and is now purple in `apps/panel/map-devices.c`.
- 2026-11-28, owner: no traffic line between Mothership and the network. Earth and anything that circles while connected (a halo, a turning rim, a satellite left in orbit) were rejected; the connected network is a still relay beacon with burst rings.
- 2026-11-28, owner: beacons at random free spots (not docked on the frame edge), fading 30 s after a scan; Wi-Fi motion at 0.35× the first draft.
- 2026-11-28, owner: NetworkManager stores new passwords (system-wide, no Panel secret agent). Disconnected saved networks in reach are scan-only on the map, like disconnected paired Bluetooth devices.
