# Node dock redesign: six structures

**Status: closed 2026-12-24.** The owner kept the current dock, without the
tray's shelf line and with taller cards. None of A–F was adopted. Open [index.html](index.html).
Choose a design, window count, output class and theme. The page also draws the
current dock from the [Node Panel contract](../../software-knowledges/system/home-panel.md#node-panel).

- **A · Fitted hull.** One plate as long as its contents. Its ends are the
  Home and Notices keys. Cards carry an app mark; the focused card shows its title.
- **B · Low rail.** A 40 px strip on the output edge. Windows are named
  segments that share the width. Thumbnails appear on hover.
- **C · Open shelf.** Two corner blocks for controls. Larger previews stand on
  a line over the wallpaper.
- **D · Strip chart.** A map of the Flow strip. Cards keep relative window
  widths and a bracket marks the part on screen. One readout names the
  focused or hovered window.
- **E · Stowed keel.** A 16 px ridge with one tick per window. It rises over
  the apps with large named previews.
- **F · Side spine.** An upright dock on the left edge; it uses A at phone width.

## Contract changes each one needs

- **A:** the rail width would follow the window count. The end keys move when
  windows open or close. Focus changes do not change the hull width.
- **B:** removes the panel gap, the raised center and resting thumbnails.
- **C:** replaces the single continuous rail with separate blocks.
- **D:** the rail width would follow the strip, cards lose their fixed size,
  and Stage and vertical Flow need their own form of the bracket.
- **E:** removes the panel gap and the always-visible previews. It needs a
  keyboard way to raise it and a rule for when it lowers.
- **F:** moves the dock off the bottom edge. Boards, menus and the Home morph
  that open above the dock need new anchors.
- **All:** cards gain an app mark, and the keyboard guide gains captions.

Windows, titles and wallpaper are samples and behavior is simulated. Now
Playing, Telemetry, the privacy slot, groups, attention marks and the Home
morph are not drawn. Native rendering, input and performance are unproved.
