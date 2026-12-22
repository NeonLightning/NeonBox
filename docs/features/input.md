[All features](../README.md) · [Desktop overview](../desktop.md)

# Keyboard, pointer and shortcuts

Open **Control Center → Hardware & network → Keyboard and mouse**. Set the primary layout first. If you add a second layout, choose a switch combination that is free in **Shortcuts**. Test both in a text editor.

**Repeat delay** controls the pause before a held key repeats. **Repeat rate** controls how fast it repeats afterwards. Select **Off** to disable repetition. Adjust **Pointer speed** separately from acceleration, left-handed operation and natural scrolling.

## Desktop shortcuts

Open **Settings → Shortcuts → Built-ins** to filter desktop actions, edit a combination or clear a field to disable it. Use names such as `Super+F2`, `Mod4 F2`, `Alt Shift Left` or `XF86AudioMute`. Use **Restore selected** or **Restore all built-ins** to return to the defaults. Choose **Apply changes** to save. Overrides live in `desktopKeys` in `settings.json`.

**Feature off** means that a shortcut also depends on an available locker, a configured snap zone, or the Clipboard or Media switch. Two active built-ins cannot share a combination. **Keys** contains custom bindings and takes priority over built-ins. To change an assignment marked **Assigned in Keys** or **Overridden in Keys**, edit or remove its line there. Clearing a built-in leaves custom lines intact.

Alt+Left and Alt+Right are available to applications by default. To move windows to screen edges with these keys, assign them to **Move to edge**. Super+Left and Super+Right still snap windows. The recovery session has its own fixed shortcuts. Menu navigation, key-mode cancellation and Linux virtual terminal switching are separate from desktop shortcuts.

## Example mouse bindings

The following Fluxbox mouse bindings open the menu on desktop right-click and switch workspaces with the wheel. Check existing bindings before adding entries to `~/.config/neonbox/mouse`.

```text
OnDesktop Mouse3 :RootMenu
OnDesktop Mouse4 :PrevWorkspace
OnDesktop Mouse5 :NextWorkspace
```

See the [shortcut reference](../fluxbox.md#keyboard-shortcuts) for key chains and conditions.

## Implementation and verification

Source files include [src/settings/settings.cpp](../../src/settings/settings.cpp), [src/shell/shortcuts.cpp](../../src/shell/shortcuts.cpp), [src/shell/builtin-keys.inc](../../src/shell/builtin-keys.inc), [src/shell/fluxcommands.inc](../../src/shell/fluxcommands.inc).

Related checks include [test-syntax](../../tests/test-syntax), [test-fluxbox](../../tests/test-fluxbox). See the [test guide](../../tests/README.md) for dependencies and scope.
