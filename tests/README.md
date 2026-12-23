# NeonBox test guide

Run `./tests/test-docs` with Python 3.9 or newer to check relative links, heading anchors and code fences without building the desktop.

Run `./tests/test-package` after a private build to check staged permissions, session launchers, desktop entries and linked libraries.

Run tests from the repository root. Each graphical suite starts a disposable desktop or isolated client. Keep generated files under `build/`.

Run `./tests/test-menu-input` with Pillow, wayland-scanner, wayland-client and xkbcommon development files to exercise a 91-entry menu, search, pointer input and full-desktop screenshots on two headless outputs.

Run `tests/test-reopen` against a private build to delay the compositor command socket at login. The test checks previous and saved sessions, a duplicate Autostart entry and preservation of the previous list when no windows map.

## Unified runner

```sh
./tests/run --build quick
./tests/run private
./tests/run --build source
./tests/run borderless session syntax mixer:pipewire
```

With no arguments the runner starts **quick** on an existing build. This covers diagnostics, renderer fallback, user installation, file associations and portable relocation. The portable suite runs recovery and menu tests internally. **private** adds package staging, fullscreen and the full private desktop. **source** runs all eight source-tree sessions. **all** includes both sets, choosers, profile writes, Docker distributions and both mixer backends. Run it only where those prerequisites are available. Use `--list` for individual names.

`--build` runs build-auto first and adds the CMake source build when requested. A failed build stops the run. Suites run serially and continue after individual failures. The runner stores one log per suite and results.tsv under a new build/test-results/run.* directory. The default timeout is 300 seconds per suite. Override with NEONBOX_TEST_TIMEOUT. Exit 1 means a suite failed, 77 indicates explicit skips without failures and 2 indicates a usage error. Optional subchecks such as mixed-scale capture can skip within a passing suite. Review the logs for details.

## Profiling

Use `./tests/profile --gpu /dev/dri/renderD128 --seconds 6` to measure synchronized GLES rendering on an accessible render node. This mode animates one Qt window on each of two headless outputs. Compare compositor CPU across alternating builds at similar client paint rates. Physical scanout, tearing and input latency need separate testing.

Run `./tests/profile --windows 64 --seconds 6` after a private build with Python, PyQt6, pgrep and setsid. The tool runs a disposable two-output Pixman session. It checks the requested window count before each measurement. It emits JSON for idle, loaded and post-close states. CPU is a percentage of one core over the selected interval. RSS is resident memory per process and includes shared pages. Inspect latency includes starting the command-line client. Compare repeated runs on the same system. `panel_start_ms` measures time to the panel PID file with a 20 ms sampling interval. It excludes login-manager time and does not measure first paint. `fds` counts open file descriptors.

- `tests/profile --windows 64 --seconds 4 --cycles 100` changes titles and hides and shows one window every cycle. The two 85 ms pauses give the compositor and panel time to process separate events. The JSON includes CPU and memory during changes and after settling.
- `tests/profile --windows 40 --seconds 2 --batches 20` opens 20 separate clients sequentially, confirms each window count through a pager subscription, waits for the client to exit and records memory and descriptor counts. Compare the first settled batch with the last. A hidden window can retain client buffers until its process exits.
- `tests/profile-theme` measures eight offscreen generations with four gradient types. It checks that all expected menu and title images exist and that the PNGs stay identical within a run. Compare the aggregate checksum across revisions using the same Qt build and system.

Keep workloads separate when comparing timings. These tests cover software rendering and short-lived clients. Physical display latency, GPU throughput and multi-day memory growth need separate measurements.

## Private build

```sh
./build-auto
./tests/test-portable
./tests/test-private
```

| Test | What it exercises |
| --- | --- |
| `test-portable` | Starts with `test-recovery` and `test-menu`, then checks assets, XDG paths, displays and screenshots |
| `test-private` | Relocated session, portal, audio, power, tray, networking and Qt integration |
| `test-user-install` | Unprivileged installation and launcher paths containing spaces |
| `test-doctor` | Missing binary and library guidance using a mock installation |
| `test-renderer` | Software rendering fallback and explicit renderer choice |
| `test-borderless` | Fullscreen edges on two outputs with a PyQt6 Wayland client. Set `NEONBOX_TEST_EDGE_GAPS=1` to include four edge gaps and a fixed toolbar on each output. |
| `test-choosers` | File and application choosers with Xvfb, xdotool and Python D-Bus |
| `test-associations` | Default programs and custom file extensions |
| `test-profile-writes` | Network helper in a disposable filesystem with bubblewrap |
| `test-mixer pipewire` or `test-mixer pulse` | Device selection, mute and volume on temporary audio servers |
| `test-distributions` | Read-only Docker images with a temporary runtime, as described in [building](../docs/building.md) |

## Source-tree sessions

The remaining tests run `build/neonbox-qt` directly. Build it with the system Qt and LayerShellQt development packages. The tests prefer the matching private compositor built by `./build-auto` and fall back to the user-installed compositor. Set `NEONBOX_BINARY` to override the path.

```sh
cmake -S . -B build -G Ninja
cmake --build build
./tests/test-standalone
```

