# Use the analog theme in a GTK application

The user can install the GTK4 application theme from any [validated theme pack](../../../themes/README.md)
and select it for one new GTK4 application process or as the user's default.
GTK owns theme discovery, widget rendering, and keyboard navigation. The Panel
follows its [own GTK theme settings](../../architecture/README.md#gtk-theme-boundary).

The user can choose the Framed variant for a GTK4 process whose window has a
[Mothership frame](../system/window-frame.md#app-decorations). Every such frame
supplies the window controls, so the variant removes the app's second set. An
app used in a layout without a Mothership frame needs its own title buttons and
the plain theme.

## Appearance

Apply the [shell's Open Corners states](../system/shell-design.md#open-corners-buttons)
to standard GTK buttons. Use an angular, muted face at rest, cyan marks on
hover, and pale marks with a localized glow on keyboard focus. Keep the hit
area stable. Use the approved 10 × 6 logical px chevron inside a 12 px
dropdown icon area. Draw volume-style scales with a narrow track, a straight
thumb, and ticks where the application supplies marks. Use checked symbols and
thumb position as well as color for selection. The palette is high-contrast
dark with opaque application surfaces.

The [GTK4 widget coverage](../system/gtk-application-theme-coverage.md) defines
the appearance of menus, indicators, and other stock widget states.

## Scenarios

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| F-GTK-1 | The user installed the theme files in GTK's data directory | The user starts a plain GTK4 application with the theme name | GTK loads the theme, its assets, and the dark GTK base. | G-APP-GTK-1 |
| F-GTK-2 | GTK has loaded the theme | The user opens a menu, tabs to a dropdown, changes a scale, or toggles a control | GTK handles the interaction. The theme paints distinct focus and value states. A popup shows the application around its arrow and cut corners on composited displays. | G-APP-GTK-2 |
| F-GTK-3 | The user launched an app with a per-process theme override | The user exits the app and starts it normally | GTK resolves the theme from the user's normal GTK settings. | G-APP-GTK-3 |
| F-GTK-4 | The theme is installed | The user runs `task theme:apply` and starts a plain GTK4 app | GTK resolves Mothership Analog through the user's GTK4 settings or the session Settings portal. | G-APP-GTK-4 |
| F-GTK-5 | The user selected Mothership Analog globally or inherited it through `GTK_THEME` | The Panel starts and launches a GTK4 client | The Panel renders on its pinned base. The client resolves the user's GTK app settings and any client theme override. | G-APP-GTK-5 |
| F-GTK-6 | The user installed the Framed variant and uses an app window with a Mothership frame | The user starts the GTK4 process with the [Framed settings](../../../themes/classic/README.md#use-the-mothership-frame) | Standard GTK title buttons follow the variant's empty button layout. App toolbars remain available. | G-APP-GTK-3 |
| F-GTK-7 | The user saved a GTK4 theme | The user launches Ghostty from Mothership | The launcher passes the explicit session override if present. Otherwise it reads and passes the saved theme for each launch. | G-APP-GTK-5 |
| F-GTK-8 | The Mothership session provides the Settings portal | The user applies Mothership Analog and an app reads the desktop appearance | The portal reports a dark preference. A libadwaita app set to follow system appearance uses dark mode. | G-APP-GTK-6 |
| F-GTK-9 | A user has a local pack | They validate it and select its shell | Validation checks both shell and GTK. Selection updates the next WM and Panel startup independently of client defaults. | G-APP-GTK-7 |

## Switch the shell theme from Home

On focused Home, **T** opens the [theme switcher](../system/home-panel.md#theme-switcher)
with the active pack selected. Browse with **A / D** or select a card to
preview its look on Home. **Enter** or **Apply** keeps the choice. **T**,
**Escape**, **Cancel**, or leaving Home before applying restores the active
pack. The preview keeps current window placement, map preferences, icons and
user wallpaper overrides.

| Scenario | Exercise | Expected result |
| --- | --- | --- |
| F-GTK-10 | Open on Classic, browse Atlas, and cancel. Repeat from Atlas. | Home previews the draft. The board uses the active pack and marks it **Current**. Dismissal restores Home. The saved selection and app settings keep their values. |
| F-GTK-11 | Apply Atlas with a Node and its apps open, enter the Node, then start another session with the same configuration. | The Panel and compositor paint Atlas, the same apps remain in the Node through the switch, and the next session starts with Atlas. Repeat back to Classic. |
| F-GTK-12 | Try applying when the selection cannot be saved, or browse a damaged installed pack. | The board reports the failure. Failed application restores the active pack. An invalid preview leaves the previously shown appearance available. |
