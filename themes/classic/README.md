# Mothership Analog

A high-contrast dark theme for plain GTK4 applications. The reference
toolkit version is GTK 4.22. Use the [design and acceptance scenarios](../../docs/software-knowledges/flows/use-gtk-application-theme.md)
to review the controls.

## Install and try

Install Mothership Analog and its opt-in Framed variant from the repository root.

```sh
task theme:install
```

Run the task in the panel-native profile. It prints the registered GTK name. The [pack guide](../README.md) covers validation, shell selection and the Atlas pack.

## Apply as the user GTK4 default

```sh
task theme:apply
```

The task selects the Classic shell, Mothership Analog for GTK4 clients and the dark appearance preference.
It updates `$XDG_CONFIG_HOME/gtk-4.0/settings.ini` (or `~/.config/gtk-4.0/settings.ini`)
and, when available, the `gtk-theme` and `color-scheme` keys in
`org.gnome.desktop.interface`. Mothership's Settings portal publishes those
keys to apps. Libadwaita apps that follow the system appearance can use
their own dark palette, including Ghostty's configured dark terminal palette.

Open a new app process to pick up the theme. The task prints the GTK4 backup
path and the previous GSettings values when it changes them. Restore those
values to undo the change. In a running Mothership session with the Settings
portal, run the apply task or change the GSettings keys from a terminal
launched in that session. For a managed settings file, update the
configuration that owns it. Mothership's Panel uses its
[own GTK theme settings](../../docs/architecture/README.md#gtk-theme-boundary).

## Try in one application

Open a new process to try the theme. For example, use the native GTK widget
factory from the project's development profile.

```sh
devenv shell --offline --profile panel-native -- env GTK_THEME=Mothership-Analog gtk4-widget-factory
```

Use the same environment variable for a plain GTK4 application. A running
single-instance application may open a window in its existing process. Close
that process before testing. A regular launch uses the GTK4 default.

Desktop-wide selection is managed by the desktop. The Analog widget
stylesheet targets GTK4. Applications can supply their own styles.

### Use the Mothership frame

For a window in a framed Flow or Stage view, launch the app with the
Framed variant. On Wayland, GTK can take its button layout from the desktop
Settings portal. Include `GDK_DEBUG=default-settings` for this process
so GTK reads the variant's empty window-button layout.

```sh
env GTK_THEME=Mothership-Analog-Framed GDK_DEBUG=default-settings your-gtk4-app
```

App toolbar buttons remain available. Use Mothership Analog for windows
that rely on GTK's title-bar buttons.

## Check the theme

Run this on a display available to the test process. For an isolated check,
invoke the same task under Xvfb.

```sh
devenv shell --offline --profile panel-native -- task theme:test
```

The task installs and applies the theme in temporary XDG directories and
checks discovery, the default setting, and native rendering. It also checks
the Framed window-button layout and the transparency around the arrow of a
native application menu.