The virtual pointer tests discover the XML from the private wlroots build. Set `POINTER_XML` when using a different copy. Shared fixtures and isolated test clients live in `tests/helpers/`. Embedded checks compiled into NeonBox live in `src/checks/`.

### Additional requirements

Run `./tests/test-desktop` with wl-clipboard, wlrctl, wlr-randr and gdbus. It uses a temporary Wayland session with simulated audio and media actions. It exercises clipboard privacy flags and favorites, the 39/40 pixel crossing boundary, both monitor orientations, asymmetric tiling and Fluxbox movement.

With the compositor and grim installed, run `./tests/test-standalone` in the checkout. The test creates a private D-Bus session and a temporary home with two headless Wayland outputs. It checks tray registration and icon resolution, the menu, settings, panel reload, editor installation and activation, ZIP round trips, theme previews and independent toolbar configuration. With wlrctl installed it also tests both reveal edges using a virtual pointer on the private headless display. Set KEEP=1 to retain the screenshots and logs. Physical Bluetooth devices, USB hardware and wireless connections require separate hardware tests.

Run `./tests/test-session` with Kate and Konsole installed to check tab order and focus across three isolated logins. It simulates an interrupted login with an empty application list, kills the panel to check recovery without losing either window, then restores two instances on different screens and workspaces. It also checks shared audio events on two toolbars with a simulated audio stream. The display tests in `./tests/test-features` include disabling and enabling an output and removing and reconnecting a virtual TV.

Run `./tests/test-features` with wlrctl and grim for isolated tests of rules, layers, grouping, shortcut chains, modes, menus and vertical panels. Set `POINTER_XML` to the path of `wlr-virtual-pointer-unstable-v1.xml` to exercise actual title dragging, movement and resizing. Without the protocol file the test uses remote grouping.

The upstream compositor license is in [compositor/LICENSE](../compositor/LICENSE).

Run `./tests/test-handover` with PyQt6 and the virtual pointer setup to check two compositor replacements. The test verifies the socket inode, fresh compositor PIDs and a surviving text editor that receives clicks and updates its unsaved buffer after each reconnect.

Run `./tests/test-xproperties` separately after `NEONBOX_XWAYLAND=1 ./build-private`. It needs XWayland and XCB development files. Temporary XCB clients test string and numeric properties, a Steam-style login dialog on two outputs, repeated maximize and restore requests and first launch maximized. They use the isolated X server.

Run `./tests/test-compatibility` with the same virtual pointer setup, grim and PyQt6 to check titlebar, grip and handle pixels, diagonal resizing, focus exclusions, filtering, resource writes, keyboard commands, shell restart and stationary mouse focus.

The syntax suite also needs the virtual keyboard XML beside the pointer XML or set via `KEYBOARD_XML`, plus libxkbcommon development headers. A dedicated test keyboard keeps the virtual seat present while Qt receives command text.

Run `./tests/test-syntax` to exercise pointer bindings, conditional commands, menu invocation, window matching, workspace edits, resources and dynamic bindings in a temporary profile.

Run `./tests/test-fluxbox` in the VM with the same virtual pointer protocol XML as test-features. This starts a private two-output session for detached menus, menu syntax, filtered window actions and keyboard controls.

## Game sessions

These optional checks use real games, two 1280×720 headless Wayland outputs and a fresh home. They require a private build, Python with PyQt6, and the named games and data. They run separately from `tests/run all`. The repository does not include games or data files.

```sh
./tests/game openttd
FREEDOOM_WAD=/usr/share/games/doom/freedoom2.wad ./tests/game freedoom
```

- OpenTTD starts a new map with seed 42 and an 800×600 window. Install OpenGFX. Set OPENTTD to an absolute executable path and OPENTTD_DATA to the directory containing baseset and lang for an unpacked installation. GAME_VIDEO defaults to sdl-opengl.
- Chocolate Doom starts Freedoom Phase 2 on MAP01 in fullscreen. Set CHOCOLATE_DOOM to the executable path if needed. GAME_LIBS optionally sets the game process's library search path.
- Pixman is the default compositor renderer. To exercise a specific GPU use `GAME_RENDERER=gles2 WLR_RENDER_DRM_DEVICE=/dev/dri/renderD129 ./tests/game openttd` with the correct render node for that machine. Check the game's actual OpenGL device in game.log.
- Each run saves logs and per-screen PNGs in its own build/game-* directory. The test waits for a rendered scene and checks compositor state, window size, toolbar visibility on both outputs, moving the window, switching away and back, and restoring the original size. A blank startup frame cannot pass on geometry alone.

These runs exercise native Wayland presentation with audio disabled. Physical scanout, frame pacing, adaptive sync, prolonged play, Proton, XWayland and games using their own borderless mode need separate checks.


### Console artwork

Run `tests/test-console-icons build/private build/console-icons.png` with Python Pillow and DejaVu Sans Mono. It compiles all five shipped console themes in temporary profiles, checks button dimensions and distinct glyphs in four states, and renders a comparison sheet. Supply `/opt/neonbox` as the first argument to check a system package.
