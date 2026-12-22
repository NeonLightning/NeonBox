[All features](../README.md) · [Desktop overview](../desktop.md)

# Quicklinks and commands

Select a toolbar first, then open **Quicklinks**. Choose **Add from menu…** to browse the same categories as the [application menu](menus.md). Drag pins to reorder them. You can also right-click a running task and choose **Pin to Quicklinks** when that action is enabled in **Task menu**.

For a folder shortcut, choose **New command…**, give it a recognizable name and enter the following command on a system with xdg-open.

```sh
xdg-open "$HOME/Documents"
```

Apply changes and click the pin. The folder opens with its registered handler. If it opens in the wrong program, check [default applications](files.md).

**Remove** takes a pin off the selected toolbar. **Delete command** deletes a saved custom command from all toolbars after confirmation. Use **Edit command…** if only its arguments need to change.

Quicklink commands are explicitly entered shell commands. Only use commands you trust. The menu reads installed desktop applications through GIO. Install a terminal and file manager of your choice and adjust Quicklinks to match.

## Implementation and verification

Source files include [src/settings/settings.cpp](../../src/settings/settings.cpp), [src/shell/panel.cpp](../../src/shell/panel.cpp).

Related checks include [test-standalone](../../tests/test-standalone). See the [test guide](../../tests/README.md) for dependencies and scope.
