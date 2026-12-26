# Use apps, input and appearance

The desktop user needs apps to open, take input, share the screen and look
right inside Mothership without falling back to the host desktop.

## Success criteria

| ID | Criterion | Proven by |
| --- | --- | --- |
| G-APP-OPEN-1 | Terminal and File Manager each open a fresh native window inside Mothership, never by reusing a host desktop instance. | [F-APPS-1](../flows/open-native-apps.md#f-apps-1) |
| G-APP-OPEN-2 | Apps opened inside a named Node join that Node directly, including apps started by another app. Home launches appear in Inbox. | [F-APPS-2](../flows/open-native-apps.md#f-apps-2) |
| G-APP-OPEN-3 | A missing or failing app is reported without changing the view, and session exit stops only app instances the Shell started. | [F-APPS-3](../flows/open-native-apps.md#f-apps-3) |
| G-APP-OPEN-4 | A browser request from a terminal can open a new Brave window in the terminal's Node while an existing Brave window keeps working in another Node. | [F-APPS-4](../flows/open-native-apps.md#f-apps-4) |
| G-APP-KEYRING-1 | Native apps and terminal commands can use the user's desktop keyring from the session's normal launch environment. | [F-APPS-5](../flows/open-native-apps.md#f-apps-5) |
| G-APP-CHOOSER-1 | A supported app opens a usable file or folder chooser and receives the selection or cancellation. | [F-CHOOSER-1](../flows/open-app-file-dialog.md#f-chooser-1) |
| G-APP-CHOOSER-2 | A chooser with a Wayland parent stays with that app in Flow or Stage. Closing the chooser restores input to the parent. | [F-CHOOSER-2](../flows/open-app-file-dialog.md#f-chooser-2) |
| G-APP-SHOT-1 | **Select.** Choose Area, Window, or Display and see which pixels the capture will cover. | [Selection](../flows/capture-screenshot.md#selection) |
| G-APP-SHOT-2 | **Deliver.** Paste the image into an app in the same session or save a PNG to Screenshots. | [Export](../flows/capture-screenshot.md#export) |
| G-APP-SHOT-3 | **Return.** Finish or cancel and resume input in the previous app or shell view. Recover from a failed export. | [Recovery](../flows/capture-screenshot.md#recovery) |
| G-APP-CAST-1 | **Ask.** An app's **Share screen** opens the Mothership **Transmit** picker on the current view: **Display** lists each managed output, **Window** first lists each Node with its ship, then that Node's windows as live thumbnails, with Home's Inbox last. **Displays** draws the stations as arranged. Nothing is shared until the user confirms. | [F-CAST-1](../flows/transmit-screen.md#f-cast-1) |
| G-APP-CAST-2 | **Stream.** After confirmation the app receives a PipeWire stream of the chosen display or window at the output's refresh rate or the app's request, whichever is lower. A shared window keeps updating while its Node is hidden. | [F-CAST-2](../flows/transmit-screen.md#f-cast-2) |
| G-APP-CAST-3 | **On air.** While anything is shared, the privacy lamp shows **SCR · TX** with the app's name, and on Home the Node's ship tag gains a **TX** compartment. A shared window carries a TX lamp beside its name and still amber marks at its top corners; a shared display carries marks at its four corners and a **Transmitting** label at the top edge. None of it is in the stream. No blinking. | [F-CAST-3](../flows/transmit-screen.md#f-cast-3) |
| G-APP-CAST-4 | **Stop.** The user can stop every transmission from the lamp's board in one action, independent of the app's own controls. The app sees its stream end. | [F-CAST-4](../flows/transmit-screen.md#f-cast-4) |
| G-APP-CAST-5 | **Contained.** Only the session's portal backend can capture. Other clients do not see the capture globals, and no capture path goes through desktopd or the Panel. | [F-CAST-5](../flows/transmit-screen.md#f-cast-5) |
| G-APP-CAST-7 | **Hold toasts.** **Hold toasts while transmitting** (on by default for a display) keeps notification toasts off screen until the transmission ends; the lamp counts them and the Notices board keeps them. | [F-CAST-7](../flows/transmit-screen.md#f-cast-7) |
| G-APP-CAST-6 | **Cancel.** Esc, a click outside or 60 s without an answer cancels; the app is told the user declined. | [F-CAST-6](../flows/transmit-screen.md#f-cast-6) |
| G-APP-IME-1 | A supported Wayland text field shows composition and receives the chosen text. When the engine offers candidates, they appear beside the caret and stay inside the output. | [F-IME-1](../flows/use-fcitx-input-method.md#f-ime-1) |
| G-APP-IME-2 | Switching windows or losing session focus clears the old composition and popup. Ordinary typing and Mothership shortcuts work before, during and after composition. | [F-IME-2](../flows/use-fcitx-input-method.md#f-ime-2) |
| G-APP-IME-3 | A nested session can use Fcitx independently of the parent. If Fcitx is unavailable or exits, users can still type and use the WM. | [F-IME-3](../flows/use-fcitx-input-method.md#f-ime-3) |
| G-APP-IMS-1 | **Visible.** While Fcitx runs, a short label such as **EN** or **VI** shows near the time and matches the method of the field the user typed in last. Assistive technology reads the method's full name. | [F-IMS-1](../flows/switch-input-method-from-panel.md#scenarios), [F-IMS-3](../flows/switch-input-method-from-panel.md#scenarios) |
| G-APP-IMS-2 | **Switch.** Clicking the label changes to the next method in the current Fcitx group, and the next text typed in that field uses it. The app keeps keyboard focus. | [F-IMS-2](../flows/switch-input-method-from-panel.md#scenarios) |
| G-APP-IMS-3 | **Follows Fcitx.** A switch made with the Fcitx shortcut, or a change of focused field, updates the label. The label never shows a method Fcitx did not report. | [F-IMS-3](../flows/switch-input-method-from-panel.md#scenarios) |
| G-APP-IMS-4 | **Absent.** Without Fcitx the label is hidden and the telemetry is unchanged. If Fcitx starts or exits later, the label follows. | [F-IMS-4](../flows/switch-input-method-from-panel.md#scenarios) |
| G-APP-GTK-1 | GTK finds the installed theme by name and applies it to a new application process. | [F-GTK-1](../flows/use-gtk-application-theme.md#scenarios) |
| G-APP-GTK-2 | Themed controls remain legible and distinguish focus, selection, and disabled states while GTK handles input. | [F-GTK-2](../flows/use-gtk-application-theme.md#scenarios) |
| G-APP-GTK-3 | A later launch can use the user's normal GTK appearance. | [F-GTK-3](../flows/use-gtk-application-theme.md#scenarios) |
| G-APP-GTK-4 | The user can make the installed theme the default for new GTK4 application processes. | [F-GTK-4](../flows/use-gtk-application-theme.md#scenarios) |
| G-APP-GTK-5 | The Panel keeps its own appearance when GTK4 clients use the global application theme. | [F-GTK-5](../flows/use-gtk-application-theme.md#scenarios) |
| G-APP-GTK-6 | Applications that follow the system appearance receive a dark preference when Mothership Analog is applied. | [F-GTK-8](../flows/use-gtk-application-theme.md#scenarios) |
| G-APP-GTK-7 | Users can validate a pack containing both shell and GTK themes and select either appearance independently. | [F-GTK-9](../flows/use-gtk-application-theme.md#scenarios) |
| G-APP-GTK-8 | A user can preview and switch the Mothership shell from Home while client windows stay open and GTK4 app settings stay independent. | [F-GTK-10 through F-GTK-12](../flows/use-gtk-application-theme.md#switch-the-shell-theme-from-home) |
| G-APP-WALL-1 | **Folder catalog.** Set a local wallpaper folder by editing its path or picking a directory through the session file chooser, scan its top-level regular `.png`, `.jpg`, `.jpeg`, `.webp` and H.264 `.mp4` files on demand without a background filesystem watcher, and browse thumbnails on Home. | [F-WALL-1](../flows/choose-wallpaper-and-slideshow.md#f-wall-1) |
| G-APP-WALL-2 | **Live preview and rollback.** Open **Wallpaper** with **B** on Home, `wallpaper` in Slash, or **Wallpaper & Slideshow ↗** in Home Panel Settings; choose **Pack default**, **Single** or **Slideshow**, set **Cover** or **Contain**, toggle **Video wallpaper**, and move through thumbnails with **W / A / S / D**, arrows or pointer to preview the backdrop and fleet frost live on Home while the board keeps the active pack's glass palette. **B**, **Cancel** or **Escape** restores the saved wallpaper and timer. | [F-WALL-2](../flows/choose-wallpaper-and-slideshow.md#f-wall-2) |
| G-APP-WALL-3 | **Sparse configuration.** **Apply** writes only changed `wallpaper` keys (`path`, `dir`, `mode`, `video_enabled`, `slideshow`, `interval_minutes`, `order`) to `~/config/.mothership/config.json`, preserving unrelated modules, custom fields and legacy migration rules. | [F-WALL-3](../flows/choose-wallpaper-and-slideshow.md#f-wall-3) |
| G-APP-WALL-4 | **Slideshow rotation.** With **Slideshow** enabled, the Panel rotates eligible folder assets across Home and active Nodes on the configured interval in **Name** or **Shuffle** order, crossfades static slides over 240 ms when Motion and GTK animations are enabled, skips `.mp4` files when **Video wallpaper** is off, skips unreadable files without blanking the backdrop, responds to `wallpaper next`, `wallpaper previous`, `wallpaper pause` and `wallpaper resume`, and schedules zero extra redraws while settled between static slides. | [F-WALL-4](../flows/choose-wallpaper-and-slideshow.md#f-wall-4) |
| G-APP-WALL-5 | **Pack and Settings handoff.** **Pack default** tracks the active shell pack across the [theme switcher](../flows/use-gtk-application-theme.md#switch-the-shell-theme-from-home), while **Single** and **Slideshow** overrides take precedence over pack defaults. **Home Panel Settings** summarizes the active wallpaper source, keeps **Video wallpaper** synchronized, and opens the board. | [F-WALL-5](../flows/choose-wallpaper-and-slideshow.md#f-wall-5) |
| G-APP-STATUS-1 | **Load.** A window's frame shows its app's CPU and memory scales wherever it has room. They are dim until the app uses a large share of the machine; then they take color and show on a narrow frame too. | [F-WSTAT-1](../flows/show-window-status.md#f-wstat-1), [F-WSTAT-2](../flows/show-window-status.md#f-wstat-2), [F-WSTAT-6](../flows/show-window-status.md#f-wstat-6) |
| G-APP-STATUS-2 | **Recording.** The user can see which app's windows use the microphone or camera now. | [F-WSTAT-3](../flows/show-window-status.md#f-wstat-3) |
| G-APP-STATUS-3 | **Waiting.** The window whose agent waits for the user says so on its frame. | [F-WSTAT-4](../flows/show-window-status.md#f-wstat-4) |
| G-APP-STATUS-4 | **Stuck.** A focused app that stops answering is marked on its frame until it answers again. | [F-WSTAT-5](../flows/show-window-status.md#f-wstat-5) |
| G-APP-STATUS-5 | **This or all.** On a frame that several processes share, the user chooses whether the load scales show the focused window or all of its windows together. | [F-WSTAT-7](../flows/show-window-status.md#f-wstat-7) |

## Flows

- [Open native apps inside the nested session](../flows/open-native-apps.md).
- [Open an app file chooser](../flows/open-app-file-dialog.md).
- [Select and export a screenshot](../flows/capture-screenshot.md).
- [Transmit a display or a window](../flows/transmit-screen.md).
- [Compose text with Fcitx 5](../flows/use-fcitx-input-method.md).
- [Switch the input method from the Panel](../flows/switch-input-method-from-panel.md).
- [Use the analog theme in a GTK application](../flows/use-gtk-application-theme.md).
- [Show what a window needs on its frame](../flows/show-window-status.md).
- [Choose a wallpaper or run a folder slideshow](../flows/choose-wallpaper-and-slideshow.md).

## Open a terminal or file manager from Command Center

Tracking: [GitHub issue #8](https://github.com/hieutran21198/mothership-wm/issues/8).

No general application catalog, arbitrary launch commands, sandbox, or changes to app themes.

## Open and save files from an app

A user working in Mothership needs to open, save, or select files and folders
from an app while staying in the app's Node.

## Capture a screenshot

The desktop user needs to copy or save a precise image of their Mothership
session so they can share what they see without cropping it in another app.

## Share a display or a window from an app

See [Screen cast](../../architecture/screen-cast.md).

The desktop user needs to share a whole display or one window in a call
(Meet in Brave, Discord, OBS) from inside Mothership, because a primary
desktop without screen sharing forces a switch back to another session for
every meeting. Today the private portal offers only FileChooser and
Settings, and the WM has no capture protocol
([privacy lamp notes](../flows/show-privacy-lamp.md#open-decisions)).

Not in scope: remote control (RemoteDesktop portal), sharing a region or a
whole Node as one stream, remembering a choice across sessions, and audio
capture (apps take audio from PipeWire themselves).

## Type with Fcitx 5 in Wayland apps

A user needs to use their configured Fcitx 5 input engine in Mothership to
enter text in Wayland applications in both nested and native sessions.

Initial compatibility is for Wayland apps that implement `text-input-v3`.
Acceptance starts with a GTK4 app using GTK's Wayland input path.

## See and switch the input method from the Panel

Requires [Type with Fcitx 5 in Wayland apps](#type-with-fcitx-5-in-wayland-apps).

A user who types in more than one language needs to see which Fcitx 5
input method is active and switch it with one click, because the Fcitx
shortcut is easy to forget and the result is invisible until they type.

Not in scope: editing Fcitx groups, method order or shortcuts; Fcitx
configuration stays in Fcitx's own tool.

## Use a Mothership theme in GTK applications

A Mothership user needs the high-contrast analog appearance in GTK application
windows they choose to theme.

## Choose a wallpaper or run a folder slideshow

Design approved 2026-12-09. See the [Wallpaper picker
preview](../system/wallpaper-picker-preview.html).

The desktop user needs to browse a local wallpaper folder, preview and apply an
image or silent video loop, or rotate a folder on a schedule from the shell,
because editing `~/config/.mothership/config.json` by hand and pressing **R**
on Home does not show available assets or rotate a collection.

Not in scope: remote image URLs, recursive library indexing or background
`inotify` watchers, per-Node wallpapers, or changing the host desktop's
wallpaper outside Mothership.
