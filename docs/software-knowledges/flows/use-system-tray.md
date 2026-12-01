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
   when at least one item is registered and the strip fits. Each icon
   activates its app. The chevron and any remaining count share a button
   that opens all registered apps in registration order.
4. In the list, activate an app from its row. Use **⋯**, right-click or
   the context-menu key to open its menu. A menu-only item opens its menu
   from either click on its icon or row. The app's menu and submenus use
   the same card. **Back** returns focus to the item that opened the next
   page. Choosing an enabled menu entry sends that choice to the app.
   If the app has no DBusMenu, Panel asks it to show its own menu.
   Panel shows errors from failed actions in the card.
5. Escape, an outside click, successful activation or changing view
   dismisses the card. When Home remains active, closing returns focus
   to the strip button that opened it and releases the layer's keyboard
   grab. The next click on the fleet selects a ship normally.
6. If an application's registration disappears, remove its icon and close
   any open menu for it. When the last item is gone, close the tray and hide
   the button. A delayed reply to a dismissed menu does not reopen it.

Registered items are session-wide. To reach the tray from a Node, return
to Home. The tray does not index unregistered apps, applications on the
parent desktop's bus, or legacy X11 tray items. Keyboard navigation inside
the tray uses its native controls.

## Acceptance

### F-TRAY-1

In a disposable Mothership session, start with no registrants. Register four
fixtures, change one icon and toggle its attention state. The strip stays
closed while the affected cell changes. Activate a visible app from its
icon, then open a menu-only item from its icon. Open the full list from
the remaining count. Verify the attention mark on the appropriate row and
choose from a root menu and a submenu. Check Back and Escape with the
keyboard, then click the fleet and connect to a Node. Close one fixture
while its menu is open and verify the remaining entries. Close the last
and check that the strip and recess disappear without moving the dock.
With items present, entering a Node closes the tray. Volume and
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
