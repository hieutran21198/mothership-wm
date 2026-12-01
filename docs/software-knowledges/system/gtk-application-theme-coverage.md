# Mothership GTK4 widget coverage

This extends the [GTK application theme appearance](../flows/use-gtk-application-theme.md#appearance).
Classic and Atlas share GTK4 control spacing, straight tracks and Open
Corners states. The selected [pack](../../../themes/README.md) supplies the
surface and signal colors. Atlas keeps its own title bar treatment.

| Widget family | Treatment |
| --- | --- |
| Editable combo boxes and dropdowns | Use one opaque navy popup with a thin blue-grey edge and 6 logical px cuts at 45° on all four corners. Leave unselected rows flat. Show hover with cyan corner marks and keyboard focus with pale marks. Retain the chosen value, checkmark, and approved chevron. |
| Context, overflow, and nested menus | Use the same popup and row states. Match the popup arrow to its frame. Leave the area around the arrow and cuts transparent. Keep separators subdued and reserve space for state symbols, submenu arrows, and shortcuts. |
| Checkboxes, radio buttons, and switches | Use clipped-square checkboxes, octagonal radios, and rectangular switch thumbs. A tick, dot, or dash identifies the value. Keep the glyph through hover and press, dim disabled controls, and show keyboard focus around the control. Use the same symbols in menus and legacy table cells. |
| Busy indicators and scales | Draw a 16 logical px octagonal spinner with a rotating cyan segment. Keep stopped spinners hidden and disabled ones dim. Retain the narrow track and straight thumb for scales. |
| Lists, grids, and tables | Use recessed navy content with blue-grey separators and lighter headers. Give selected rows a cyan-tinted fill and retain selection when focus moves. Use pale focus cues and a separate insertion or drag marker. |
| Calendars | Give the selected date a tinted square. Underline today, mute adjacent-month dates, and outline the focused date. Keep selection, today, and focus identifiable when they coincide. |
| Entries and notices | Use cyan-tinted text selection and a cyan caret. Use amber for warnings and coral for errors. Keep notice text readable and use a narrow status edge. |
| Dialogs, tooltips, and pickers | Apply the same surface, borders, and button states to dialog and picker chrome. Use the cut-corner frame for tooltips and popover pickers. Preserve the colors and imagery of swatches, icons, and emoji. |
| Local application chrome | Use flat navy toolbars, search bars, and tabs. Keep separators visible and underline active tabs. Give split panes a visible divider while keeping the full GTK drag area. |

## Native review

Reviewed all three pages of GTK 4.22.4 Widget Factory. Exercised the legacy
combo box and current dropdown, keyboard menu navigation, hover and press on
radio indicators, tree and calendar
selection, the message dialog, and the emoji picker. The indicator and spinner
checks also ran at 2×. A small native fixture covered the GTK file chooser,
column view, and tooltip.

The native smoke test samples the transparent arrow margins and compares the
menu body at its edge and inside. It checks a palette-colored switch thumb and
an active spinner with GTK animations on and off, including a run at 2×.
Uncomposited X11 captures can display clear pixels as black. Portal
dialogs, GTK3, libadwaita, and application-drawn widgets require their own
review. The Panel follows its [separate theme settings](../../architecture/README.md#gtk-theme-boundary).
