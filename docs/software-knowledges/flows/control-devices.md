# Control devices from the Systems board

**Status:** design approved by the owner 2026-11-27 (with the projector unfold, signal beam and radar scan, and a Systems glyph instead of the speaker); implemented the same day in candidate `build-5P0nY5Vw`, awaiting native acceptance. The Home map devices (sonar scan, Nearby bubbles, paired planets; [preview](../system/bluetooth-map-preview.html)) were approved by the owner 2026-11-28 (the sonar replaced the first fan design the same day; the planet motion and the pulse-only link followed the same day) and await native acceptance.
Supports [Control sound and Bluetooth devices from the shell](../goals/control-system-from-panel.md#control-sound-and-bluetooth-devices-from-the-shell).
Original design: [Systems preview](../system/systems-preview.html). The
transition below supersedes the preview's projector storyboard.

The Panel owns the Systems board and talks to the device services
directly, like [Node Volume](../system/home-panel.md#node-volume). desktopd
and the WM take no part: device state is machine state, not Node state,
and nothing here changes membership, focus or the view.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Open | Panel | The Home dock **Audio** button becomes **Systems**, drawn with the Systems glyph (three control tracks with knobs at different levels) instead of the speaker, and opens an analog glass board above it, styled like the [Notices board](show-notifications.md#reading). The button keeps the cyan latched edge while the board is open. **D** on focused Home opens it too. Slash `systems` opens it on the last module, `systems sound` and `systems bluetooth` on that module, `systems scan` opens Bluetooth and starts a scan, and `systems mute` toggles the default output's mute without opening it. The board is Mothership scope: devices are machine-wide, wider than any Node, so nothing in a Node opens it. Node Slash has no `systems` module, Node Volume keeps only its per-app rows, and entering a Node closes an open board. Esc, the close button, a click outside or a view change closes it. It replaces the Notices board, Mission Log and System Tray while open. |
| Unfold | Panel | With animations on, the board unfolds sideways from the Systems button in 120 ms using an ease-out clip. Progress follows elapsed time and the board contents stay cached during the transition. Row highlights start settled. Closing reverses the clip in 140 ms. Input works from the first frame and is released at the start of a close. Esc mid-unfold closes from the current state. With animations off it opens and closes at once. |
| Layout | Panel | A module rail on the left (**Sound**, **Bluetooth**), each with a one-line status. The module content is on the right. **Tab** changes module; **W / S** move between rows; **A / D** adjust the focused level by 5%; **Enter** chooses or acts; **Space** toggles mute or power. Pointer works on every control. The board remembers the last module for the session. |
| Sound | Panel → PulseAudio | List sinks and sources with `pactl --format=json` (with `info` for the defaults). **Output** lists each sink by description with its kind (Built-in, Bluetooth, HDMI, USB). Choosing one runs `set-default-sink`; streams that follow the default move with it. Below it, one level (0–100%, no boost) and a mute button. **Input** does the same for sources, hiding monitor sources. Values update only from the server's next report. |
| Beam | Panel | A thin cyan beam runs from a small Mothership mark beside **Output** down a left gutter into the active output's row, with one 45° bend; a second beam runs from the active microphone into the mark beside **Input**. Choosing another device draws a dashed beam to it and shows **Switching…** while the old beam dims to 30%. When `pactl` reports the new default, the new beam turns solid and, with animations on, one bright head runs along it in 200 ms; the old beam goes. A failure retracts the dashed beam and shows the error on the row. A muted device dims its beam to 30%. No idle animation. |
| Dock | Panel | The Systems button adds a small struck speaker at its lower right while the default output is muted and a small struck microphone at its lower left while the default input is muted. To keep these current, one `pactl subscribe` runs for the session and samples only on sink, source, server or card events, coalesced for 120 ms; stream (sink-input) events are ignored, so playback costs nothing. It restarts with back-off when the sound server restarts. |
| Bluetooth | Panel → BlueZ | The Panel watches `org.bluez` on the system bus with GDBus. A **Power** Off / On control sets `Adapter1.Powered`. **Paired** lists devices with an icon by class, name and status (**Connected · 80%** from `Battery1`, **Not connected**, **Connecting…**) and one action: Connect or Disconnect. **Scan** starts discovery for 30 s. The scan continues when the board closes, and reopening shows the remaining time and results. **Stop**, turning Bluetooth off, or starting to pair ends the scan early. The board shows **Nearby** as a radar: a 150° fan with the Mothership mark at its apex, Near and Far rings, and each unpaired device placed by its `Device1.RSSI` (stronger is closer; angle is stable per device, not a direction). A sweep line turns only while discovery runs. Named devices show name and kind; **W / S** step through them strongest first and **Enter** pairs the focused one. Unnamed devices are faint dots, counted and not selectable. A device without RSSI sits on the outer ring. A device's **Forget** sits behind its row's second press of Backspace. |
| Map scan | Panel | While the Panel's own discovery runs, the Home map shows it too; see [Bluetooth on the map](../system/center-map-ui.md#bluetooth-devices). Every 2.4 s Mothership sends a sonar ping: a thin ring that runs out across the whole frame at 360 logical px/s, fading with distance, with a short flash ring on the hull as it leaves. Four still transponder ticks mark the hull while the scan runs; Mothership keeps roaming and each ring is centred where it was sent from. The ticks fade in 120 ms and out in 140 ms when the scan ends; rings already out finish their run. Each device BlueZ reports with a signal (up to 12 named and 8 unnamed, strongest first) gets a random free spot in the frame, and its bubble pops up there when the next ring reaches it, then stays still. A device that must show before a ring arrives (one being paired, or the scan ending) gets a probe pulse from Mothership instead. Stronger signal draws a larger, denser bubble. A named bubble carries its class glyph and a purple tag with its name; an unnamed one is a small empty bubble. A pairing bubble's rim turns dashed and rotates. When the scan ends, the unpaired bubbles burst one after another; the board keeps its list. |
| Map planets | Panel | Connected paired devices appear as planets on the Home map. Disconnected paired devices appear during a Bluetooth scan. Each planet has a dark steel disc lit from the upper left, a thin cyan rim, its class glyph, a purple tag with its name and a battery compartment, and a tilted orbit ring whose lit length is the `Battery1` level (amber at 20% or less, an even dim ring without a level). A device paired from a bubble turns into a planet in place in 0.45 s. A newly shown planet appears at a random free spot; when connected it fades in, runs its battery arc and then receives the landing pulse. The spot is kept by device path for the Panel session while it stays free. A connected planet holds still (owner-approved 2026-11-30: no turning surface and no moon). A bright head runs between it and Mothership at a fixed speed on a dotted link that shows only while the pulse runs, and only on an event: out to the device on connect and when it becomes the default audio output, back to Mothership when its battery level changes. Connecting also fades the planet in and runs its battery arc from empty; crossing to 20% or less turns the arc amber and sends one amber ring out. A landing pulse kicks the planet on a damped spring with a small wave; sending one back squeezes it. Disconnecting ends the pulses at once. Outside a scan a disconnected planet leaves. |
| Pair | Panel ↔ BlueZ | During a pairing the Panel registers a `DisplayYesNo` agent. A passkey or confirmation request shows the code inline: **Confirm 482 913 shows on JBL Flip 6**, with Reject and Confirm. A PIN entry request offers a field. Closing the board or 30 s without an answer rejects. Only the requested device is accepted. |
| Notify | Panel → Notices | While Bluetooth stays On, a paired device that connects or disconnects posts one Mothership · System notice: **Bluetooth connected** with the device name and, if `Battery1` reports it, the level (**WH-1000XM4 · 80%**), or **Bluetooth disconnected** with the name. A device connected by a new pairing counts. The first BlueZ report, turning Bluetooth on or off, a lost `bluetoothd` and **Forget** post nothing. The toast follows the [Show toasts](show-notifications.md#reading) setting for Home. |
| Settle | Panel | A connected audio device appears in **Output** and **Input** after the server reports it. The board never changes the default itself; the sound server's own policy may. Errors show on the row that caused them (**Could not connect: device not reachable**) until the next action. |

Failure and recovery: without `pactl` or a PulseAudio-compatible server
the Sound module reads **Sound unavailable: no PulseAudio-compatible
server or pactl** and the dock button still opens the board. Without
`bluetoothd` or an adapter, Bluetooth reads **No Bluetooth adapter**.
An rfkill block reads **Bluetooth is blocked by the system (airplane
mode or a hardware switch)** with no Power control. A system bus policy
refusal is shown as returned. Closing the board cancels pairing and
leaves the session watch and any running scan active.

### F-DEV-1

Open Systems from the Home dock. Choose an HDMI output while a video plays:
the sound moves, and the row is marked only after `pactl` reports it.
Press D on Home: the board unfolds from the Systems button and
opens on Sound. Check that the opening and closing clips have clean edges,
with no bright line crossing the board. With animations off it appears at
once. Lower the level with A to
40%, mute with Space: the dock button shows the struck speaker mark. Choose another microphone and mute it: the dock shows
the microphone mark. Connect to Ops with the board open: it closes. In
Ops, Slash shows no `systems` module and Node Volume has no Output row.

### F-DEV-2

With Bluetooth Off, turn it On: the paired list appears. Connect a paired
headset: **Connecting…** then **Connected · 80%**, and it appears in
Output. Choose it if the server did not already: the video plays through it.
Disconnect it: playback returns to the next sink chosen by the server.
During the switch the dashed beam and **Switching…** show until `pactl`
reports the default; then the beam is solid and nothing keeps animating.
Scan: the radar sweeps, and a speaker moved closer to the adapter moves
toward Near. When the scan ends the sweep stops and the dots stay. Focus
the speaker with W / S and press Enter on one that shows a code: Confirm pairs it;
Reject or closing the board leaves it unpaired.
On Home, switch the paired headset off and on again: a **Bluetooth
disconnected** then a **Bluetooth connected** notice appear under
Mothership · System, each once. Turn Bluetooth Off and On: no notice for
the drop; the reconnect after power-on posts one.

### F-DEV-3

Stop `bluetoothd`: the module reads **No Bluetooth adapter** and Sound
still works. Block the radio with rfkill: the blocked message replaces the
Power control. Remove `pactl` from PATH: Sound shows the unavailable
message and Bluetooth still works. With no other client scanning, start
a scan and close the board. Check `bluetoothctl show` while discovery is
active and again after 30 s from the original start. Reopen Systems during
a second scan, check the remaining time, and use **Stop** to end it early.

### F-DEV-4

With motion on and a headset and a mouse connected, open Home: both
are still planets with their glyphs, tags and battery rings. Connecting
one sends a pulse out on a dotted link that shows only during the pulse;
the planet bounces with a small wave when it lands. Nothing moves between
events. The roaming ships steer around the planets.
Open Systems and Scan: still transponder ticks mark Mothership and a sonar
ring leaves it every 2.4 s; each bubble pops up at a free spot clear of
ships, labels and the board just as a ring reaches it. Close Systems
during the scan and check that sonar and discovery continue on Home. Reopen
the board and pair a speaker: its bubble's
rim rotates, then the bubble becomes a planet in place. It gets a pulse when connected.
Let the scan end: the ticks fade, the last rings run out, the bubbles burst
and disconnected paired planets leave. Disconnect the mouse outside a scan:
the pulses end and its planet leaves. Start another scan to show its planet
again, then reconnect it. It turns at the same spot and the pulses return. Enter a Node and return: the
planets are where they were. Unfocus Home: everything freezes. With
Motion Off: three still rings show the scan, bubbles and planets
appear and leave at once, planets stand still and no pulse runs. Stop `bluetoothd`: the
planets go.

### F-DEV-5

The owner approved the [planet detail card](../system/center-map-ui.md#bluetooth-planet-detail)
on 2026-11-28. It opens the paired device actions from Home.

| Given | When | Then |
| --- | --- | --- |
| A paired planet is visible | Click its body or name, or use Tab to focus it and Enter to open it | Panel opens the device card and keeps Home active. Selecting another planet or ship replaces the card. Escape, the close button, clicking empty space or leaving Home closes it. A drag or a Nearby bubble leaves selection alone. |
| The card shows a connected device | Choose **Disconnect** | Panel requests the change from BlueZ and shows **Disconnecting…**. Both device actions wait while the request is pending. On BlueZ confirmation the link disappears. During a scan the card stays open and shows **Connect**. Outside a scan the card closes and the planet leaves. Systems keeps the paired device available for reconnecting. |
| The card shows a paired device | Choose **Forget…** | The confirmation names the device and says it must be paired again to reconnect. **Cancel** has initial focus and Escape cancels. Confirming **Forget device** requests removal and shows **Forgetting…**. Once BlueZ reports it is no longer paired, the card closes and the planet leaves. If seen during discovery, the unpaired device can appear as a Nearby bubble. |
| BlueZ rejects an action or the device is out of reach | Wait for the result | The card shows an error beside the actions, keeps the last reported device state, and enables retry. If pairing is removed elsewhere or Bluetooth becomes unavailable, close the card and remove the planet. |

Panel uses its existing BlueZ connection and paired-device actions from
Home. The device card starts no discovery or pairing. If BlueZ accepts a
request but does not report the new state within 3 seconds of replying,
Panel shows an error and re-enables the actions.

## Contract

- Home dock: the Audio button becomes **Systems** with its own glyph and
  no longer posts the `wpctl` output notice; Home keyboard guide gains
  **D**; Slash gains `systems` with `sound`, `bluetooth`, `scan` and `mute`.
- Scope: Home only. A Node has no entry point; Node Volume is unchanged.
- Panel: a GDBus client of `org.bluez` on the system bus. The Systems
  board owns pairing. The session-wide object watch serves the board and
  the Home map. Discovery and paired-device actions continue when the
  board closes.
- Motion: the board unfold, audio signal beam head and radar sweep follow the
  GTK animation setting and stop when settled; no idle redraw. The map sonar,
  bubbles, planets and pulses follow the Fleet motion setting and freeze
  with the roaming fleet.

## Decisions

- Device connects the user did not start post no notice. Since
  2026-11-28 a passive BlueZ watch runs for the Panel session (owner
  request: connected devices stay visible on Home); it starts no
  discovery and registers no agent.
- A newly connected headset becomes the output only by the sound
  server's own policy; the board never switches it.
- This slice is Sound and Bluetooth. Network (Wi-Fi), Display brightness
  and Power would be later modules on the same rail, each with its own
  Goal.
- Clicking a paired row, the adapter row or a level row only focuses
  it; its buttons act. A pending switch that `pactl` does not confirm
  within 3 s shows **Could not switch output** on that row.
