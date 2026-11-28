# Home fleet visual references

These are the original approved visual files. They inform appearance; the
[current Home fleet UI spec](../center-map-ui.md) owns behavior and any later
overrides. Do not use runtime screenshots as concept source.

| Original | Use it for |
| --- | --- |
| [Node Detail concept](mothership-node-quick-profile-rotated.png) | Card geometry: opaque navy, two chamfered contours with solid corners and dashed straights, restrained typography, icon-only spacecraft Connect. |
| [Native GTK Detail preview](mothership-node-detail-gtk-preview.png) | Toolkit study for the card surface, padding, stroke rhythm, type, and spacecraft action. It uses dummy data, not the native app state. |
| [Detail and minimap preview](mothership-gtk-detail-minimap-preview.png) | Historical composition. The current Home frame omits the minimap. |
| [Fleet markers](Mothership-fleet-markers-draft.png) | Current top-down broad dual-engine Mothership and narrower single-engine Node. No idle rim. Use the separate storyboard for relay glyphs. |
| [Fleet arcade Q/E draft](Mothership-Fleet-Arcade-QE-draft.png) | Embedded arcade visual: bronze enemy formation, three cyan ships, dual wing shots and single violet center plasma. Illustrative callouts are excluded. |
| [Space Ops arcade draft](Mothership-Space-Ops-draft.png) | Current arcade art and orientation: suited animal faces, entry chevrons on all four edges and reticle. The target profile, movement arrow and fake counters are concept annotations. |
| [Connect relay storyboard](Mothership-Node-Display-Relay.gif) | Signal and monitor glyphs and the solid route returning after acknowledgment. Its original Mothership icon is superseded by the fleet sheet. |

Use the originals for comparison, not for fixture data. Agent, bell and audio
badges, fake stats and the illustrated app contents are not live features. Node Detail uses real desktopd data on explicit selection.

## Reviewer checklist

Record candidate, renderer, logical dimensions, output scale, wallpaper
and motion setting. Compare a full native capture and a readable Detail
crop with the references above.

| Exercise | Expected result |
| --- | --- |
| Start on Home and return from a Node | One pair of 45° frame contours, wallpaper visible, 16 logical px above the dock. The first-entry radar hands off once. Return shows the settled fleet. |
| Resize with several ships, including an unnumbered Node and a long name | Every ship stays inside the frame. The same hull and visible name select that Node at both 100% and 150%. |
| Drag and scroll in empty space and over a hull | The fleet stays in place. A drag ending on a ship does not select it. |
| Select, Connect and Disconnect | One opaque Detail card opens, the dashed route stops short of both hulls, and Connect waits for WM acknowledgement. Return restores selection. |
| Select a Bluetooth planet and use its actions | The card clears the planet and Home guide. Both actions wait for BlueZ. Outside a scan, disconnect removes the planet and closes its card. Forget starts on Cancel and removes the planet after confirmation from BlueZ. Check the [device flow](../../flows/control-devices.md#f-dev-5) at 100% and 150%. |
| Start and finish a Bluetooth or Wi-Fi scan | Connected markers remain. Disconnected paired planets and saved beacons appear during their radio's scan, leave when it ends, and clear any open card and keyboard focus. |
| Pin windows in two Nodes, select a ship and resize | Tiles stay by their ships and clear of Detail, fleet labels, the guide and the frame. The small tile cuts are 45° and the amber pin stripes stay inset. Compare the full Home fleet and matching crops at 100% and 150%. Follow [the pin acceptance flow](../../flows/pin-comms-window.md#f-pin-3). |
| Open Slash, Settings and arcade | Each owns its keys. Dismissal restores Home. The arcade keeps its own movement and aim within the playfield. |
| Inspect activity and glass | Live status, custom icons, motion settings, the relay and both radar backends follow the [visual contract](../center-map-ui.md#visual-invariants). Check actual frames for each effect under review. |

Original byte checksumsOriginal byte checksums (SHA-256):

- `Mothership-Space-Ops-draft.png`: `d9948b2687aba672645264df3b34f08a591164698e4549a826f53bee0924ef12`
- `Mothership-Fleet-Arcade-QE-draft.png`: `2e9bc185f46cd9ffd28ccdb5fa7743b8c47133bb78e4722b318fbda905a36275`
- `Mothership-fleet-markers-draft.png`: `56b762fa89faf16be82e238be03bab7f45a33f93c37dfe6d20758d91ac13347c`

- `mothership-node-quick-profile-rotated.png`: `d93d9d080c82b9db6ae771c3a846befe020d2cb39f992c999364c4dda0e78d75`
- `mothership-gtk-detail-minimap-preview.png`: `cd867252d12bdd4ad064b3fffc5f4f816a80c6e767740031f4b5adfab847c54c`
- `Mothership-Node-Display-Relay.gif`: `8d53892ad47bc31118261e945d37338216432d1e42b75363cbb540a514f3aece`
- `mothership-node-detail-gtk-preview.png`: `2f22cd3f654c369a6afd1b8f7b792d56a784eccdf1e889418740b5a54ad79a06`
