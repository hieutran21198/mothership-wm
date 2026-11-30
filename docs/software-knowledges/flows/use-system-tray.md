# Use the system tray

The System Tray gives the user access to applications that register a status
item, including applications with no open window. It is separate from the
Notification Log and the Node app list.

1. The launcher starts a private application bus for the session. desktopd
   registers the StatusNotifier watcher and host on that bus. It does not
   take ownership on the parent desktop's bus.
2. An application registers an item. desktopd reads its properties and
   publishes the tray state. Item signals and bus-name loss update that
   state; desktopd does not scan processes. It asks the bus once for the
   registering process, so the Panel can mark the owning Node as
   [needing attention](../system/center-map-ui.md#hud-language).
3. On Home the Panel mounts the tray in the [fleet frame](../system/center-map-ui.md#system-tray)
   when at least one item is registered and the strip fits. Click the strip
   to open it. Escape, an outside click or changing view dismisses it.
   Escape returns focus to the strip when Home stays active.
4. The mounted tray opens inward and shows named rows, with items that
   need attention first. **Open** invokes the app's default action.
   Right click an action (or press the
   context-menu key while focused) to see the app's DBusMenu. A menu-only item
   opens its menu on either click. Choose an enabled menu entry to send that
   choice to the application. If no DBusMenu is supplied, ask the application
   to show its own menu.
5. If an application's registration disappears, remove its icon and close
   any open menu for it. When the last item is gone, close the tray and hide
   the button. A delayed reply to a dismissed menu does not reopen it.

Registered items are session-wide. To reach the tray from a Node, return
to Home. The tray does not index unregistered apps, applications on the
parent desktop's bus, or legacy X11 tray items. Keyboard navigation inside
the tray uses its native controls.

## Acceptance

### F-TRAY-1

In a disposable Mothership session, start with no registrants. Register two
fixtures, change one icon, and toggle its attention state. The strip stays
closed while the affected cell changes. Open the tray, activate an item and
choose an entry from both a root menu and a submenu. Close one fixture while
its menu is open; the other remains. Close the last and check that the strip
and its recess disappear without moving the dock. With items present, open
the tray and enter a Node. Check that the tray closes, Volume and
Notification Log remain available on the Node rail, and returning to
Home shows the same registrations.

### F-TRAY-2

On Home with a registered item, open Fleet Settings and change **System
Tray position**. Try all four corners. The strip and frame recess move
together, and the app controls open toward the center. Cancel restores
the saved corner. Save the chosen corner, restart, and verify the same
position. Reset previews Top right. At 100% and 150%, compare the full
scene and matching crops, and check that the dock, fleet and guide stay
usable. On a frame too small for the strip, check that the rail keeps
its usual controls and the strip returns when the frame has room again.
