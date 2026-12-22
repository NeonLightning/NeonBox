[All features](../README.md) · [Desktop overview](../desktop.md)

# Toolbars and auto-hide

Adding a pin from the Quicklinks tab or task menu shows Quicklinks on that toolbar. If the component was hidden, it appears before the task list. Removing the component from Layout hides its pins without deleting them.

Removing the last toolbar from a display leaves it empty across reloads and reconnects. Choose **Add** to put a toolbar back. Only changing the screen selector moves an existing named toolbar. Newly discovered monitors still get an initial toolbar.

## Set up a main bar and a TV bar

1. In **Settings → Toolbar**, select the main toolbar. Set **Screen**, edge and alignment. **Width** on a horizontal edge becomes **Length** on a side edge. Use a percentage to follow resolution changes or pixels for a fixed length.
2. Arrange the app menu, Quicklinks, tasks, workspace selector, tray and clock in the order you want. Turn off **Task arrows** or **Workspace arrows** separately to save space.
3. Under **Task buttons**, set **Show tasks from → All screens**. Choose **Duplicate** to start a second bar with the same layout.
4. Select the copy, assign the TV, set **Show tasks from → This screen** and remove any sections you only want on the main bar. Apply changes.
5. Move a window between screens. It should stay on the main task list and appear on the TV list only while on the TV.

## Configure a Slit

In **Settings → Toolbar**, select a toolbar on the desired monitor and click **Add Slit**. The first subtab changes to **Slit**. The default is a centered strip on the right edge, 65% of the monitor height and 30 pixels thick. To edit it later, select the Slit in the toolbar list or right-click one of its system indicators.

* Choose **Screen** and **Position**. Side panels use **Length** and **Thickness**. Top and bottom panels use **Width** and **Height**. Set length in pixels or percent. The theme font and borders determine the minimum thickness.
* Use **Add →** and **← Remove** to choose widgets, then drag the visible entries into order. The defaults are one-minute system load, memory usage, uptime and a clock. Change its format in **Tray and clock**. Legacy X11 dockapps cannot be embedded.
* Choose **Window behavior** and click **Apply changes** to display the Slit. Each Slit has independent settings.

## Space for maximized windows

In **Settings → Toolbar**, select a toolbar, toggle **Auto-hide** beside **Enabled**, then click **Apply changes**. With auto-hide off, **Window behavior** offers three choices. **Reserve space** keeps maximized windows clear of the entire panel edge. **Stay above maximized windows** leaves the work area intact and displays the panel in front. **Allow windows to cover this panel** puts it behind application windows and above the wallpaper. Auto-hide overrides these choices and reveals the panel above windows. Hover within four pixels of the edge along the toolbar to reveal it in 60 ms. Moving away starts a 110 ms delay followed by a 75 ms slide. Task and tray popups keep the toolbar open.

Toolbars retain their assigned monitor when its hardware identity can be matched. The panel subscribes to compositor changes and keeps unaffected toolbar surfaces and backgrounds during updates. Stacked toolbars on a changed edge are rebuilt together. Clock timers follow the displayed precision.

Place toolbars on any of the four output edges. Use **Task buttons** to filter by minimized state or workspace and choose alignment and maximum length. Include multiple toolbars per output by using Add or Duplicate in the Toolbar tab. The panel uses QtDBus, Qt image plugins and libarchive. It does not require GTK Layer Shell, dbusmenu-gtk3, swaybg, wlr-randr, Pillow or the Python D-Bus modules.

See [display profiles](displays.md) if the TV disconnects and [task previews](tasks.md) for hover behavior.

## Implementation and verification

Source files include [src/settings/settings.cpp](../../src/settings/settings.cpp), [src/shell/panel.cpp](../../src/shell/panel.cpp).

Related checks include [test-desktop](../../tests/test-desktop), [test-standalone](../../tests/test-standalone), [test-features](../../tests/test-features). See the [test guide](../../tests/README.md) for dependencies and scope.
