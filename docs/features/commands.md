[All features](../README.md) · [Desktop overview](../desktop.md)

# Run, Pager and remote commands

Open **Run** with Alt+F2 or launch `neonbox-run`. Type an executable name for completion or use **Applications**. For point-and-click window selection open `neonbox-pager`. Click a window to focus it or right-click to move it to a workspace.

## Inspect before targeting

Run these commands as the logged-in user inside NeonBox after installing the launchers.

```sh
neonbox-remote list
neonbox-remote inspect
```

Choose an ID from the current output. For example, if the ID is 12, the first command below activates it. The second sends it to workspace 2.

```sh
neonbox-remote activate 12
neonbox-remote workspace 2 12
```

Window IDs can change after a restart. Use [window rules](rules.md) for persistent placement.

Remote actions include `menu`, `controls` (requires a window ID), `activate`, `min`, `max`, `shade`, `close`, `full`, `stick`, `above`, `below`, `left`, `right`, `move`, `resize`, `mark`, `join`, `next`, `previous` and `detach`. Pass a window ID after the action to target a specific window. The session socket accepts fixed operations only.

For command sequences and window matching see the [Fluxbox reference](../fluxbox.md).

## Implementation and verification

Source files include [scripts/install-tools](../../scripts/install-tools), [src/shell/utilities.cpp](../../src/shell/utilities.cpp), [src/shell/fluxcommands.inc](../../src/shell/fluxcommands.inc).

Related checks include [test-syntax](../../tests/test-syntax), [test-features](../../tests/test-features). See the [test guide](../../tests/README.md) for dependencies and scope.
