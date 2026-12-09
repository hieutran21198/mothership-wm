# Goals

A Goal states one actor's outcome, not a sequence of steps or a delivery task.
It groups the parts of that outcome: one criteria table, the Flows that prove
it, and a short section per part for its need and scope. Add a part to the Goal
it serves; add a Goal only for a new outcome. Each criterion names the Flow
scenario that demonstrates it. Implementation status belongs in the Flow.

Criterion IDs are `G-<GOAL>-<PART>-<n>`. Never reuse a retired ID.

| Goal | Prefix | Actor |
| --- | --- | --- |
| [Run a Mothership session](run-mothership-session.md) | `G-SESSION` | Developer, owner and external agent |
| [Use the fleet from Home](use-home-fleet.md) | `G-HOME` | Desktop user |
| [Work in Nodes](work-in-nodes.md) | `G-NODE` | Desktop user |
| [Manage windows across Nodes](manage-windows.md) | `G-WIN` | Desktop user |
| [Use apps, input and appearance](use-apps-and-input.md) | `G-APP` | Desktop user |
| [Control the system from the Panel](control-system-from-panel.md) | `G-PANEL` | Desktop user |

Parts not yet approved:

- [Stream Domain state to local clients](run-mothership-session.md#stream-domain-state-to-local-clients): draft.
- [Carry a Node's working context](work-in-nodes.md#carry-a-nodes-working-context): proposed.
- [Work across several displays as bridge stations](manage-windows.md#work-across-several-displays-as-bridge-stations): proposed.
- [Choose a wallpaper or run a folder slideshow](use-apps-and-input.md#choose-a-wallpaper-or-run-a-folder-slideshow): proposed.
- [Drop dragged data into any window in the Node](manage-windows.md#drop-dragged-data-into-any-window-in-the-node): parked.

## Template

```markdown
# <outcome>

<actor> needs <outcome> because <need or constraint>.

## Success criteria

| ID | Criterion | Proven by |
| --- | --- | --- |
| G-<GOAL>-<PART>-<n> | **<label>.** <result the actor can verify> | <Flow scenario link> |

## Flows

- [<journey>](../flows/<flow>.md).

## <part>

<need, scope and decisions for this part; approval state if not approved>
```

Use labels that allow a reviewer to trace the criterion to its scenario.
