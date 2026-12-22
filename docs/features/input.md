[All features](../README.md) · [Desktop overview](../desktop.md)

# Keyboard, pointer and shortcuts

Open **Control Center → Hardware & network → Keyboard and mouse**. Set the primary layout first. If you add a second layout, choose a switch combination that is free in **Shortcuts**. Test both in a text editor.

**Repeat delay** controls the pause before a held key repeats. **Repeat rate** controls how fast it repeats afterwards. Select **Off** to disable repetition. Adjust **Pointer speed** separately from acceleration, left-handed operation and natural scrolling.

## Example mouse bindings

The following Fluxbox mouse bindings open the menu on desktop right-click and switch workspaces with the wheel. Check existing bindings before adding entries to `~/.config/neonbox/mouse`.

```text
OnDesktop Mouse3 :RootMenu
OnDesktop Mouse4 :PrevWorkspace
OnDesktop Mouse5 :NextWorkspace
```

See the [shortcut reference](../fluxbox.md#keyboard-shortcuts) for key chains and conditions.

## Implementation and verification

Source files include [src/settings/settings.cpp](../../src/settings/settings.cpp), [src/shell/shortcuts.cpp](../../src/shell/shortcuts.cpp), [src/shell/fluxcommands.inc](../../src/shell/fluxcommands.inc).

Related checks include [test-syntax](../../tests/test-syntax), [test-fluxbox](../../tests/test-fluxbox). See the [test guide](../../tests/README.md) for dependencies and scope.
