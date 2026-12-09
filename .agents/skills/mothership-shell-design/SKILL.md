---
name: mothership-shell-design
description: Design and review the Mothership shell, including the bottom rail, controls, telemetry, Home fleet and Node cards. Use for concept previews and visual acceptance before native shell changes.
---

# Mothership shell design

1. Read the [canonical shell design system](../../../docs/software-knowledges/system/shell-design.md).
   Use its semantic roles, component contracts and review checks. Read the
   owning UI contract for the surface you are changing.
2. For Center Map work, follow the [UI contract and visual invariants](../../../docs/software-knowledges/system/center-map-ui.md)
   and use its [native review checklist](../../../docs/software-knowledges/system/center-map-ui.md#native-review).
   Inspect the full Home view and the affected Detail. Preserve surrounding
   layers when exploring a change.
3. Apply the shared chamfer recipe to shell corners in scope. At matched
   zoom, confirm a straight 45° cut (equal absolute x and y runs), small
   cuts sized by role, and one thin parallel inset seam or highlight with
   constant perpendicular spacing. No stacked strokes; round only when the
   owner expressly requests it.
4. Give every recess a named occupant. Size and align both together so the
   occupant visibly uses the pocket. At matched zoom, check positive,
   even painted-edge gaps; for a fitted pocket, measure equal perpendicular
   gaps between matching straight and diagonal edges, not between boxes.
   Stop at each seam mouth; no wrapping or overhanging spur. Trim or bevel
   an exposed end inward rather than inventing a mating edge.
5. For native review, show the full capture and matching detail crops.
   Report deviations and any measurements you could not verify.

## Concept previews

Base new ideas on the current written rules and the current shell in context.
Choose HTML/CSS for layout and controls, SVG for precise contours and icons,
or Canvas for custom drawing and motion. Combine them as needed. Use a
standalone HTML file or SVG that opens directly in a browser. Start with the
smallest prototype that makes the design choice visible.

Show the idea in the full shell viewport and provide a close-up when geometry
or legibility needs review. Build it mobile first and show the mobile, tablet
and desktop classes from the [responsive layout rule](../../../docs/software-knowledges/system/shell-design.md#responsive-layout). Make the states under review interactive when the
idea depends on input or motion. If the owner asks for alternatives, make each
one previewable and ask which direction to carry forward. Identify sample data
and simulated behavior.

Share the rendered preview for owner approval before implementing a new or
changed design in the native shell. Use native review to verify the implemented
design, input and performance.
