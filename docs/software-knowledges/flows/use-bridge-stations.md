# Use bridge stations

**Status:** proposed 2026-12-02, not approved.
Supports [Work across several displays as bridge stations](../goals/manage-windows.md#work-across-several-displays-as-bridge-stations).
Design: [Main desktop gaps preview, Stations](../system/main-desktop-gaps-preview.html#stations).
Boundary: [Bridge stations](../../architecture/bridge-stations.md).

Trigger and preconditions: the native session runs with more than one
connected output, or a display is plugged in or out.
Participants and outcome: the WM owns outputs, their arrangement, the
pointer and each station's visible projection. desktopd owns Node
membership and records which Node each station shows. The Panel draws the
Bridge dock, one Node Panel per occupied station, the Home berths, berth plaques and
the Displays module. Each station shows its Node or stands dark.
Local transaction or state change: the WM commits the display arrangement
per set of connected displays; the Node shown on each station is
session-only, like the rest of the [Domain](../artifacts/domain.md) view
selection.
Failure and recovery: an output that fails its first modeset is left off
and named in a Mothership · System notice; the others still start. A
Displays change that is not confirmed in 15 s reverts.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Discover | WM | Every DRM output is enabled and added to one output layout. The WM looks up the saved arrangement for the set of displays, keyed by make, model and serial (connector name when there is no serial). With none saved, outputs sit left to right in connector order at their preferred mode and scale, and the built-in panel is the Bridge. `MOTHERSHIP_OUTPUT` still restricts the session to one connector for testing. |
| Bridge | WM and Panel | Home, the Home fleet and the Home dock live only on the Bridge. The fleet frame takes the Bridge's size and scale. |
| Stations | WM → desktopd → Panel | Each other output is a station named by its position (**Port**, **Starboard**, **Dorsal** for above) and shown on its plate with the display model. desktopd publishes `station.list` and, per station, the Node it shows or none. |
| Enter | Panel → desktopd → WM | Meta + 1–9, Slash `nodes <name>` and Home ship entry select the Node on the station that has keyboard focus. If another station already shows it, focus moves to that station instead. A Node leaving a station's view frees it. |
| Move | WM → desktopd → WM | Meta + Ctrl + ← / → sends the focused station's Node to the neighbouring station in that direction. If the neighbour shows a Node, the two swap. On Home, a ship dropped on a station's berth opens there. desktopd commits the new station view and the WM acknowledges each station's projection; membership and layout stay. With animations on, the Node's windows slide out of one edge and in at the other in 220 ms. |
| Berths | Panel | On Home, each station is a **berth** on the matching edge of the fleet frame: a chamfered plate with the station name and a recessed well holding the ship it shows, or **EMPTY**. Atlas draws it as a machined plate with an engraved name; Classic as glass with a contour. A dragged ship draws a dashed route to the berth under the pointer and lights its focus marks. A ship shown on another station keeps its place on the map, dimmed, with a tag compartment naming the station (**STBD**). |
| Station rail | Panel | An occupied station gets its own Node Panel (layer-shell on that output) for its Node: previews, Node telemetry and Node Slash. A dark station shows the dimmed wallpaper and a centered **berth plaque**: **STARBOARD BERTH**, the display model, and **Empty · Meta + 1–9 sends a Node here · or drop a ship on this berth from Home**. |
| Focus | WM | Keyboard focus follows a click into a station or a station change. The pointer crosses between outputs at shared edges. A new window from a launch marker goes to its Node wherever that Node is shown. |
| Hotplug | WM → desktopd → Panel | Unplugging a station returns its Node to not shown and moves focus to the Bridge. Unplugging the Bridge makes the leftmost remaining station the Bridge; Home and the dock move there and that station's Node returns to not shown. Plugging a display back applies the saved arrangement; it stands dark until a Node is sent to it. |
| Displays | Panel → WM | The Systems board gains **Displays** after Power: a scaled plan of stations to drag into place, and per station mode, scale (100–200% in 25% steps), on/off and **Make Bridge**. **Identify** (I) shows each station's name and model large on its own display for 3 s. Apply sends one request over the Panel's authenticated Wayland connection; the WM tests and commits the state and replies. A change of mode or scale shows **Keep these settings? 15 s** on every output; no answer reverts. |

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| <a id="f-stn-1"></a>F-STN-1 Every output | Laptop panel and one external monitor, no saved arrangement | Start the native session | Both light; Home and the dock are on the laptop panel. The monitor is the dark **Starboard** station. The pointer crosses at the shared edge. | G-WIN-STN-1 |
| <a id="f-stn-2"></a>F-STN-2 One station each | Ops on Starboard; focus on the Bridge in Home | Press Meta + the Ops slot | Focus moves to Starboard; the Bridge stays on Home. Ops is not drawn twice. | G-WIN-STN-2 |
| <a id="f-stn-3"></a>F-STN-3 Move | Dev on the Bridge, Ops on Starboard | Meta + Ctrl + → in Dev | Dev and Ops swap stations; each keeps its windows, focus and layout. On Home, drop Dev's ship on the Starboard berth: Dev opens there. | G-WIN-STN-3 |
| <a id="f-stn-4"></a>F-STN-4 Station rail | Ops on Starboard | Look at Starboard; then send Ops back to the Bridge | Starboard has a Node Panel for Ops; then the dimmed wallpaper and the Starboard berth plaque. | G-WIN-STN-4 |
| <a id="f-stn-5"></a>F-STN-5 Hotplug | Ops on Starboard; a terminal in Ops focused | Unplug the monitor; plug it back | Ops returns to the fleet with its windows; focus goes to the Bridge. Replugged, Starboard returns at its saved position, dark. | G-WIN-STN-5 |
| <a id="f-stn-6"></a>F-STN-6 Arrange | Two stations | In Displays, drag Starboard above the Bridge, set it to 150% and apply; do not confirm | It becomes **Dorsal** at once; the 15 s prompt expires and the previous arrangement returns. Apply again and confirm: it is kept after a session restart. | G-WIN-STN-6 |

## Decisions

- Proposed: Home stays on one station (the Bridge) and other stations show
  one Node each. A fleet map stretched across displays would split ships
  at the bezel.
- Proposed: the unit that moves between displays is a Node, not a window.
  Moving one window to another Node stays the [tractor beam](tractor-beam-window.md).
- Proposed: the WM saves the arrangement itself rather than exposing
  `wlr-output-management` to an external tool such as kanshi.
- Open: station names by position (Port, Starboard, Dorsal, Ventral) or
  plain connector names.
- Open: whether a dark station should offer Home's Inbox windows.
