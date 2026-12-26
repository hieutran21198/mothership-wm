# Bridge stations (proposed)

**Status:** proposed 2026-12-02, not approved. Supports
[Work across several displays as bridge stations](../software-knowledges/goals/manage-windows.md#work-across-several-displays-as-bridge-stations)
and [Use bridge stations](../software-knowledges/flows/use-bridge-stations.md).

Today the native WM keeps one `wm->output` (`apps/wm/nested.c`,
`native_output_added`) and refuses later connectors so the session never
exposes a partially managed output. About 140 code paths read that single
output. Stations replace it with a list of outputs, each with its own scene
projection, while Home stays on one of them.

## Model

| Concept | Owner | Lifetime |
| --- | --- | --- |
| Output and arrangement (position, mode, scale, transform, on/off) | WM | Saved per set of displays in the WM config, keyed by make/model/serial |
| Bridge (the station that hosts Home) | WM | Saved with the arrangement |
| Station → shown Node | desktopd | Session-only; generalizes today's single view selection |
| Node Panel per station | Panel | One layer-shell surface set per occupied station |

desktopd's selection becomes a map from station ID to view. `FocusDomain`
gains a station argument (default: the focused station) and the WM
acknowledges per station. [DOM-3](../software-knowledges/artifacts/domain.md)
gains: a Node is in at most one station's projection.

## Phases

1. **Outputs, not stations.** Replace `wm->output` with an output list and
   `wlr_output_layout`; render, damage, scene-glass, video-frost, previews
   and screenshot per output. Non-Bridge outputs show wallpaper only.
   Headless test with two outputs. This is the risky refactor.
2. **Stations.** Per-station projection, the station argument on enter and
   move, station events on the desktopd stream, Node Panel per station.
3. **Displays module and hotplug policy**, with the revert timer.

[Screen cast](screen-cast.md) lists each output once phase 1 lands; the
[muster roll](../software-knowledges/flows/muster-fleet-at-login.md)
stores a station key from the start so it needs no format change.

## Not chosen

- A Home map spanning outputs: the fleet frame, the Load bay and the dock assume one
  rectangle, and ships would cut at the bezel.
- Exposing `wlr-output-management` for kanshi or wlr-randr: a second writer
  of the arrangement would race the Displays module.
- Multi-output in the nested session: the parent owns displays; one nested
  window stays one output.
