[All features](../README.md) · [Desktop overview](../desktop.md)

# Focus, Alt+Tab and workspaces

Drag a title bar to the top and release to maximize, or to the left or right edge for half-screen tiling. **Edge snap distance** defaults to 12 pixels. Set it to zero to turn this off. If an older profile saved zero, raise the distance to enable snapping.

A snap preview appears immediately. Crossing a shared edge by less than the snap distance keeps the target on the screen you approached from. Move farther to switch screens. Opposite tiles share a divider and account for the frame and each app’s reported minimum size. If the minimums cannot fit together, NeonBox requests equal halves. Apps that refuse those sizes can still overlap.

In **Settings → Windows**, choose **ClickToFocus** to keep typing in the current window while moving the pointer. **FocusUnderMouse** follows pointer movement. **StrictMouseFocus** also focuses a newly exposed window beneath a stationary pointer. **Raise on focus** determines whether the newly focused window comes to the front.

## Switch windows

Choose **Window switcher** and select **Window thumbnails**, **Text list** or **No overlay**. The thumbnails and text list appear on every usable display. Hold Alt and click a thumbnail or row on any display to focus that window immediately. Releasing Alt after a click keeps the choice. The monitor filter controls the windows in the list, not the location of the overlay. For a local list enable **Only windows on the focused monitor** and clear **Include other workspaces**. Decide whether to skip minimized windows. Temporary raising and outlining help identify the selection.

Hold Alt and tap Tab. Shift reverses direction. Release Alt to accept or press Esc to cancel. If a window still never appears, check [FocusHidden](rules.md).

## Workspaces

Name or add desktops in **Settings → Workspaces**. Use `neonbox-pager` to see the window list or `neonbox-remote workspace 2` to switch to the second workspace. The numbers used in [application rules](rules.md) start at zero.

**Arrange windows** on the desktop menu acts on the focused output and current workspace. Grid, rows, columns, cascade and the four stack layouts respect the usable area. Stack layouts place the focused window opposite the stack. Groups occupy a single cell. Minimized, shaded, fullscreen, sticky and special-layer windows are skipped. Applications can impose a minimum size larger than a cell. Undo restores the preceding geometry and maximization state. It does not reattach a window to a previous snap region.

## Implementation and verification

Source files include [src/settings/settings.cpp](../../src/settings/settings.cpp), [src/shell/main.cpp](../../src/shell/main.cpp), [src/shell/utilities.cpp](../../src/shell/utilities.cpp).

Related checks include [test-features](../../tests/test-features), [test-syntax](../../tests/test-syntax). See the [test guide](../../tests/README.md) for dependencies and scope.

## Edge gaps

Open **Settings → Windows → Edge gaps**. Select a screen, set any combination of top, right, bottom and left gaps in logical pixels, then choose **Apply changes**. The highlighted rectangle previews the area inside the gaps before toolbar reservations. Use **Clear gaps on this screen** to reset all four edges on that monitor.

Maximized and tiled windows respect the gaps and any space reserved by fixed toolbars. A 40-pixel bottom gap and a 30-pixel fixed bottom toolbar leave 70 pixels clear. Fullscreen windows, including detected borderless fullscreen games, can use the entire display. A frameless window that is simply maximized still respects the gaps. Floating windows can still move through the gaps. On smaller resolutions, NeonBox limits gaps to leave room for applications.
