# Run each Node in its own reactor

**Status:** design approved by the owner 2026-12-02 (reactor option A,
Cryosleep option B, Ice theme role, native-only fallback); implemented 2026-12-02, awaiting native
acceptance ([flow](../flows/run-node-reactor-and-cryosleep.md)). Design:
[Node ship systems preview](../system/node-ship-systems-preview.html).

The desktop user needs to see which Node is using the machine and to put an
idle Node to sleep with its apps exactly as they are, because whole-host
numbers do not say which Node is responsible, and closing and relaunching
from a [loadout](launch-node-loadouts.md) loses app state.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-REACT-1 Account | A process started from a Node, and anything it starts, is counted for that Node. Moving its only window to another Node moves the count. A process with windows in two Nodes counts for neither. | [F-REACT-1](../flows/run-node-reactor-and-cryosleep.md#f-react-1) |
| G-REACT-2 Readout | Node Detail shows that Node's CPU and RAM. A Node using a large share of the host is visible on Home without selecting it. The Node Panel telemetry shows the Node's own CPU and RAM; Home keeps the host numbers. | [F-REACT-2](../flows/run-node-reactor-and-cryosleep.md#f-react-2) |
| G-CRYO-1 Sleep | From Home, put a named Node into Cryosleep: its apps use no CPU, its ship is held still inside ice stasis brackets. | [F-CRYO-1](../flows/run-node-reactor-and-cryosleep.md#f-cryo-1) |
| G-CRYO-2 Wake | Entering the Node by any path wakes it first; apps resume with their state and windows unchanged. | [F-CRYO-2](../flows/run-node-reactor-and-cryosleep.md#f-cryo-2) |
| G-CRYO-3 Safe | Cryosleep is refused, with a reason, while it would break something: audio playing, an agent attached, a loadout launching, or a window shared with another Node. Session end and a desktopd restart never leave apps frozen. | [F-CRYO-3](../flows/run-node-reactor-and-cryosleep.md#f-cryo-3) |

Not a sandbox and not session restore: Cryosleep ends with the session,
and the [loadout](launch-node-loadouts.md) remains the way to rebuild a
Node in a new session. See [Node reactors](../../architecture/node-reactors.md).
