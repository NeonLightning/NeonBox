# NeonBox work order

## Next step — freeze screenshots before choosing the target

Freeze all displays as soon as the screenshot shortcut is pressed, including open menus and transient UI. Then let the user choose the whole desktop, one screen, a window or a region from that frozen frame. Keep the picker out of the image and discard the snapshot on cancellation.

## Then — implement the Slit

Build a dedicated Wayland dock for independently configurable widgets and application modules. Support adding, removing and reordering modules, changing their settings, choosing an output and edge, and controlling size and stacking. Keep it separate from ordinary toolbars. The former toolbar preset has been removed.

## Changes in v0.1.5

The Themes page now previews and selects desktop icon sets. Five terminal icon sets can follow the active console style or use a fixed color.

## Changes in v0.1.4

Distribution packages and separate console theme ZIPs include GothicNoir cursors with white borders on black shapes.

Session restoration waits for a valid panel inventory and retries delayed subscriptions. A failed login with no mapped applications preserves the previous session list.

Login now runs the enabled KWallet PAM helper before restored applications. The tray keeps the running Wallet Manager accessible even in its passive state. Confirmed virtual output positions follow the matching login profile.

Distribution builds require XWayland for Steam and other X11 clients. Direct source builds keep it optional. XWayland dialog placement honors user position hints and centers login dialogs on one output. The XCB tests cover maximize and restore.

Desktop menus scroll by wheel or keyboard, support type-to-search across folders and allow a full-desktop screenshot while open. Themes includes a cursor theme and size selector.

The bundled GLES renderer can sleep on GPU completion fences when `sync-render` is enabled. The original completion barrier remains the fallback. Use `tests/profile --gpu` for repeatable two-output measurements.

## Changes in v0.1.3

Alt+Tab accepts clicks on thumbnails and rows and appears on every usable monitor.

Green Screen is the default. Packages contain only the five console themes.

Local Arch revision 7 adds five matching KDE color schemes and GTK 3 and 4 themes. The gallery covers all five desktops, Dolphin and Settings. Separate theme ZIPs include the artwork and a user installer.

Local Arch revision 6 replaces the simple line buttons with pixel artwork in four states.

Local Arch revision 5 includes P1 Phosphor and VT Mint desktop styles plus editable titlebar controls and submenu arrows for all five console colors.

Local Arch revision 4 adds matching Red Screen and Blue Screen desktop styles and Qt palettes.

Local Arch revision 3 adds the Green Screen desktop style, Neon Console and Neon Wire Qt styles, and three green palettes. The tray follows an existing StatusNotifierWatcher across panel restarts.

Use KWallet on demand for the Secret portal when it is the only installed provider. Keep explicit portal choices and leave wallet unlocking to KDE.

## Changes in v0.1.2

Enter and keypad Enter navigate highlighted folders and activate menu entries. A headless test covers both keys across two nested folders.

The desktop shortcut editor now lists built-in actions, supports reassignment and disabling, and saves a pending key entry on Apply. Alt+Left and Alt+Right are free for application history by default.

## Changes in v0.1.1

Local Arch revision 9 refreshes decorations when Theme Maker overwrites the active personal theme. Button previews reflect generated icons, custom artwork and hover fallback.

Local Arch revision 8 keeps GTK and Qt preferences global by default. Themes → Style and applications can restore independent choices per desktop theme. Existing associations are preserved.

Local Arch revision 7 adds independent edge gaps per display in Windows settings. It also preserves client maximize requests sent during fullscreen so Qt windows can return to the reserved work area. Fixed toolbars still support reserving space, overlaying windows or sitting behind them. Monitoring widgets remain available on ordinary toolbars.

Local Arch revision 5 sizes horizontal and vertical trays from visible icons, including applications that register after login.

Local Arch revision 4 reveals Quicklinks on pin, previews snaps immediately and shares a divider between opposite tiles.

Local Arch revision 3 updates matching login profiles when the primary display changes, adds Print Screen and Super+Shift+S, and includes opt-in synchronized GLES rendering for mixed GPU testing. Physical output flicker still needs verification.

