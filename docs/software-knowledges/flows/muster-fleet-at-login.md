# Muster the fleet at login

**Status:** approved by the owner 2026-12-02 (**Ask** by default) and
implemented the same day, awaiting native acceptance. Not yet built: the
dashed route from the Mothership to a Node being mustered, the Mission Log
entry, and returning a Node to its station (stations are not built; every
Node returns to the Bridge).
Supports [Bring the fleet back at login](../goals/work-in-nodes.md#bring-the-fleet-back-at-login).
Design: [Main desktop gaps preview, Muster](../system/main-desktop-gaps-preview.html#muster).

Trigger and preconditions: a Mothership session (native or nested) runs
named Nodes; later a new session starts and a muster roll exists.
Participants and outcome: the Panel keeps the roll from facts it already
has (the desktopd snapshot, the entries it launched or resolves for a
loadout, each Node's acknowledged layout) and the window order and Flow
sizes the WM reports. It offers the **Muster roll** board, runs the
launches and asks the WM to restore sizes; desktopd presets the layout of
a hidden Node. The fleet comes back as far as the apps allow.
Local transaction or state change: the Panel commits the roll atomically to
`$XDG_STATE_HOME/mothership-wm/muster.json` (`0600`, directory `0700`) when
it changed, checked every 10 s, and once more when the session ends (then
marked as ended normally). Mustering creates no new Node records; it
relaunches into existing named Nodes.
Failure and recovery: a corrupt or newer-version roll is set aside as
`muster.json.bad` and named once in a System notice; the session starts as
today. A Node deleted since the roll was written is skipped. **Later**,
**Esc** or leaving Home keeps the roll for the next login.

| Step | Executor | Operation and outcome |
| --- | --- | --- |
| Record | Panel | Every 10 s: for each named Node with mapped members, the desktop entry ID of each relaunchable member (the [loadout Resolve](launch-node-loadout.md) rule) in the Node's layout order, then open order, at most eight; the Node's last acknowledged layout this session (or the layout Muster preset); each member's Flow size; the shown Node; and the WM session ID, so a replaced Panel in the same session does not offer it again. Members that cannot be relaunched are counted, not stored. Until the offer is answered, Nodes of the earlier roll that this session has not given members are carried over. |
| Sizes | WM → Panel | `layout_query` (map-pointer v44) returns one `layout_row` per window: its order in its Node and its Flow size including the frame (a size waiting to be applied counts). Titles and pixels stay out. |
| Offer | Panel | At the first acknowledged Home of a session with **Muster at login: Ask**, the **Muster roll** board opens at the top left of the fleet frame and the fleet keeps clear of it, as it does of Comms. Its subtitle names when the roll was recorded and whether that session ended normally. One row per Node that still exists: check box, ship, name, **BRIDGE** and the layout it returns to (**Flow**, **Flow ↕**, **Stage**…), two-letter app chips and the app count. Every Node in the roll without members is a **ghost ship** on the map (a faint hull with a dashed contour: ink on Atlas, the focus colour on Classic) with an **N apps** tag compartment. **W / S** move, **Space** leaves a Node out, **Enter** or **Muster** starts, **Esc** or **Later** closes it; Slash `muster` reopens it in this session until it is answered. **At login** on the board sets **Ask**, **Always** (muster without the board) or **Off** (delete the roll now and record nothing). |
| Launch | Panel → desktopd → launcher | Nodes muster in roll order, the previously shown Node first, at most two at a time. For a hidden Node, `node.layout` first presets its recorded layout. The entries not already open in the Node launch with the [loadout Launch](launch-node-loadout.md) pacing and launch marker. The board rows read **Queued**, **Launching 1/2**, then **Ready** or **2 of 3 · 1 missing**; the ship's tag reads **Queued** or **1/2** and the ship stays a ghost until its first window joins. The user can keep working on Home; **Hide** folds the board away. |
| Arrange | Panel → WM | When a Node's launches settle, its members are paired with the roll in open order: each member takes the next unmatched app with the same entry ID. `set_window_size` (map-pointer v44) gives each a recorded Flow size; the WM applies it at once when the Node is shown in Flow and otherwise the next time the Node lays it out. Window order follows the paced launch order. Nothing is matched by title, PID or app name alone. |
| Report | Panel | Per Node, one **Muster incomplete** notice names what was not installed, failed to start or did not join, as a loadout does, and the ship's tag keeps an amber **!** until the Node is entered. The board folds to **Fleet mustered** with **3 Nodes · 7 of 8 apps** for 8 s. If the user is still on Home, the view returns to the Node the Bridge showed. |

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| <a id="f-muster-1"></a>F-MUSTER-1 Record | Nodes Dev (Ghostty, Ghostty, Files in Flow) and Ops (Brave) | Resize a Ghostty; wait 10 s; kill the session with SIGKILL | `muster.json` lists both Nodes, entry IDs in open order, the new size, and no titles, paths or window IDs. | G-NODE-MUSTER-1, G-NODE-MUSTER-5 |
| <a id="f-muster-2"></a>F-MUSTER-2 Offer | The roll from F-MUSTER-1; Ask | Start a session | Home shows the Muster board with Dev · 3 apps and Ops · 1 app; nothing has launched. Uncheck Ops and press Enter: only Dev's apps start. | G-NODE-MUSTER-2 |
| <a id="f-muster-3"></a>F-MUSTER-3 Rebuild | As F-MUSTER-2 with both checked | Muster; open Slash on Home meanwhile | Dev returns with two Ghostty and Files in the saved order and sizes; Ops returns with Brave. Slash works throughout. | G-NODE-MUSTER-3 |
| <a id="f-muster-4"></a>F-MUSTER-4 Honest | Ark uninstalled since the roll; Brave restores three of its own windows | Muster | One notice names Ark as not installed. All three Brave windows join Ops. | G-NODE-MUSTER-4 |
| <a id="f-muster-5"></a>F-MUSTER-5 Off | A roll exists | On the Muster board choose **Off** under **At login** | `muster.json` is deleted and no new roll is written; the next login shows no board. | G-NODE-MUSTER-5 |

## Decisions

- Owner, 2026-12-02: reverse **no session restore** for the last fleet,
  with **Ask** as the default. Window IDs stay session-only; members are
  matched by entry ID and order.
- The Panel owns the roll, not desktopd as first proposed: the Panel
  already resolves entry IDs for loadouts, runs the launches and talks to
  the WM for sizes; desktopd would only have stored a file. desktopd adds
  only `node.layout` for a hidden Node's layout.
- The roll is separate from the loadout. A loadout stays the curated
  **Launch sequence** for an empty Node; the roll is the last fleet. Open:
  whether **Save current apps** should be replaced by the roll.
- Only Flow sizes are restored. Stage sizes, Float bounds, groups,
  minimized and maximized states start fresh.
- Known limit: a single-process browser profile restores all its windows
  into one Node. A per-Node profile from the
  [Cargo manifest](use-node-cargo-manifest.md) avoids it.
