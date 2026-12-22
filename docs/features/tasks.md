[All features](../README.md) · [Desktop overview](../desktop.md)

# Task buttons and previews

Under **Settings → Toolbar**, pick the toolbar before changing **Task buttons**. Start with **This screen**, then choose the workspace and minimized-window filters. If a window is missing, check the filters and the [IconHidden rule](rules.md) before recreating the toolbar.

**Task menu** edits the actions on right-clicked task buttons. Enable the actions you need and apply. **Restore all actions** resets the selection. The [title-bar menu](menus.md) has a separate list.

Drag a task button past another button to reorder it. Groups move as a unit. Each toolbar keeps its own order for the current session. **Send to monitor** moves a window and its tabs together. It is available in the title bar menu, Window controls, Pager and the configurable task menu. The remote equivalent is `neonbox-remote output CONNECTOR [WINDOW_ID]`.

## Hover or select

In **Toolbar → Task buttons**, enable previews and choose a hover delay and width for each toolbar. The default delay is 550 ms. Hold the pointer over a thumbnail for one full second for temporary focus. Leaving restores focus and returns a previously minimized window to its minimized state. Click to keep the selected window active or right-click for its task menu. Grouped tasks have separate thumbnails. Scroll to reach more members.

The compositor renders each requested client surface into a small offscreen buffer. No preview files are written. If a client has no readable texture the panel shows its icon. The panel receives task changes from the compositor, reuses buttons when group membership is unchanged and checks the connection every 2.5 seconds.

## Implementation and verification

Source files include [src/shell/panel.cpp](../../src/shell/panel.cpp), [src/settings/settings.cpp](../../src/settings/settings.cpp), [compositor](../../compositor).

Related checks include [test-features](../../tests/test-features), [test-standalone](../../tests/test-standalone). See the [test guide](../../tests/README.md) for dependencies and scope.
