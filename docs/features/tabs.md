[All features](../README.md) · [Desktop overview](../desktop.md)

# Tabbed windows and title bars

Middle-drag a title onto another window to group them. Click an inactive tab to select it. Left-drag the selected tab to move the group. Middle-drag a tab onto another tab to swap them or onto empty desktop space to detach it. Choose embedded tabs or any of the four outside edges under **Windows → Tabs**. External tabs can fill the edge or use a maximum length and start, center or end alignment. Tabs switch to the opposite edge or fall back to the title bar when needed. Pointer selection is optional. **Windows → Behavior** controls placement, workspace changes at the screen edges and outline dragging.

Use **Toolbar → Task menu** to enable Group windows of this app, Move tab earlier or Move tab later on each bar. GroupApp collects ungrouped floating windows with the same app ID on the same output, workspace and layer. The target must have a server title bar. Existing groups stay intact.

The shortcut picker includes SendToNextHead, SendToPrevHead, MoveTabLeft, MoveTabRight, Tab, GroupApp, FocusLeft, FocusRight, FocusUp, FocusDown, ShowDesktop, Deiconify, RestoreAll, ArrangeWindows, ArrangeWindowsHorizontal, ArrangeWindowsVertical, ArrangeWindowsStackLeft, ArrangeWindowsStackRight, ArrangeWindowsStackTop, ArrangeWindowsStackBottom, CascadeWindows and UndoArrange. Arrangement commands accept a client pattern, except UndoArrange. ShowDesktop remembers which windows it minimized. Deiconify restores the last minimized window on the current workspace. Use RestoreAll or Deiconify AllWorkspace to restore all of them. Use `neonbox-remote` for the named actions and `build/private/build/neonbox-qt tab 2` to select a numbered tab.

## Title bar

Open **Settings → Windows → Title bar**. Arrange the title and buttons, including the application icon, and choose a height. Check both focused and inactive windows after applying. For artwork and colors see [Theme Maker](themes.md).

Grouping task buttons by application changes the toolbar presentation. To restore programs inside the same window frame, group their actual windows before [saving the session](restore.md).

## Implementation and verification

Source files include [src/settings/settings.cpp](../../src/settings/settings.cpp), [src/shell/main.cpp](../../src/shell/main.cpp), [compositor](../../compositor).

Related checks include [test-session](../../tests/test-session), [test-features](../../tests/test-features). See the [test guide](../../tests/README.md) for dependencies and scope.
