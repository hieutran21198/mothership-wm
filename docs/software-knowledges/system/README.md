# System

Write here when product scope, actors, or a responsibility shared by parts
changes. Keep technical choices and their rationale in
[architecture](../../architecture/README.md). Link to Goals for outcomes,
Flows for behavior, and Artifacts for domain rules.

- [Mothership system overview](mothership-wm.md): product direction, participants and the part that owns each principle.
- [Interaction model](interaction-model.md): the rules every key, control, Slash row and agent tool follows, the key map and the product's words.
- [Home fleet UI contract](center-map-ui.md): frame, ships, routes and Node Detail.

- [Agent presence preview](agent-presence-preview.html): proposed agent
  marks on ship tags, Node Detail, the request toast and the Node Panel.
  Not approved and not built.

- [Node ship systems preview](node-ship-systems-preview.html): reactor
  tag compartment and Cryosleep stasis brackets (owner-approved
  2026-12-02), and the proposed cargo telemetry in Node Detail. Not built.

- [Main desktop gaps preview](main-desktop-gaps-preview.html): Power
  module with Night watch, the Transmit picker and TX marks, bridge
  stations with berths, and the Muster roll with the ghost fleet, drawn
  in both the Classic and Atlas packs. Proposed 2026-12-02, not approved.

- [Wallpaper picker preview](wallpaper-picker-preview.html): folder-backed
  wallpaper picker, slideshow scheduler controls, and Home Panel Settings
  entry row, drawn over the Home fleet in both the Classic and Atlas packs.
  Proposed 2026-12-09, not approved.

- [Mothership shell design system](shell-design.md): shared visual rules,
  component contracts, and review checks; not a runtime contract.

## Template

```markdown
# <system or changed boundary>
Purpose and scope: <what it covers>
Actors: <actor — purpose — boundary>

| Part | Owns | Does not own |
| --- | --- | --- |
| <part> | <responsibility> | <out-of-scope responsibility> |

Shared requirements or external interfaces: <only those affected>
```

Omit optional sections if they do not apply. Keep a shared glossary or diagram
only when it clarifies the boundary.
