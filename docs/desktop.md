# Using NeonBox

[Browse all feature guides](README.md) · [Installation](building.md) · [Fluxbox reference](fluxbox.md)

## Control Center

Right-click the desktop and choose **NeonBox → Control Center**, or use **Settings → Session → Control Center**. Search by topic or launch a page with `neonbox-control defaults`, `neonbox-control files`, `neonbox-control drives`, `neonbox-control hardware`, `neonbox-control desktop`, `neonbox-control windows`, `neonbox-control appearance`, `neonbox-control session` or `neonbox-control system`.

**Toolbar** keeps the toolbar selector above Layout, Quicklinks and Task menu. **Windows** includes focus, snapping and title bar controls. **Themes** includes desktop and application styles plus opacity. Workspaces and Wallpaper have their own tabs.

## First login

1. Open [Displays](features/displays.md) and identify the screens. Confirm the arrangement before assigning toolbars or wallpapers.
2. Set [default applications](features/files.md) and check the [application menu](features/menus.md).
3. Set up [toolbars](features/toolbars.md), [pinned applications](features/quicklinks.md) and [tray icons](features/tray.md) for each screen.
4. Choose a [wallpaper](features/wallpaper.md) and [desktop style](features/themes.md). Set [GTK and Qt appearance](features/appearance.md) for application windows.
5. Decide which programs to [start at login](features/autostart.md) and whether to [restore a session](features/restore.md).

The NeonBox submenu below the desktop menu separator contains Settings, Autostart, theme editors, Pager and Clock. Available session tools appear here too. Arrange windows sits directly below NeonBox, followed by Run and Refresh menu.

## Companion programs

For a private build run `build/private/install --user` from the checkout root. For a system-library build in `build/`, use `./scripts/install-tools`. The launcher directory must be on your PATH.

| Program | Usage |
| --- | --- |
| Menu Manager | `neonbox-menus` edits the desktop menu, NeonBox tools, custom commands and application folders. |
| NeonBox Run | `neonbox-run` opens a command prompt with executable completion and an Applications menu. |
| NeonBox Pager | `neonbox-pager` switches workspaces and lists current windows. Click to focus or right-click to move a window to another workspace. |
| NeonBox Clock | `neonbox-clock` opens an optional floating clock without a task button. Drag it to move, click for the date and right-click for analog mode, time zones and the layer menu. Use `--windowed` for a title bar. |
| NeonBox Autostart | `neonbox-autostart` selects applications and eligible XDG autostart entries for the next NeonBox login. Eligible XDG applications start automatically. Custom entries and opt-outs are saved in `~/.config/neonbox/autostart.json`. |
| Wallpaper | `neonbox-setbg IMAGE [fit|fill|stretch|original]` or `neonbox-setroot '#073725' '#111111' vertical`. A single color sets a solid background. Other gradient directions include horizontal and diagonal. |
| Remote | `neonbox-remote list` prints the workspaces and current window IDs. `neonbox-remote workspace 2` switches desktops. Append a window ID to move that window instead. |
| Configuration | `neonbox-update-configs` backs up settings, updates legacy NeonBox style paths and regenerates the compositor and menu files. |
| Session | `startneonbox` starts the installed session from a suitable login console. The existing login screen entry uses the same script. |

See [Run, Pager and remote commands](features/commands.md) for examples.

## Session integration

The panel uses LayerShellQt and Qt Wayland. QScreen provides output geometry. Qt draws the wallpaper and handles image loading. The compositor continues to own the desktop menu and window controls.

StatusNotifierItem apps register with the integrated QtDBus watcher. Device controls use Linux network events and optional NetworkManager, systemd-networkd, BlueZ and UDisks2 services. Toolbars share device listeners.

Hardware tools are chosen from installed programs. Network profiles use NeonBox Network Connections. Sound controls open NeonBox Audio Mixer. Printers can use system-config-printer, KDE or GNOME. Disks opens the native inventory. Choose a network service appropriate to the machine. A networkd-managed adapter can appear in the tray without any editable NetworkManager profile. Left-click for status and right-click to open the connection editor.

NeonBox creates a NeonBox portal preference file only when both backends are installed and no existing NeonBox preference file is present.

For the Debian system-library build, install optional session tools with

```sh
sudo apt-get install --no-install-recommends swaylock xdg-desktop-portal xdg-desktop-portal-wlr
```

If the desktop fails to start, see [Diagnostics and recovery](features/diagnostics.md).
