# Use Now Playing in the Panel

**Status:** Implemented in the GTK Panel. Verified in isolated nested
Wayland at 100% and 150% scale with MPRIS players and PCM playback. The
candidate also passed native headless startup and exit. Physical TTY
acceptance remains open. See the [Goal](../goals/control-media-playback.md)
and [expanded-player design](../system/media-player-preview.html).

The analog tray on Home and in a Node shows the selected player for the
session. Panel owns selection and presentation. Media apps own their playback state and report
supported actions over MPRIS on the Mothership application bus. A playback
request takes effect in the app. The board reads its reported state.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Fit | Panel | Put the media readout at the right end of the recessed tray, alongside Home telemetry or Node thumbnails. Show artwork, track, app, state, progress, and inline play or pause. Reuse the [rail geometry](../system/home-panel.md#geometry). As space runs out, reduce the readout to icon controls and then to the opener. The smallest Home tray may display only the opener. A wide Node tray fits the full horizontal player with artwork, transport, seek, time, spectrum, and source controls. Keep the usual preview and telemetry minimums for the full layout. A crowded Node uses the compact strip and its existing preview overflow rule. |
| Open | Panel | Selecting the readout opens the board for seeking, skipping, and switching players. Anchor it 16 logical px above the rail and center it over the media readout when space permits, shifting it inward to retain output clearance. The board rises and fades in over 165 ms. Close releases input at once and fades the board back toward the tray. |
| Visualize | Panel | The expanded player shows 24 logarithmic frequency bands from 50 Hz to 3.2 kHz with falling peak marks. Draw the bands as fine columns above the scrubber on the same glass surface as the track and artwork. Animate only while the board or full Node player is visible and the selected app is playing, then let the bars settle on pause. Use a still display and immediate open and close with reduced motion. A native spectrum needs audio levels attributable to the selected app. Leave the meter quiet when those are unavailable. |
| Select | Panel | Show each available player by name. Initially prefer a playing source. Preserve an explicit selection while that source exists. On exit, select another available source. When no app has media, dismiss the board, hide the media strip, and return the space to telemetry or window previews. A player registered with no track does not take space. |
| Control | Panel → selected app | Send only supported play, pause, previous, next, or seek requests to the selected app. Resolve the target at activation and keep the seek tied to the track shown when seeking started. If that target disappears, discard the action and refresh the board. |
| Update | App → Panel | Refresh metadata and controls as the source reports changes. Use a disc placeholder when artwork is unavailable. Replace the scrubber with a status line when seeking is unavailable. On a failed request, keep the last confirmed state and show a short message in the board. |
| Dismiss | Panel | The tray opener, Close, Escape, a click outside, or a view change dismisses the board. Escape and Close return to the tray opener for keyboard users. Release the popup input region so the desktop can receive input again. |

## F-MEDIA-1

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| Home and a Node at the same output size | Open the board, dismiss it by Escape, then repeat with an outside click and a view change | The analog tray shows playback and offers direct play or pause when it fits. The board clears the rail. The existing wing controls and rail bounds match before and after. Escape returns to the tray opener. | G-MEDIA-1 |

## F-MEDIA-2

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| A music app and a browser expose players | Switch to the music app, pause, resume, skip, and seek | The board identifies the selected app and its track. Only that app receives requests and the board shows the reported result. | G-MEDIA-2 |

## F-MEDIA-3

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| A source lacks cover art or seeking, and another source is available | Select the limited source, close it, then close the last source | The artwork placeholder and supported controls stay readable. The selection falls back on exit. The board and strip disappear when no app has media. | G-MEDIA-3 |

## F-MEDIA-4

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| Now Playing is showing a source with levels | Pause, resume, close, reopen, and repeat with reduced motion | Only visible spectrum widgets paint while playing. Peaks settle on pause. Closing the board stops capture unless the full Node player is still visible. Reduced motion keeps a still spectrum. | G-MEDIA-4 |

The web design uses sample tracks and levels. The native Panel uses the
selected session player's MPRIS properties and app-scoped audio levels.

## F-MEDIA-5

| Given | When | Then | Covers |
| --- | --- | --- | --- |
| A Node shows window previews and a player has media | Widen the output, use transport and seeking in the tray, then narrow the output | A full player fits alongside the window previews when there is room. Narrowing returns to the compact strip. The dock and windows retain their resting bounds. | G-MEDIA-5 |
