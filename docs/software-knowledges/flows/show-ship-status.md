# Show ship status on Home

**Status:** Cloak, its command packet and the Detail Silent running button implemented 2026-11-27 and owner accepted in a native Mothership Dev session (candidate `build-zvH5676i`) on 2026-11-27; the Detail Loadout and Today rows implemented with their features; Comms arcs implemented 2026-11-27 and owner accepted in a native Mothership Dev session (candidate `build-kuuGdEco`) on 2026-11-27; the music zone approved by the owner and implemented 2026-11-27; its bass-reactive circular redesign owner-approved and implemented 2026-11-28, awaiting native acceptance.
Supports [Read each Node's state on Home](../goals/use-home-fleet.md#read-each-nodes-state-on-home).
Design: [Fleet Ops preview, scene 1](../system/fleet-ops-preview.html); music:
option B of the [Music spectrum preview](../system/music-spectrum-preview.html)
(owner-approved 2026-11-30; supersedes the zone of the
[Music bass preview](../system/music-bass-preview.html) and the
[Music zone preview](../system/music-zone-preview.html)). Tags, compartments
and colors follow the [HUD language](../system/center-map-ui.md#hud-language).

Status is paint on the world layers of the
[Home fleet](../system/center-map-ui.md). It adds no hit targets and does
not change marker size, label position or route endpoints.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Sample | Panel → PulseAudio | Only while Home shows the fleet, run `pactl subscribe`; on sink-input events (coalesced for 150 ms) list sink inputs and resolve them to Nodes with the [Node Volume](../system/home-panel.md#node-volume) scope rules. A stream is playing when it is not corked. Shared or unidentifiable streams and the Default Node mark nothing. Stop the subscription and clear comms when the user leaves Home. |
| Comms | Panel | For comms streams, draw three short still arcs ahead of the ship's bow in the marker cyan (owner-approved 2026-11-30: no brightness loop). When every playing stream of the Node is muted (Node Volume mute or a Silent running hold), the arcs are struck through. Custom Node SVGs get the same arcs above the icon. |
| Cloak | Panel | For a Node whose [Silent running](run-silent.md) preference is not Off, draw the hull outline dashed and the dark planes at about 50% opacity. The label, focus treatment and unread badge keep full contrast. |
| Command | Panel | The Node Detail **Silent running** button saves the change and Mothership sends the command packet at once; the button shows the saved state immediately and the ship changes when the packet arrives. A Silent running change made away from Home waits for the return to Home. After the opening radar, Mothership sends one straight cyan command packet with a bright chevron head along that Node's route (about 550 ms). On arrival a cyan ring closes on the ship while the hull morphs between solid and cloaked (about 150 ms). Turning it off sends the same packet and morphs back. Until arrival the ship shows its previous state. Commands fly before notice pulses, one packet at a time. Toggling on and off before returning Home sends nothing. With Motion Off, or if the user leaves Home mid-flight, the ship shows the saved state without a packet. Keep the ship anchors and the route color fixed. |
| Classify | Panel → session bus | A playing stream is music when its `media.role` is `music`, or when its process or an ancestor owns an MPRIS player whose `PlaybackStatus` is `Playing`. Players are read with `busctl` from the Mothership app bus that launched apps use (the user bus only when there is none), and only when an untagged stream is playing; without busctl or a bus only the tag counts. Every other playing stream is comms. A Node with both shows the zone and the bow arcs; each kind is muted only when all its streams are. |
| Bass | Panel → PulseAudio | While the fleet is shown, monitor one audible music stream per Node (`parec --monitor-stream`, 8 kHz mono, lowest sink-input index) and reduce each 16 ms hop to sub-bass (40–90 Hz), a kick onset (a sharp jump in low-end power over its recent average) and 16 bands from 50 Hz to 3.2 kHz, relative to the track's own loudness. Audio stays in memory and is never stored. Stop each capture when its stream ends, is muted or the user leaves Home. Without parec or the stream, or after 300 ms without levels, the zone uses a procedural beat (104–120 BPM and a phase per Node). Every level is multiplied by the approved maximum intensity (1.6) and clipped. |
| Fan | Panel | Paint 13 spectrum bars fanned ±60° behind the stern, turning with the hull: the middle bar shows the lowest band and the outer bars the highest, each 2–17 logical px long at 1.3× hull scale from just outside the hull, thinner toward the edges, pale cyan above 75%. Bars use the existing 16-band levels and envelopes (fast rise, slow fall). Each kick sends one thin circular wave out from the hull (about 0.85 s, fading). Its own layer sits above the radar and under Mothership, routes, notices, ships, tags and compartments. It keeps 3 px clear of its Node's tag, adds no hit target and clips to the Home frame. There is no zone tint, dashed edge, echo or tick halo. |
| Plume | Panel | Behind the Node's engine, under the hull, a tapered cyan plume is 3–22 px long with sub-bass (fast attack, about 120 ms release); it has no chevrons. Each kick flashes a bright core that fades in about 100 ms. It turns with the hull; custom Node SVGs have none. |
| Waves | Panel | Each kick sends one thin circular wave from the hull out to about 0.9 of the 52 px zone radius in 0.85 s; a stronger kick is thicker and reaches further. It fades in as it leaves the hull and fades out, with no echo. No kick, no wave. At most six are in flight. |
| Halo | Panel | 32 radial ticks from 17 px around the hull show the 16 bands as a VU meter: low bands at the stern, high at the bow, mirrored left and right, turning with the hull. Each tick rises at once, falls at about 1.6 per second, and a small peak dot falls more slowly. |
| Music states | Panel | Muted: no fan, waves or plume, and a short strike across the stern. Paused or stopped: the fan goes with the next sample. Motion Off or focus loss: a still fan at fixed levels and a short still plume, no waves. Hidden during the radar, Arcade and Connect relay. The tick runs only while a music Node plays and Home is visible. |
| Combine | Panel | Badge, comms and cloak can co-exist. Selection and focus treatment stay on top. Hide comms arcs during the radar, Arcade and Connect relay, like Node Detail. |
| Detail | Panel | Node Detail adds **Loadout · N apps** from [the loadout](launch-node-loadout.md) and **Today · 1h 42m** from [the Mission Log](review-mission-log.md), only when present. Keep the card's “no dummy fields” rule. |

### F-SHIP-1

Play audio in Ops and return Home: Ops shows animated arcs and no other
Node does. Mute Ops from Node Volume: arcs are struck through. Stop
playback: arcs disappear within one second. Set Motion Off: arcs are
static. Leave Home and confirm with `pactl` client listing that the
subscription has ended. Return Home and resize the viewport. The arcs
stay attached to the bow and status changes leave the ships in place.

### F-SHIP-2

Enable Silent running on Research and return Home over a light and a dark
wallpaper: the cloaked hull is distinct from idle but the label reads at
the same contrast. Select Research: the selected outline and route are
unchanged. Receive a notice in Research: the badge shows on the cloaked ship.

Turn Silent running on in Research and off in Ops, leave a notice unread in
Ops, then return Home. After the radar, one cyan packet flies to Research
and it cloaks on arrival, then one to Ops and it decloaks, then the cyan
notice pulse returns from Ops. Toggle Review on and off before returning Home: no
packet. With Home visible, select Research and click the crescent in its
Detail card: the button lights at once and a packet flies to Research,
which decloaks on arrival. Click twice quickly: two packets fly and the
ship ends on the saved state. Repeat with Motion Off and with Research panned out of view: both
ships show the saved state at once. Leave Home mid-flight and return: no
packet replays and the ships show the saved state.

### F-SHIP-3

Give Ops a loadout and one minute of time today: Detail shows both rows.
A Node with neither shows neither row.

## Proposed contract changes

- [Home fleet visual invariants](../system/center-map-ui.md#visual-invariants)
  gain two marker states. The current rule “no idle ring or glow” still
  holds; comms is an activity state and cloak changes stroke and plane
  opacity only. The fleet marker sheet needs an approved addendum.

### F-SHIP-4

Play music in Studio and return Home: Studio shows the zone, waves and
halo; no comms arcs. Start a call in Ops: Ops keeps the arcs. Put Studio in
a call too: it shows both. Pan Ops to the zone edge: Ops and its label stay
readable and a click on Ops still selects it; a click inside the zone on
blank space still pans. Zoom in and out: the zone scales with the icon and
the Studio label stays clear. Mute, pause, Motion Off, close and reopen the
Home: each state matches the Music states step and no subscription or
`parec` capture remains after close. Repeat with a player that sets no
`media.role` (a browser tab with MPRIS) to prove the bus fallback. Play a
track with a steady kick, then a quiet ambient one: the plume pumps and a
wave leaves on each kick of the first; the second shows little plume and
few or no waves. Lower the player volume: the zone keeps the same motion. With motion, the steady-kick Node cruises visibly faster than the
others and surges on each kick, up to three times its cruise; the ambient
one is only a little faster. Select it: it still brakes to a stop. Mute
it: it returns to its normal cruise.
