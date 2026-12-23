[All features](../README.md) · [Desktop overview](../desktop.md)

# System tray, notifications and clocks

Toolbar → Task buttons supports text, icons, both, tab grouping and application grouping. Tray and clock controls the order and visibility of device controls and the application icon section. Right-click the toolbar time to open Tray and clock for that bar. The toolbar clock is independent of the floating clock. Clock formats follow Qt date/time syntax.

If another StatusNotifierWatcher such as KDE’s is already running, NeonBox joins it as a host and loads existing application icons. Otherwise NeonBox provides the watcher. Both paths track registrations and removals.

The running KWallet Manager stays visible even when it reports a passive icon. Its appearance follows the system icon theme. Hover for the application name. The wallet service can also run without the manager.

The tray expands as icons appear and returns space to the task list when they disappear. Slot size follows the toolbar’s inner height, or its inner width on vertical bars. The configured toolbar length stays the same.

For a 24-hour clock try `HH:mm`. For a 12-hour clock try `h:mm AP`. Run `neonbox-clock` for the independent floating clock. Drag to reposition it, click for the date, or right-click to choose analog mode, time zone and stacking layer. Use `neonbox-clock --windowed` for a decorated window.

## Missing icons or alerts

Check that the selected toolbar includes the tray and that its application icon section is visible. A running app must register a StatusNotifierItem to appear there. For a missing device control, check the corresponding service in [Diagnostics](diagnostics.md).

Open **Control Center → Session & power → Notifications** to review history, dismiss notifications or switch Do Not Disturb. Check this setting first when alerts appear in history without a popup.

## Implementation and verification

Source files include [src/shell/tray.cpp](../../src/shell/tray.cpp), [src/session/notifications.cpp](../../src/session/notifications.cpp), [src/shell/utilities.cpp](../../src/shell/utilities.cpp).

Related checks include [test-private](../../tests/test-private), [test-features](../../tests/test-features). See the [test guide](../../tests/README.md) for dependencies and scope.
