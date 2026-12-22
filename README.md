# NeonBox

NeonBox is a standalone Wayland desktop with Fluxbox-style menus, configurable per-monitor toolbars, tabbed windows and a theme editor. Choose it from your existing login screen. KWin and Plasma are optional.

NeonBox uses the native C compositor built from labwc 0.8.3 with NeonBox patches. The desktop shell, Settings, Theme Maker, GTK and Qt editors, menu generator and launch helper are compiled C++17. The user session needs neither Python nor Plasma. Python may be used by build tools such as Meson.

[Browse the feature guides](docs/README.md) for setup instructions, examples, troubleshooting and links to the implementation.

## Get started

This repository contains source and package recipes. For a system installation, [build a package](packaging/BUILD.md) and follow the [installation guide](packaging/README.md). The package adds **NeonBox Wayland** and **NeonBox Recovery** to your existing session picker.

For a local build, install the [build prerequisites](docs/building.md) first.

Run these commands from the checkout root. The private build writes to `build/private/` and leaves login manager registration to the installer.

```sh
./build-auto --check
./build-auto
./tests/run quick
```

Keep the private directory together. Use `build/private/install --user` for user launchers or `build/private/install --system` to register a login session. Read the [build and installation guide](docs/building.md) for prerequisites, optional features and recovery.

## Find your way around

| Location | Contents |
| --- | --- |
| [src](src/) | C++ and Qt sources grouped by desktop feature |
| [compositor](compositor/) | labwc patches, native window management code and upstream license |
| [protocols](protocols/) | Wayland definitions used to generate C bindings |
| [assets](assets/) | Signal Green style and default panel layout |
| [native](native/) | Runtime session, portal startup, diagnostics and display manager configuration |
| [scripts](scripts/) | Build helpers, dependency checksums, resource staging and launcher installation |
| [cmake](cmake/) | Qt feature detection and LayerShellQt build configuration |
| [tests](tests/README.md) | Test commands, requirements and isolated fixtures |
| [docs](docs/README.md) | [Installation](docs/building.md), [desktop settings](docs/desktop.md) and [Fluxbox compatibility](docs/fluxbox.md) |
| [ROADMAP.md](ROADMAP.md) | Current priorities, completed work and verification gaps |

## Source map

- **Desktop** — [shell](src/shell/) starts the session UI and renders panels and the tray. [Menus](src/menus/) handles application discovery, menu parsing and the menu editor.
- **Configuration** — [settings](src/settings/) contains Control Center, window rules and diagnostics. [Themes](src/themes/) contains appearance settings, editors and portable backups. [Platform theme](src/platformtheme/) supplies the Qt plugin.
- **Hardware** — [displays](src/displays/) covers layouts and screenshots. [Devices](src/devices/) covers Bluetooth and storage. [Network](src/network/) and [audio](src/audio/) include their standalone tools.
- **Services** — [session](src/session/) handles startup, power, notifications, clipboard and authentication. [Portals](src/portals/) integrates application and file dialogs.
- **Shared code** — [common](src/common/) holds configuration paths and UI helpers. [Checks](src/checks/) contains compiled test routines.

The generated installation keeps the existing runtime layout. Edit the source directories above and rebuild to update it.

## Licensing

NeonBox desktop code and tools use [GPL-3.0-or-later](LICENSE). The separate labwc compositor and its NeonBox extensions use [GPL-2.0-only](compositor/LICENSE). See [component notices and theme restrictions](licenses/README.md) before redistributing any files.