Local Arch revision 2 enables eligible XDG login entries, keeps toolbar removals and output choices, routes notifications to the primary display and enables edge snapping by default. The compositor adds a continuous title-bar input area and an optional named virtual output. Sunshine can stream a dedicated virtual output. Check title-bar hover and overlap on physical displays after a fresh login.

## Local packages and login sessions

Version 0.1.3 has [packages](packaging/README.md) for Arch and CachyOS, Debian, Ubuntu, Devuan, Fedora, Tumbleweed, Alpine, Void glibc, Gentoo and NixOS. On v0.1.0, Debian SDDM launched normal and recovery sessions and retained the previous entries after removal. See the package guide for the verification matrix and remaining Gentoo, NixOS and graphical login checks. [Release v0.1.3](https://github.com/NeonLightning/NeonBox/releases/tag/v0.1.3) includes Linux x86-64 downloads, checksums and a source bundle.

## Performance and stability pass

The six requested steps preceded local packaging. The first public release covers Linux x86-64.

1. **Profiling** — Added panel startup, CPU during window changes, process descriptor counts, repeated client exits and an offscreen theme benchmark. See [test commands](tests/README.md).
2. **Event-driven updates** — The pager subscribes to compositor events with a 30-second resync. Up to 16 read-only subscribers receive push updates. The panel coalesces queued inventories and keeps unaffected task widgets when membership changes.
3. **Rendering** — Shared toolbar textures, partial preview repainting, gradient calculations outside the inner pixel loop and inherited decoration handling reduce repeated work. On CachyOS, median generation time for the gradient fixture fell from 105.47 to 77.31 ms across eight runs per revision. All generated PNGs matched byte for byte.
4. **Memory** — Each toolbar caches up to 2 MiB of texture pixels and 128 application icons. Previews retain frames for visible members only. Across 20 independent batches of 40 windows, panel RSS grew 0.49 MiB from batch 1 to 20 on both hosts. Panel descriptors stayed at 24 on CachyOS and 27 in Debian. Compositor descriptor counts changed from 44 to 46 and 40 to 42 respectively. These short tests cannot rule out long-session leaks.
5. **Stability** — Tested window churn, grouping and task order, temporary previews, display reconnection and mirroring, configuration changes, shell recovery and compositor replacement on isolated outputs. Physical hotplug and extended hardware sessions remain unverified.
6. **Dependencies** — Removed the direct Qt SVG build dependency while keeping SVG decoding through Qt's image plugin. Linux builds omit unused direct library links. The expanded dependency scan resolved 18 components on each system. The bundled Qt compatibility SDK and other distributions have not been retested in this pass.

### Measurements

Two headless Pixman outputs, 64 windows, 100 title and visibility cycles with a 4-second idle sample per phase. CPU is a percentage of one core. Panel start measures time to the PID file. The table compares the baseline with a repeat after optimization.

| System | Panel CPU during changes | Compositor CPU during changes | Panel start |
| --- | ---: | ---: | ---: |
| CachyOS | 30.79% → 5.53% | 19.85% → 18.22% | 230 → 231 ms |
| Debian VM | 38.06% → 6.71% | 20.11% → 21.18% | 255 → 255 ms |

Panel CPU decreased consistently. Other post-change samples ranged from 5.88% to 8.61% on CachyOS and measured 6.37% in the VM. Compositor CPU varied, including one 34.79% CachyOS sample. No consistent compositor or startup speedup was established.

## Previous work order

**1 → 2 → 4 → 5 → 6 → 7 → 8** — unified builds and tests, portability, fullscreen, crash recovery, Fluxbox compatibility, profiling, licensing and attribution.

### Results

- **1.** `tests/run --build quick` builds the desktop, records per-suite logs and exit statuses, and supports source and private suites. See [test groups and profiling](tests/README.md).
- **2.** Build selection checks archive tools, scanner availability, SDK development dependencies and XWayland option values. System-specific hardware and additional distribution boots remain open below.
- **4.** A pair of 100% and 125% virtual displays passed borderless and explicit fullscreen, restoration and isolation checks. See the native game results below. Proton and XWayland remain unverified.
- **5.** An isolated compositor termination preserved grouped window state. Recovery now checkpoints a restored session before consuming its backup. Clients still disconnect on compositor failure.
- **Screenshots.** Desktop, output, client-only window and region captures passed on Debian, including cancellation and a scaled client. See [capture controls](docs/features/capture.md).
- **6.** Fluxbox external tab placement now accepts all 12 edge and alignment names. Syntax tests cover embedded and external modes, aligned placement and invalid input.
- **7.** Debian VM, two Pixman outputs, 6 seconds per phase with `tests/profile --windows 64 --seconds 6`. Idle to 64 windows changed panel RSS from 64.96 to 66.54 MiB and compositor RSS from 46.80 to 48.75 MiB. Both stayed at the loaded RSS after closing the clients. Each used 0.17% of one core during the loaded interval. These are short baseline samples.
- **8.** [License scope and notices](licenses/README.md) cover the original desktop and separate compositor. Use `NEONBOX_LOCAL_THEMES=0` to omit third-party themes from a private build. Resolve third-party artwork permissions and verify SDK source and notices before distribution.

### Fluxbox compatibility follow-up

1. **Window decorations** — Tiny and Tool use separate title and button masks. Borders and the bottom resize handle can be enabled independently. The window rule editor includes new presets.
2. **Window filtering** — Added focused-property shorthand, numeric layers, application ID, visibility, decoration and tiling filters. Group cycling tests matches before skipping duplicate groups.
3. **Configuration** — Live toolbar resources target existing bars by number and validate changes before writing.
4. **Keyboard** — Added SetTitle with reset, SaveRc and a shortcut for shell restart.
5. **Restart** — The supervisor replaces the shell without repeating login startup. The Wayland compositor and its clients stay alive.
6. **Mouse focus** — StrictMouseFocus follows stacking changes beneath a stationary pointer.

[Compatibility commands and limitations](docs/fluxbox.md#window-controls-and-live-configuration) describe the supported subset. The two-output Debian VM passed `tests/run compatibility syntax fluxbox session features` across isolated runs. CachyOS passed all seven private suites. The follow-up below extends this coverage.

### Compositor replacement and Fluxbox differences

1. **Replacement** — A persistent listener supports confirmed NeonBox-to-NeonBox replacement. Two compositor PID changes preserved an editor process, its unsaved text and pointer input in the Debian VM. Clients need reconnect support. XWayland clients and arbitrary replacement managers cannot be carried across.
2. **Resize grips** — Added diagonal grips and theme controls for handle height and active/inactive colors. Verified colors and diagonal resizing in the VM.
3. **X properties** — Optional XWayland builds support `@PROPERTY` filters. A real XCB client matched WM_CLASS and a custom CARDINAL on CachyOS. The default build remains Wayland-only.
4. **Focus** — Added per-window mouse and click overrides. Tested both exclusions and explicit activation. X11 event masks remain platform-specific.

Physical display handover and reconnect behavior across other application toolkits remain unverified. See [replacement and limits](docs/fluxbox.md#replacing-the-compositor).

### Native game results

- [Game checks](tests/README.md#game-sessions) exercised OpenTTD 16.0 with OpenGFX 8.0 on CachyOS using Intel UHD 630 and GeForce RTX 3060 OpenGL. Chocolate Doom 3.1.0 with Freedoom 0.13.0 started MAP01 in the Debian VM. Both passed scene, toolbar, monitor transfer, workspace return and 800×600 restoration checks with two 1280×720 virtual outputs.
- The NVIDIA headless compositor offered packed 24-bit BGR888. Capture now accepts both 24-bit RGB layouts and checks stride by format. The NVIDIA retest passed. Headless GPU logs still report unavailable backend DRM file descriptors for DMA-BUF feedback. Physical scanout, latency and VRR are untested.

## Repository layout

The [project map](README.md) covers the feature directories and build entry points. The [test guide](tests/README.md) covers the isolated suites and their prerequisites. The source layout changed while installed session paths stayed the same.

## Compatibility order

**4 → 5 → 7 → 8 → 15**

1. Mixed display scales and rates, VRR, HDR capabilities and reconnect behavior.
2. Flexible session installation and user-only launchers.
3. Minimal build dependencies.
4. Alternative distributions and read-only environments.
5. Runtime dependency recovery and installation guidance.

### Compatibility results and follow-up

- **4.** Mixed fractional scale, nearest refresh selection, VRR protocol detection and per-monitor HDR capability reporting. Two virtual displays passed scale, move and restore checks. Synthetic checks cover a 143.98 Hz reconnect profile, VRR state and PQ/HLG metadata. Output remains SDR. Verify physical variable refresh, mixed monitor timings and the Sony TV reconnect on DP-2. HDR rendering requires a compositor and renderer upgrade.
- **5.** User-only and system registration, custom session and launcher directories, sudo/doas selection and optional helper installation. User launchers started a real headless session from a path containing spaces. Greeter discovery is distribution-specific.
- **7.** PAM and sd-bus are optional when building without the bundled locker and screencast backend. A reduced build without those two, NetworkManager, Polkit and private Qt integration passed the portable test on CachyOS.
- **8.** Read-only Alpine 3.22, Void glibc, Gentoo stage3, openSUSE Tumbleweed and Nix container checks passed diagnostics, two-output reconfiguration, Qt Control Center and screenshot capture with a temporary host runtime. Bare images lacked the loader or Qt. Native musl, a complete NixOS login and immutable desktop boots are still unverified.
- **15.** Diagnostics now supplies a read-only recovery guide with a shell entry point when Qt is unavailable. Missing binary and library simulations passed. Full private and portable tests passed on CachyOS and Debian 13.

## Borderless fullscreen

Implemented automatic detection for native Wayland windows, a per-app opt-in for maximized windows and a per-app exclusion. Two-output screenshot checks passed on CachyOS and Debian for launch, resize, manual exit, maximize, rule overrides and explicit fullscreen. Game-specific borderless modes, XWayland and physical mixed-scale displays remain unverified.

## Current portability order

**9 → 3 → 1 → 5 → 2 → 7 → 8 → 9**

1. Build prerequisites and automatic dependency fallback.
2. iwd, VPN and persistent network profiles.
3. PipeWire without libpulse.
4. Removable devices without UDisks2.
5. XDG directories with explicit overrides.
6. Graphics detection and fallback.
7. Fallback fonts and icons.
8. Repeat the build dependency audit with all features in place.

### Results and limits

- The final dependency check passed with libseat, libarchive and libpulse hidden from pkg-config. An offline CachyOS build linked private libseat and libarchive and used native PipeWire for the mixer and helper. Debian tested both audio backends with virtual devices.
- The remaining host requirements include the build tools, ar and xz, PAM headers, sd-bus, input, graphics and text libraries. The full build checks for PipeWire 0.3.62 or selects the compatibility SDK. The SDK is x86-64 only. Runtime services and drivers still come from the system.
- CachyOS, Debian 13 and Ubuntu 22.04 passed the portable and private desktop tests. Automatic selection used GLES2 on CachyOS and Pixman in both VMs. The renderer failure test verified software recovery and explicit override handling. Physical GPU resets remain untested.
- Tests covered missing system fonts and icons, custom XDG paths with spaces, restoring to another data directory, removable-drive permission filtering, simulated iwd discovery and isolated writes to all three network formats. Verify physical Wi-Fi association, VPN activation, rebooting with saved profiles and mounting real removable media separately.

## Previous distribution portability pass

**1 → 3 → 4 → 5 → 6 → 7 → 8 → 11 → 12**

- 1. Independent login, seats, power and user service discovery.
- 3. Standalone wireless networking.
- 4. IPv6, additional network configuration formats and a C++ helper.
- 5. Consistent private Qt runtime and LayerShellQt compatibility.
- 6. Automatic dependency checks and private builds.
- 7. System authentication discovery and testing.
- 8. XDG application discovery with explicit hardcoded paths still allowed.
- 11. Failed startup and compositor recovery.
- 12. Fedora and non-systemd distribution tests.

### Verification and remaining limits

- CachyOS, Debian 13 and Ubuntu 22.04.5 passed the private desktop suite. The compatibility SDK can omit the host plugin. One Ubuntu-built x86-64 executable passed `tests/test-portable` on Ubuntu, Fedora 44 Cloud and Devuan 6 Excalibur with SysV init and elogind. The new guests exercised the runtime only. Checks cover a minimal recovery login with broken user XML, bus bootstrap, XDG menus, two virtual outputs and a screenshot. Physical seat acquisition, display-manager entry selection and suspend remain unverified.
- The Debian VM account authenticated through the installed swaylock PAM service. The Power tests cover a missing session ID using GetSessionByPID. Real Polkit approval and password entry on the lock surface still need interactive checks.
- Standalone wpa_supplicant supports open and personal WPA networks. The mock bus checks service selection. Test association on a physical adapter and check whether its daemon supports saving. NetworkManager retains priority when running.
- The C++ network helper emits networkd, Netplan and ifupdown profiles. Netplan accepted static dual-stack configuration on Ubuntu. The installed-helper test saved and removed a file in a disposable filesystem. Verify a real override after reboot on a disposable link. Direct saves target networkd only.
- Custom AppDir files, flat legacy directory entries, explicit menu paths and inline Menuname entries are covered. Full legacy KDE category reconstruction and inline headers are still partial. Recovery is a separate authenticated login with automatic locking disabled.

## Earlier portability work

**2 → 7 → 5 → 4**

1. Diagnostics for services, missing components and fallbacks.
2. Authentication and lock readiness.
3. Persistent networking without NetworkManager.
4. Qt compatibility and optional private interfaces.

The desktop now includes Control Center diagnostics and JSON output, shared authentication discovery, networkd Ethernet overrides with Netplan export and a public Qt fallback. See the newer verification notes above.

## Previous portability priorities

Work in this order. Verify each change on Debian, CachyOS and Ubuntu 22.04.

1. Full desktop compatibility with Ubuntu 22.04 LTS, including a private build of missing dependencies, two-output tests and a Wayland login.
2. Detect optional services at runtime and support alternative backends. Keep the shell usable with individual services missing.
3. Native Qt platform theme integration.
4. Native power management, idle handling and screen locking.
5. Native mixer with PipeWire support. Keep PulseAudio compatibility and skip Weir.
6. Native XDG menu handling that preserves user categories and ordering.
7. Complete the NeonBox desktop portal, including file and application choosers.
8. Disk management.
9. Portal follow-ups.
10. Session recovery.
11. Accessibility.
12. Performance.

Printer management and a separate greeter remain deferred.

### Optional services progress

- Network connections now work with or without NetworkManager. The tray follows kernel interface and address events. The profile editor is optional at build time. Systemd-networkd offers renew and reconfigure actions for managed links.
- CachyOS detected NetworkManager. Debian detected NetworkManager alongside a networkd-managed link. Ubuntu 22.04 detected its networkd link with the editor omitted. The isolated service tests cover missing services and unmanaged links. Live lease renewal and configuration changes remain untested.
- Without UDisks2 the tray and Removable drives page read Linux block devices and mount points. The Ubuntu VM detected QEMU USB insertion, a read-only ext4 mount with spaces in the path and removal. The fallback opens existing mounts. Mounting, automatic mounting and safe removal still require UDisks2.
- Isolated tests cover service loss and restart for BlueZ and UDisks2, switching between WirePlumber and PulseAudio, and filtering internal disks, empty floppy slots and protected mounts. Physical pairing and live audio hardware changes remain unverified.

### Qt platform theme

- The session uses the native NeonBox Qt 6 platform theme. Existing qt6ct palette files and font preferences remain readable. Rebuild after Qt changes. Widget style changes can require an application restart.
- The isolated Wayland tests verified live palette changes and restoration in a separate application on CachyOS Qt 6.12.1, Debian Qt 6.8.2 and both Ubuntu Qt 6.2.4 and the private Qt 6.8.3 runtime.

### Power management and screen locking

- The supervisor owns Wayland idle timers, display power, login1 suspend coordination and lock requests. Settings apply live. The private build no longer needs swayidle or wlopm. The PAM-enabled swaylock backend still draws the lock screen and handles credentials.
- Tests cover two virtual outputs, live timer changes, actual Wayland lock readiness and simulated login1 sleep and resume. Physical power transitions and PAM credential submission remain untested.

### Audio

- Native Qt mixer built and desktop regression checks passed on CachyOS, Debian 13 and Ubuntu 22.04. Switching default inputs and outputs, adjusting volume and muting passed with virtual PipeWire devices on Debian and PulseAudio devices on Ubuntu. Physical hardware remains untested.

### Native XDG menus

- Replaced libgnome-menu with a Qt reader. The desktop, Menu Manager and app pickers share the ordered tree. Existing saved folders and hidden applications take precedence. GIO still supplies standard desktop entries and launching.
- Run `./tests/test-menu` for nested merged menus, folder moves, layout order, separators, visibility, saved edits and the no-menu fallback. The newer portability pass extends AppDir and inline handling.
- Private builds, menu tests and desktop regression checks passed on CachyOS, Debian 13 and Ubuntu 22.04. CachyOS and Debian used installed Plasma menus. Ubuntu exercised category discovery without a menu file.
- Optional application and folder icons use the compositor menu renderer. The Menu Manager test covers missing icon preferences, repeated Apply and reopening saved changes.

### Desktop portal

- Native FileChooser and AppChooser support opening and saving files, selecting a directory, batch save destinations, filters, extra choices, live app suggestions and cancellation. The broker handles launching and permission grants. Explicit per-interface preferences take precedence.
- Added multi-directory selection, xdg-foreign v2 parent import and xdg-activation token handling. Multi-directory acceptance passed in the isolated chooser test. Real cross-application parenting and compositor focus policy still need interactive verification.

### System defaults

- Use the system file manager and terminal. Skip developing separate NeonBox replacements for both. Starter Quicklinks follow the same preferences as Super+E and Super+Enter. Keep existing pins and explicit user overrides.
- Control Center → File associations can register new extensions with an independent launcher or share an existing MIME type. The user can remove NeonBox extension packages. Run `./tests/test-associations` against an isolated profile to check defaults and file launches.

### Disk, portal, recovery, accessibility and performance pass

1. Added a native disk and partition inventory, Linux fallback and authorized UDisks2 mount, read-only mount and unmount controls. Tests cover the inventory, system protection and eligibility with simulated disks. No real disks were changed.
2. Extended the portal choosers as described above.
3. Retain the last nonempty automatic state across interrupted logins and count already-open instances before relaunch. Debian tested an interrupted-login fixture, panel crashes, repeated windows and tab order. A compositor crash still requires login.
4. Added Qt theme text scaling, high contrast, blink control and a keyboard-operated snapshot magnifier. Live contrast and palette restoration passed on all three systems. The magnifier uses an in-memory capture.
5. Share parsed window data across toolbars, skip unchanged task groups and preview frames, limit repainting to a changed thumbnail and update uptime once a minute. No numerical CPU or memory improvement is claimed.

Desktop regression tests passed on CachyOS, Debian and Ubuntu 22.04. Verify physical mounts, a real interrupted login and focus handling before release.

## Previous native desktop work

Track these in order across Debian, CachyOS and Ubuntu. Ubuntu 22.04 LTS is the oldest target under standard support. Ubuntu 22.04.5 passed the standalone tools build with GCC 11 and Qt 6.2.4 using both an isolated development overlay and installed Ubuntu packages. Network and Polkit checks pass offscreen.

1. **GTK3 removal** — Qt 6 network profiles and the Polkit agent build on all three distributions. Profile validation and password masking pass offline. Debian displayed an actual Polkit challenge. Credential submission and profile writes need further tests. GTK theme previews remain optional.
2. **Display management** — Direct Wayland output queries, test, apply and rollback pass on two headless outputs. The VM passed rotation, fractional scaling, last-output protection, re-enable, mirror and virtual TV reconnect tests with grouped tabs and toolbars. Physical hotplug remains untested.
3. **Notifications** — Native Qt D-Bus service and notification center. Delivery, history, dismissal and quiet mode pass isolated tests.
4. **Audio** — The libpulse helper reads the VM output, volume and mute states. A live VM mute toggle restored the original value. Simulated media key actions pass. Keep the WirePlumber fallback. Skip Weir.
5. **Clipboard** — Native Wayland data control. History, sensitive exclusion, pinning and clear pass in Debian.
6. **Screenshots** — Native single-output and combined PNG capture pass on Debian and CachyOS. Pixel and region selection and a real PipeWire stream through the new portal chooser pass in Debian. Region selection is confined to one output. The private broker uses a Qt access dialog on systems without a general Access portal. The version 1 screenshot backend asks before each full-screen portal capture. The isolated test closes the prompt, checks that no screenshot URI was returned and immediately starts a new screen share. Both tests passed in Debian with the GTK portal unavailable.

### Remaining compatibility work

- Ubuntu 22.04.5 x86-64 passed the private desktop build in an isolated development overlay. The relocated build ran on the installed system with the stock PipeWire daemon. Two headless outputs, screenshots, screen sharing, the palette probe, clipboard, notifications and lock tests passed. A PAM login on tty8 ran the Wayland desktop using VKMS and pixman. QEMU standard VGA with the 5.15 Bochs driver lacks PRIME import. Test a visible accelerated display and an SDDM login separately.
- Check microphone changes on real devices, NetworkManager Wi-Fi, successful Polkit authentication, physical TV reconnection and region selection across outputs.

## Desktop portability

Both builds default to Wayland only. Set `NEONBOX_XWAYLAND=1` for legacy clients. The VM uses the optional SDDM Wayland configuration in `native/sddm-wayland.conf`.

The private build includes display configuration, network configuration, authentication prompts, notifications, Qt theme configuration and screenshots. CachyOS reports 45 directly linked libraries across 30 packages and no GTK3 dependency in the private tree. Run `./tests/test-private` after `./build-private`. Both CachyOS and the Debian VM have passed the isolated checks. Real authentication and Bluetooth hardware pairing still need live verification. The network editor uses NetworkManager.

The Bluetooth page talks directly to BlueZ. Media keys use MPRIS. WirePlumber is the volume fallback when the local PulseAudio socket is absent.

The second portability round includes private clipboard tools, a PAM-enabled locker, the wlroots portal, built-in sound controls, mounted storage and additional printer and terminal choices. The private session requires a host PAM policy for the bundled locker. Both builds passed the isolated clipboard and lock tests. The Debian VM also requested and selected a real PipeWire stream on a virtual display. Password-based unlocking on a live login remains untested.

## Syntax round

Requested order **4 → 1 → 2 → 5 → 3 → 6**

1. Mouse bindings and tab controls
2. Desktop and window menu syntax, including Menu Manager
3. Boolean conditions and per-window commands
4. Workspace and style commands
5. Application rules and filtering
6. Command aliases and configuration commands

The six groups are implemented in the VM. Run `./tests/test-syntax` with the five existing suites. Menu Manager includes a Window menu tab. The README lists the supported resource names, condition limits, Wayland decoration mappings and X11 differences.

## Menu Manager

Implemented after the five Fluxbox steps. The standalone Qt editor shares the desktop menu generator and application folders with Settings. It supports reordering, hiding, custom launchers, nested menus, import and export, and a preview with actions disabled. The standalone suite checks visibility, escaping, empty menu protection and saving and reopening a menu.

## Fluxbox compatibility round

1. Tear-off desktop menus and submenus with independent placement and dismissal
2. More Fluxbox theme properties and matching Theme Maker controls
3. Menu titles, icons, disabled labels, escapes, encoding blocks and relative imports
4. Filtered switching, activation, grouping and arrangements
5. Keyboard commands for numeric keys, offsets, layers, geometry, transparency and restoring windows

These are implemented in the Wayland VM. Run `./tests/test-fluxbox` alongside the four existing suites. Legacy X11 applets, switching to arbitrary replacement compositors and full upstream syntax parity remain outside this round.

## Previous round

The requested order was **11 → 16**. Both are implemented in the Wayland VM.

1. **11 · File manager integration.** Select default apps, assign individual MIME types, identify a file, open Home with Super+E and configure the terminal for Super+Enter. The tray and Control Center share removable drive handling.
2. **16 · NeonBox Control Center.** Search for system settings, file handling and devices, or jump to desktop, window, appearance and session tools. The overview uses hostname1 and timedate1. System changes require confirmation.

The isolated default-app tests verify GIO writes and XDG lookups. A temporary QEMU USB drive passed manual mount, open in Dolphin, unmount, eject and reconnection with both automatic options enabled. The test drive was removed and both options returned to off. Host name, time zone and network time were read without modifying machine-wide settings. Physical removable media still needs hardware testing.

## Previous priorities

The requested order was **5 → 4 → 3 → 2 → 6 → 1**.

1. Performance optimization for panel updates and idle polling
2. Configurable snap zones, quarter tiling and drag previews
3. Clipboard history, favorites and a configurable shortcut
4. Audio and media keys, playback controls and themed feedback
5. Fluxbox commands, mouse bindings, themes and imports
6. Monitor recognition across connector changes

### Verification

All six items have working implementations in the VM.

- Panel changes retain unaffected toolbars. The idle compositor subscription timer is gone.
- Snap zones include asymmetric quarters and a separate corner guard. The VM uses 40 logical pixels. Horizontal and vertical crossing tests include the exact threshold.
- Clipboard tests cover copied text, the sensitive marker, favorites and clearing history. Recording is opt-in.
- Media tests use simulated volume, microphone and playback commands. The themed overlay was checked in the VM.
- Fluxbox tests cover moving and resizing, mouse imports, horizontal scrolling, side buttons, ParentRelative and Bevel2. Compatibility remains partial.
- Display tests cover simulated port swaps, remapped mirrors and duplicate identities. The real TV still needs testing across physical ports.

Run `./tests/test-desktop` alongside the other three suites. Leave the host display layout untouched.

## Completed round

The original proposal numbers are **3 → 2 → 1 → 5 → 4 → 6 → 7**. The list below follows that sequence.

### Requested order

1. Crash recovery for the panel, tray, toolbars and wallpaper without logging out
2. Monitor reconnection that returns displaced windows and tab groups to the TV
3. Full session restoration with window positions, sizes, monitors, workspaces and multiple instances
4. Fluxbox compatibility for menu commands, nested keyboard commands and advanced window matching
5. Advanced display settings for mirroring, preferred monitor and adaptive sync
6. Theme Maker undo and redo, click-to-edit previews and complete theme bundles
7. Portable backups with installed themes, wallpapers and saved sessions

### Progress

All seven items have working implementations in the VM. The table records what was tested and what still needs hardware or application support.

| Priority | VM verification | Remaining limits |
| --- | --- | --- |
| 1 | Stopped the panel on two logins and in the live guest, then verified window positions, toolbars and a single audio listener | A compositor crash ends the Wayland session |
| 2 | Disconnected and reconnected a virtual TV with a tab group and its own toolbar | Physical Sony TV on screen 5 (DP-2) still needs a hardware test |
| 3 | Restored tab order and selection, then two Konsole windows at separate positions on two screens and workspaces | Apps handle reopening documents and must support multiple windows |
| 4 | Tested menu generation, nested conditionals, macros, toggles, delays and window matching | Fluxbox syntax support remains partial |
| 5 | Verified preferred placement, identical mirrored frames, a shared toolbar and rollback on rejected adaptive sync | Successful adaptive sync needs compatible hardware |
| 6 | Tested undo, redo, preview selection, installation and GTK/Qt bundle round trips | Separate engines, fonts and external theme dependencies must exist on the target |
| 7 | Restored themes, two wallpaper folders and session data, then tested rollback on an invalid session | See the [backup guide](docs/features/restore.md) |

Use the VM for display tests and preserve the host layout. Run `./tests/test-standalone`, `./tests/test-session` and `./tests/test-features` in the VM.

## Previous round

1. Alt+Tab with configurable thumbnail switching
2. Session restoration for previously open apps, including grouped tabs, order and selection
3. Theme Maker with an interactive desktop preview
4. System tray polling replaced by shared event subscriptions
5. Native display enabling and disabling, hotplug and separate layouts with and without the TV
6. Graphical editing of existing window rules
7. Customized application hierarchy everywhere, including Quicklinks, Run and Autostart

These seven items were implemented in 7c83772. The virtual TV test uses a third headless Wayland output. Physical TV reconnect behavior remains unverified.
