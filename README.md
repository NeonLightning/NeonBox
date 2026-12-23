# NeonBox

## [Screenshot gallery](docs/screenshots/README.md) · [Download themes](https://github.com/NeonLightning/NeonBox/releases/download/console-themes-v3/NeonBox-All-v3.zip) · [Download](https://github.com/NeonLightning/NeonBox/releases/tag/v0.1.5) · [Install](packaging/README.md)

NeonBox is a standalone Wayland desktop with Fluxbox-style menus, configurable per-monitor toolbars, tabbed windows and a theme editor.

**[Desktop context menu](docs/screenshots/desktop.png)** · **[Taskbar context menu](docs/screenshots/task-menu.png)** · [Control Center](docs/screenshots/control-center.png) · [Settings](docs/screenshots/settings.png) · [Theme Maker](docs/screenshots/theme-maker.png)

### Desktop context menu

Right-click the desktop to browse applications and open the NeonBox tools. In the current source, type to search across folders or scroll long menus with the wheel or keyboard.

![Cascading desktop menu with the NeonBox submenu open beside toolbar settings](docs/screenshots/desktop.png)

### Taskbar context menu

Right-click a task to pin it to Quicklinks, move or resize its window, or create a window rule.

![Taskbar context menu in P1 Phosphor](docs/screenshots/task-menu.png)

**[Browse the full screenshot gallery](docs/screenshots/README.md)**

NeonBox uses the native C compositor built from labwc 0.8.3 with NeonBox patches. The desktop shell, Settings, Theme Maker, GTK and Qt editors, menu generator and launch helper are compiled C++17. The user session needs neither Python nor Plasma. Python may be used by build tools such as Meson.

[Browse the feature guides](docs/README.md) for setup instructions, examples, troubleshooting and links to the implementation.

## Get started

[Download NeonBox 0.1.5 for Linux x86-64](https://github.com/NeonLightning/NeonBox/releases/tag/v0.1.5) and follow the [installation guide for your distribution](packaging/README.md). The package adds **NeonBox Wayland** and **NeonBox Recovery** to your existing session picker.

**Steam and X11 apps** use XWayland in all 0.1.5 packages. [Upgrade instructions](packaging/README.md#steam-and-xwayland) explain how to start a fresh session.

On **Arch Linux or CachyOS**, download the [pacman package](https://github.com/NeonLightning/NeonBox/releases/download/v0.1.5/neonbox-0.1.5-1-x86_64.pkg.tar.zst) and [SHA256SUMS](https://github.com/NeonLightning/NeonBox/releases/download/v0.1.5/SHA256SUMS) to an empty directory. From that directory run

```sh
sha256sum --check --ignore-missing SHA256SUMS && sudo pacman -U ./neonbox-0.1.5-1-x86_64.pkg.tar.zst
```

Log out and choose **NeonBox Wayland** in the session picker. Your existing desktop stays available.

## Included themes

All full packages include **Green Screen, P1 Phosphor, VT Mint, Red Screen and Blue Screen**. Each has a desktop style, window buttons, desktop icons, Qt palette, KDE color scheme and GTK 3 and 4 themes. The packages also include the Neon Wire and Neon Console Qt styles and GothicNoir cursors.

[![Five rows of terminal icons](docs/screenshots/terminal-icons.png)](docs/features/appearance.md#desktop-icons)

In **Settings → Themes → Style and applications**, set **Desktop icon theme** to **Follow console style** or pick one color. Choose **GothicNoir** separately under **Cursor theme**. [View the selector](docs/screenshots/desktop-icons-settings.png) · [Install themes separately](packaging/themes/README.md)

## Screenshots

**[Compare the five desktops](docs/screenshots/README.md#five-desktops)** · [Dolphin and GTK](docs/screenshots/README.md#dolphin-and-gtk) · [Settings tabs](docs/screenshots/README.md#toolbars) · [Theme installation](packaging/themes/README.md)

| Green Screen in Dolphin | Blue Screen desktop |
| --- | --- |
| ![Dolphin with the green KDE scheme](docs/screenshots/green-dolphin.png) | ![Blue desktop with cascading menu](docs/screenshots/blue-demo.png) |

| Control Center | Menu Manager |
| --- | --- |
| ![Desktop tools in Control Center](docs/screenshots/control-center.png) | ![Reordering desktop menu entries](docs/screenshots/menu-manager.png) |
| **Themes and application colors** | **Theme Maker** |
| ![Green Screen preview and GTK and Qt options](docs/screenshots/themes.png) | ![Editing window button icons by state](docs/screenshots/button-icons.png) |

[Explore Settings, task previews, shortcuts and the GTK and Qt editors](docs/screenshots/README.md)

## Build from source

To [build a package](packaging/BUILD.md) or run a local build, install the [build prerequisites](docs/building.md) first.

Run these commands from the checkout root. The private build writes to `build/private/` and leaves login manager registration to the installer.

```sh
export NEONBOX_XWAYLAND=1  # Omit for a Wayland-only local build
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
| [assets](assets/) | Desktop styles, Qt palettes and default panel layout |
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
