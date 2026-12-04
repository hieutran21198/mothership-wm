# Work across several displays as bridge stations

**Status:** proposed 2026-12-02, not approved. See the
[Main desktop gaps preview](../system/main-desktop-gaps-preview.html#stations)
and [Bridge stations](../../architecture/bridge-stations.md).

The desktop user with a laptop and one or two monitors needs each display to
show its own Node and to move a Node between displays, because the native
session publishes only the first DRM output today
([Use Mothership Dev](../flows/use-native-dev-session.md)) and a primary
desktop must use every attached display.

**Bridge** is the station that holds Home and the Home dock. Every other
output is a **station** that shows one Node or stands dark.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-STN-1 Every output | Each connected output becomes a station at its saved position, scale and mode, and the pointer crosses between them along their shared edges. The first output, or the one the user chose, is the Bridge. | [F-STN-1](../flows/use-bridge-stations.md#f-stn-1) |
| G-STN-2 One Node, one station | A station shows at most one Node and a Node is shown on at most one station. Entering a Node that another station shows moves focus to that station; it never duplicates or steals the Node. | [F-STN-2](../flows/use-bridge-stations.md#f-stn-2) |
| G-STN-3 Move a Node | Meta + Ctrl + ← / → sends the current Node to the neighbouring station. On Home, dropping a ship on a station's berth opens that Node there. Window membership and the Node layout do not change. | [F-STN-3](../flows/use-bridge-stations.md#f-stn-3) |
| G-STN-4 Station rail | Each station with a Node has its own Node Panel for that Node. A dark station shows the wallpaper and a **berth plaque** with its name, display model and how to send a Node there. On Home, every station is a **berth** on the matching edge of the fleet frame showing the ship it holds; that ship's tag carries the station's short name. | [F-STN-4](../flows/use-bridge-stations.md#f-stn-4) |
| G-STN-5 Hotplug | Unplugging a station returns its Node to the fleet (not shown, windows kept) and moves keyboard focus to the Bridge. Unplugging the Bridge makes the leftmost remaining station the Bridge and moves Home there. Plugging a known display restores its arrangement. | [F-STN-5](../flows/use-bridge-stations.md#f-stn-5) |
| G-STN-6 Arrange | A **Displays** module on the Systems board arranges stations, sets scale and mode, chooses the Bridge and keeps the result per set of displays. A change that loses the picture reverts after 15 s unless confirmed. **Identify** shows each station's name large on its own display for 3 s. | [F-STN-6](../flows/use-bridge-stations.md#f-stn-6) |

Not in scope: mirroring, a Home map spanning several outputs, per-station
wallpapers, and multiple outputs in the nested session (the parent desktop
owns its own displays).
