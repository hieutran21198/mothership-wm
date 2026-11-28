# Join Wi-Fi networks from the shell

**Status:** design approved by the owner 2026-11-28; implemented in the working tree the same day, awaiting native acceptance. See the
[Wi-Fi map preview](../system/wifi-map-preview.html).

The desktop user needs to see which Wi-Fi networks are in reach, join one
(with its password when it is secured), and tell whether the connection
actually reaches the internet, without leaving Mothership for the host's
settings app. The [device Goal](control-devices.md) left Wi-Fi out of the
Sound and Bluetooth slice.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-WIFI-1 Scan | From Home, start a scan and see each network in reach with its name, security, band and signal. Hidden networks are counted, not listed. | [F-WIFI-1](../flows/control-wifi.md#f-wifi-1) |
| G-WIFI-2 Join | Join an open or a saved network in one action, or a new secured network after entering its password. A wrong password is reported as one and can be retried. | [F-WIFI-2](../flows/control-wifi.md#f-wifi-2) |
| G-WIFI-3 On the map | A Wi-Fi scan shows as green sonar and reveals beacons at free spots on Home. Disconnected saved networks appear during the scan. The connected network is a relay beacon that pulses with real traffic like a music relay, and goes dark when there is no internet. | [F-WIFI-1](../flows/control-wifi.md#f-wifi-1), [F-WIFI-3](../flows/control-wifi.md#f-wifi-3) |
| G-WIFI-4 Honest | Connected is shown only after the network manager reports it. A captive portal and a network without internet are named as such. A missing NetworkManager, missing adapter or blocked radio is named with what still works. | [F-WIFI-4](../flows/control-wifi.md#f-wifi-4) |
| G-WIFI-5 Leave | Disconnect, or forget a saved network after confirming. | [F-WIFI-2](../flows/control-wifi.md#f-wifi-2) |

Not in this slice: wired, VPN, hotspot, enterprise (802.1X) sign-in, static
IP or DNS settings, and per-connection proxy. Wi-Fi is machine-wide, so in a
nested session it also changes the host. Like the Systems board, it is Home
(Mothership) scope only; no Node panel opens it.
