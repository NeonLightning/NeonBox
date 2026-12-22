[All features](../README.md) · [Desktop overview](../desktop.md)

# Window inspector and rules

Open **Settings → Windows → Window rules**. Choose **Pick on screen** and left-click a window on any monitor. The click selects the window without pressing its controls. Right-click or press Escape to cancel. The picker also closes after 30 seconds. **From open window** includes covered and minimized windows. To start directly from a task, add **Create window rule** under **Toolbar → Task menu**.

Use **Placement** for monitor, workspace, size and position. X and Y are offsets from the monitor’s usable top-left corner, excluding reserved toolbar space. **Behavior** controls the stacking layer, all-workspaces visibility, maximization, fullscreen, shading and focus options. **Use current properties** copies the selected window's state and restored geometry. Review **Rule text** and choose **Insert rule**. **Apply changes** saves the rules for newly opened windows.

`[IconHidden] {yes}` hides task buttons, `[FocusHidden] {yes}` skips Alt+Tab, `[FocusNew] {no}` returns focus to the previous window, and `[Jump] {yes}` switches to the assigned workspace. **Remember → Update on close** records the selected properties for that app when the client unmaps its window. Minimizing keeps the previous values. In a manual rule use `[Close] {yes}` alongside workspace, size, position, layer, sticky, maximized or output. Remember stores updates by application ID.

Existing customized task menus retain their selected entries. Use **Toolbar → Task menu** to add Remember, layers or group controls. Remember records geometry and workspace for future windows in `~/.config/neonbox/apps`. Edit the file under **Windows → Window rules**. Workspace numbers in rules start at zero. For example, to group two applications automatically use

```text
[group]
[app] (class=org.neonlightning.neonbox.clock)
[app] (class=org.neonlightning.neonbox.run)
[end]
```

Remember lets you replace or remove a generated property set for an application. Hand-written rules remain untouched. Use `[Output] {DP-2}`, `[Dimensions] {60% 70%}` and `[Position] (CENTER) {0 0}` within an app rule for output-relative placement. Corner anchors accept offsets from their corner.

Use `neonbox-remote inspect` to see each window ID, group, layer, x, y, width and height. Layer values are 2, 4, 6, 8 (normal), 10 and 12.

## Implementation and verification

Source files include [src/settings/inspector.cpp](../../src/settings/inspector.cpp), [src/shell/main.cpp](../../src/shell/main.cpp).

Related checks include [test-features](../../tests/test-features), [test-fluxbox](../../tests/test-fluxbox). See the [test guide](../../tests/README.md) for dependencies and scope.
