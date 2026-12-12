# Use Now Playing in the Panel

**Status:** Implemented in the GTK Panel. Verified in isolated nested
Wayland at 100% and 150% scale with MPRIS players and PCM playback. The
candidate also passed native headless startup and exit. Physical TTY
acceptance remains open. See the [Goal](../goals/control-system-from-panel.md#control-media-playback-from-the-panel)
and [expanded-player design](../system/media-player-preview.html). The
[frame media deck](../system/window-frame.md#media-deck) was approved by the
owner on 2026-12-11 and implemented the same day; native session acceptance
remains open.

The Home analog tray shows the selected player for the session. A Node's
tray offers only sources owned by that Node. Source windows keep their
membership and playback when the view changes. Panel owns selection and presentation. Media apps own their playback state and report
supported actions over MPRIS on the Mothership application bus. A playback
request takes effect in the app. The board reads its reported state.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Fit | Panel | Attach media at the right end of the analog tray and extend the [rail](../system/home-panel.md#now-playing) within the output. Add the full transport, elapsed and total time, the background spectrum and the lower-edge seek strip when there is room. Compact first on smaller outputs to leave room for telemetry and Node previews. |
| Open | Panel | Selecting the readout opens the board for seeking, skipping, and switching players. Anchor it 16 logical px above the rail and center it over the media readout when space permits, shifting it inward to retain output clearance. The board rises and fades in over 165 ms. Close releases input at once and fades the board back toward the tray. |
| Visualize | Panel | The expanded player shows 24 logarithmic frequency bands from 50 Hz to 3.2 kHz with falling peak marks. Draw the bands as fine columns above the scrubber on the same glass surface as the track and artwork. The full tray paints the same bands faintly behind its glass. It shows bass with the [music zone](../system/center-map-ui.md) detector: the 40–90 Hz level lights the floor of the glass, rising at once and falling over about 0.6 s, and each kick lifts the bars for about 0.35 s. Animate only at the GTK frame clock while the board or full tray player is visible and the selected app is playing, then let the bars settle on pause. Use a still display and immediate open and close with reduced motion. A native spectrum needs audio levels attributable to the selected app. Leave the meter quiet when those are unavailable. |
| Select | Panel | Use the MPRIS owner's process and the [Node Volume ownership rule](../system/home-panel.md#node-volume) to scope players to a Node. Shared or unidentifiable players are available on Home. Offer a chooser when several players are available in the active view. Prefer a playing source and remember the Home selection when visiting a Node. An owned player with a paused track stays available for resume. If the active view has no eligible media, dismiss the board, hide the strip, and return the rail to its base width. |
| Control | Panel → selected app | Send only supported play, pause, previous, next, or seek requests to the selected app. Resolve the target at activation and keep the seek tied to the track shown when seeking started. If that target disappears, discard the action and refresh the board. |
| Update | App → Panel | Refresh metadata and controls as the source reports changes. Use a disc placeholder when artwork is unavailable. Replace the scrubber with a status line when seeking is unavailable. On a failed request, keep the last confirmed state and show a short message in the board. |
| Frame deck | Panel → WM | Show the player in its window's [media deck](../system/window-frame.md#media-deck) while it plays or is paused. Give the deck to the nearest window-owning process of the MPRIS owner, and to that process's most recently focused window. While the keyboard-focused window shows a deck, hide Now Playing and return the rail to its base width; media keys control that deck's player. Show Now Playing again when focus leaves. Meter the focused deck's source, otherwise the tray's selection. The deck tints with its artwork, glows with the bass, scrubs from its seek line and steps its app's volume with the wheel. **Meta + .** and **Meta + [ ]** control the focused deck; the keyboard's media keys control it too, or the tray's selection when no deck has focus. |
| Dismiss | Panel | The tray opener, Close, Escape, a click outside, or a view change dismisses the board. Escape and Close return to the tray opener for keyboard users. Release the popup input region so the desktop can receive input again. |

## F-MEDIA-1

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| Home and the Node playing media at the same output size | Open the board, dismiss it by Escape, then repeat with an outside click and a view change | The analog tray shows playback and offers direct play or pause when it fits. The board clears the rail. Opening the board keeps the wing controls and rail bounds fixed. Escape returns to the tray opener. | G-PANEL-MEDIA-1 |

## F-MEDIA-2

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| A music app and a browser expose players | Switch to the music app, pause, resume, skip, and seek | The board identifies the selected app and its track. Only that app receives requests and the board shows the reported result. | G-PANEL-MEDIA-2 |

## F-MEDIA-3

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| A source lacks cover art or seeking, and another source is available | Select the limited source, close it, then close the last source | The artwork placeholder and supported controls stay readable. The selection falls back on exit. The board and strip disappear when no app has media. | G-PANEL-MEDIA-3 |

## F-MEDIA-4

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| Now Playing is showing a source with levels | Pause, resume, close, reopen, and repeat with reduced motion | Only visible spectrum widgets paint while playing. Peaks settle on pause. Closing the board stops capture unless the full tray player is still visible. Reduced motion keeps a still spectrum. | G-PANEL-MEDIA-4 |
| The full tray plays a track with a steady kick | Watch the tray, then pause | The floor of the glass lights with the sub-bass and the bars lift on each kick. Both settle on pause. | G-PANEL-MEDIA-4 |

## F-MEDIA-6

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| A music app plays in a Flow Node beside a terminal | Focus the music app, pause, play, skip and seek from its frame, then focus the terminal | The music frame shows the deck with its track, and its app shrinks once when the deck appears. Pausing keeps the deck and the app size. Now Playing hides while the music app has focus and returns when the terminal takes focus. Only the music app receives the requests. | G-PANEL-MEDIA-6 |
| A browser with two windows plays in one of them | Focus the other browser window, then stop playback | The deck follows the most recently focused browser window. Stopping removes the deck and the app returns to its full height. | G-PANEL-MEDIA-6 |
| A music app with artwork plays in a focused frame | Hover and drag the seek line, scroll over the deck, press Meta + ., Meta + ] and the keyboard's play key, then focus a terminal and press the play key | The glass takes the artwork's colour and its floor glows with the bass. The chip shows the target time and the release seeks once. Each notch changes only that app's volume by 5% and shows it in the time readout. The Meta chords and the play key act on the deck and light its key. With the terminal focused, the play key controls the tray's selection and Meta + . reaches the terminal. | G-PANEL-MEDIA-6 |

The web design uses sample tracks and levels. The native Panel uses the
selected session player's MPRIS properties and app-scoped audio levels.

## F-MEDIA-5

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| A source window is playing in a Node | Enter the source Node, visit another Node, and return to Home | Home and the source Node show Now Playing. The source Node keeps its window previews alongside the player. The other Node uses its base rail. Playback continues and the source window stays in its Node. | G-PANEL-MEDIA-5 |
| The current Node has a playing source | Move the source window to another Node without pausing | The first Node returns to its base rail. The receiving Node shows Now Playing when entered. Home still offers the session player. | G-PANEL-MEDIA-5 |
