# Raised Node dock: fitting the taller previews

**Status: closed 2026-12-24.** The owner chose **3 · Standing cards**. The
contract is in [Preview height](../../software-knowledges/system/home-panel.md#preview-height).
Open [index.html](index.html).

Before this study, a preview height above 40 px raised the whole center bay. With a few windows on a wide screen most of the
raised bay is empty. The [shell sizing rule](../../software-knowledges/system/shell-design.md#shell-sizing-and-mounted-modules)
raises only the compartment that holds the content.

- **1 · Center stage.** Only the cards' compartment rises, centered, with one
  45° shoulder per side. The buttons do not move. Cards shift sideways when a
  window opens or closes.
- **2 · Compact.** As 1, and the dock is as long as its contents. The buttons
  also move when windows open or close.
- **3 · Standing cards.** The rail stays 62 px high and taller cards rise past
  its top edge. Nothing moves.

All three add a thin edge to each card so dark windows separate from the bay.
Telemetry shares the raised compartment in 1 and 2. Below 600 px width, 1 and
2 keep the current outline. Now Playing, groups, the privacy slot and the Home
morph are not drawn. Native rendering, input and performance are unproved.
