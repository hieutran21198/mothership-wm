# Replace the Panel in a running session

**Status:** Design approved by the owner 2026-11-30 ([Panel additions preview](../system/panel-additions-preview.html)); implemented 2026-11-30 with its prerequisite launcher handoff (apps outlive the Panel, PID re-sent to the WM). Launcher tests and the headless `task mothership:smoke-swap` pass; nested and physical TTY acceptance are pending. The
[flow](../flows/replace-panel-live.md) owns the sequence and the open decisions.

The owner needs to try a newly built Panel in the session they are using,
nested or native, without restarting the WM or desktopd. Logging out or
closing the nested window loses window layout, Node selection and running
apps. A Panel change alone should not cost that.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-PANEL-SWAP-1 Swap without restart | One task runs a tested candidate's Panel in a running session. The WM and desktopd keep their PIDs. Every window stays open in its Node, with the same geometry. | [F-PANEL-SWAP-1](../flows/replace-panel-live.md#f-panel-swap-1) |
| G-PANEL-SWAP-2 Same view | The new Panel shows the view that was acknowledged before the swap (Home, Default Node, or a named Node and its layout mode), with its pins and picture-in-picture. Privileged Panel actions such as screenshot, closing from Home, and Display work in the new Panel and do not work in the old one. | [F-PANEL-SWAP-2](../flows/replace-panel-live.md#f-panel-swap-2) |
| G-PANEL-SWAP-3 Apps survive | Apps launched from the old Panel continue to run and stay in their Nodes. They stop with the session as before. | [F-PANEL-SWAP-3](../flows/replace-panel-live.md#f-panel-swap-3) |
| G-PANEL-SWAP-4 Automatic rollback | If the candidate Panel does not become ready or exits during the grace period, the previous Panel returns with the same view. The task reports which build is running and why, and exits with an error. | [F-PANEL-SWAP-4](../flows/replace-panel-live.md#f-panel-swap-4) |
| G-PANEL-SWAP-5 Bounded loss | Only the Panel UI state listed in the flow is lost, such as an open Slash or an unsaved Settings draft. Saved settings, notification history, Nodes, loadouts and the Mission Log are kept. | [F-PANEL-SWAP-5](../flows/replace-panel-live.md#f-panel-swap-5) |
| G-PANEL-SWAP-6 Safe refusal | An incomplete candidate, missing or ambiguous session, a swap in progress, or another user is refused without stopping the current Panel. | [F-PANEL-SWAP-6](../flows/replace-panel-live.md#f-panel-swap-6) |

Out of scope: replacing the WM or desktopd live, choosing the build for the
next login (that is still `task mothership:select`), restarting a Panel that
crashes outside a swap, and any Panel visual change. Headless or nested
evidence does not prove the native criteria; see the
[native dev session verification boundary](../flows/use-native-dev-session.md#verification-boundary).
