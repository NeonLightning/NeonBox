# Building and installing NeonBox

For ready-to-install downloads, follow [the distribution guide](../packaging/README.md). To compile NeonBox yourself, run the commands below from the checkout root. For package-managed installations see [building packages](../packaging/BUILD.md) and [login screen integration](../packaging/README.md). The manual installer below points at the build directory. Keep that directory in place while its session is registered.

## Private build across Linux distributions

Run `./build-auto --check` to select the build and check prerequisites. Missing wayland-scanner selects the compatibility SDK on supported systems. That SDK also needs libffi and Expat development files. Both paths check gzip, bzip2 and xz. The check does not compile the full desktop.

The five console styles are included. Green Screen is the default. To exclude additional themes you have placed under assets/styles or assets/gtk, set `NEONBOX_LOCAL_THEMES=0` for the build. This leaves user-installed themes alone. See [licensing and notices](../licenses/README.md).

`./build-auto` uses the installed Qt and Wayland stack when suitable and switches to the compatibility SDK on older x86-64 systems. It downloads verified sources and builds dependencies locally. It leaves host package management to the distribution. The private builds now include inih for the portal. The compatibility build also compiles patchelf when missing.

Use `NEONBOX_BUNDLED_QT=1 NEONBOX_SYSTEM_THEME=OFF ./build-auto` for a shared x86-64 test tree. Build on the oldest target. The Qt and LayerShellQt runtime is private to NeonBox. A plugin compiled against one distribution's Qt can be incompatible with another, so this command omits the external application plugin. Graphics, input, fonts, seat management, PulseAudio client libraries and other system libraries are still required. Run `build/private/native/check-libraries` on the destination. `./tests/test-portable` checks a relocated tree using two virtual outputs, a screenshot and a recovery login. Include `tests/test-menu`, `tests/test-portable` and `tests/test-recovery` beside the build directory. The tests use Bash, Python 3, setsid, procps and D-Bus.

Run `./build-private` in a writable checkout with no spaces in the path. The script builds into `build/private/` without root access or package manager commands. It uses the original source archives listed in `scripts/sources.sha256`, downloaded over HTTPS from the Debian source mirror and verified before extraction. Font and icon data are extracted from two verified Debian packages without running maintainer scripts. Use `JOBS=3 ./build-private` to adjust parallelism.

- To prepare for an offline build run `scripts/fetch-sources` once, then `NEONBOX_OFFLINE=1 ./build-private`. Set `NEONBOX_SOURCES` to reuse a different cache directory on both runs. The default is `build/sources`. Remove the generated `build/private-work` directory to rebuild all dependencies after changing compilers or operating systems.
- The private build compiles the patched labwc compositor, wlroots 0.18, libsfdo, libdisplay-info, libliftoff, the Qt shell, its network, authentication and audio tools, the NeonBox Qt platform theme, swaylock and the wlroots portal. Libraries resolve relative to the executable. Keep the directory together and rebuild on systems with incompatible system libraries.
- The host still supplies Bash, curl for downloads, a C/C++17 toolchain, coreutils, ar, tar with xz/bzip2/gzip, patch, make, pkg-config, CMake, Meson, Ninja, gettext and the underlying development libraries. These include Qt 6 Widgets, DBus, Network and Concurrent, LayerShellQt, GLib/GIO, libxml2, Cairo, Pango, libpng, Wayland, xkbcommon, libinput, udev, DRM, GBM, EGL/GLES and pixman. Use the distribution's Qt SVG image plugin, Qt Wayland plugin, system D-Bus, graphics drivers and preferred fonts and icons.
- The shell uses Qt's image reader for SVG. The SVG runtime plugin is required for theme graphics. No direct Qt SVG development library is needed. The portable resource check validates the decoder. `build/private/native/check-libraries` scans the executables, local libraries and installed plugins, including graphics and audio modules when present. System services and hardware availability need separate runtime checks.
- Missing libseat and libarchive development files trigger private builds from verified sources. Use `NEONBOX_PRIVATE_LIBS=1 ./build-auto` to force both. A working seat service is still needed on a physical console. The private tree includes DejaVu Sans and Adwaita symbolic icons from checksum-verified data packages, with copyright notices under `licenses/`. The build extracts data without installing packages.
- Automatic graphics selection retries with Pixman if renderer startup fails. `NEONBOX_GRAPHICS=software` requests Pixman and `NEONBOX_GRAPHICS=hardware` requests GLES2. Explicit `WLR_RENDERER` takes priority. Diagnostics reports the selected backend for new sessions.
- Absolute `XDG_CONFIG_HOME`, `XDG_DATA_HOME`, `XDG_STATE_HOME` and `XDG_CACHE_HOME` are honored. Unset or relative values use the usual home directory defaults. Existing files stay where they are.
- From a separate login with access to a seat, start `build/private/native/session` inside a D-Bus session. Place the directory at its final path before using the optional `build/private/install` to register login and application entries. Use `--user` to avoid privileged writes. The build itself leaves the login manager alone. Keep personal files outside the generated directory as it is replaced on each successful build.

### Flexible installation and minimal builds

- Run `build/private/install --user` to install launchers and per-user Wayland session entries without elevation. Some login managers only scan system locations. In that case, use `~/.local/bin/startneonbox` from an unused console or register the session system-wide.
- Run `build/private/install --system` to require global registration through root, sudo or doas. `--no-helper` omits the privileged network profile writer. `--session-dir /absolute/path` selects the greeter directory and `--bin-dir /absolute/path` changes the user launcher directory. Automatic mode falls back to user installation when no elevation tool is available to a regular user or /usr is detected as read-only.
- The private build selects the bundled locker and screencast backend independently. Set `NEONBOX_LOCKER` or `NEONBOX_SCREENCAST` to `auto`, `ON` or `OFF`. Forced builds stop when the corresponding PAM or sd-bus dependency is missing. Without the bundled locker, verify that system swaylock and its PAM policy work before relying on locking. Without the bundled screencast backend, applications use system portals. The mixer still needs PipeWire or libpulse.
- Open **Control Center → Diagnostics → Recovery guide** or use `sh build/private/native/doctor` if the GUI cannot start. It reports missing files, libraries and optional services with package suggestions. Commands are shown for review and never run by the guide.
- `./tests/test-user-install` checks unprivileged registration and a temporary login under a path with spaces. `./tests/test-doctor` simulates missing files and libraries. `./tests/test-distributions` expects the listed Docker images to be present locally. It runs offline, unprivileged and read-only with temporary Qt plugins, libraries, loader and keyboard data from the test host. Set `QT_PLUGIN_ROOT` for a different Qt plugin path. Passing this test does not establish native libc compatibility, hardware access or display-manager support.

### Wayland login and optional X11 applications

The raw source builds disable XWayland by default. For Steam or distribution packages, export `NEONBOX_XWAYLAND=1` before running the build and test commands. The [package guide](../packaging/BUILD.md) lists dependencies by distribution. Ubuntu 22.04 lacks xwayland.pc, so the compatibility build queries the installed server for its version and supported flags. The private build also disables the wlroots X11 backend. Distribution libraries such as Qt and system wlroots may still link X11 libraries. A Wayland-only build runs without an X server. With XWayland enabled, native clients continue to use Wayland and X11 clients receive a session-specific `DISPLAY`.

To run X11 applications, install XWayland and XCB development files (on Debian 13 include `xwayland libxcb-composite0-dev libxcb-ewmh-dev libxcb-icccm4-dev libxcb-res0-dev libxcb-xfixes0-dev libxcb-render0-dev`). Use `NEONBOX_XWAYLAND=1 ./build-private` and `NEONBOX_XWAYLAND=1 ./tests/test-private`, or `NEONBOX_XWAYLAND=1 ./install` with an XWayland-capable system wlroots. Rebuild without the variable to return to Wayland only.

The login manager chooses its own display server. For a Wayland greeter on Debian 13 with SDDM and Weston installed, copy `native/sddm-wayland.conf` to `/etc/sddm.conf.d/90-neonbox-wayland.conf` as root and reboot after saving your work. Check for conflicting overrides in `/etc/sddm.conf`. Remove that drop-in from a console to restore the previous configuration. Weston runs only for the greeter. NeonBox supplies its own compositor after login.

### Desktop tools included in the private build

| Feature | Included software | Still supplied by the system |
| --- | --- | --- |
| Displays | Native Wayland output management | Graphics drivers and monitor hardware |
| Network | NeonBox Network Connections and live interface status | Linux network interfaces, optional networkd, iwd, wpa_supplicant or NetworkManager with libnm |
| Authentication | Qt 6 NeonBox Polkit agent | Polkit, session tracking and system policy |
| Notifications | Qt 6 notification service and history | Session D-Bus |
| Qt 6 themes | NeonBox Settings, Qt theme editor and native platform theme | Matching Qt 6 libraries and any extra style engines you select |
| Screenshots | Native capture and region selection | Wayland screencopy and shared memory |
| Clipboard | Native Wayland data control and text history | Wayland data control support |
| Power and locking | Native idle and display control, bundled swaylock authentication | A swaylock PAM policy for locking and login1 for suspend |
| Screen sharing | Patched xdg-desktop-portal-wlr and NeonBox display chooser | xdg-desktop-portal and PipeWire |
| Audio | NeonBox Audio Mixer and audio helper | libpulse or libpipewire-0.3 ≥ 0.3.48 for tools, PipeWire ≥ 0.3.62 for the full portal build |
| Storage | Mounted volumes, usage bars and folder access | A file manager for opening folders |

**Diagnostics.** Open Control Center → Diagnostics or run `build/private/build/neonbox-qt diagnostics` for JSON. Refresh checks service ownership, D-Bus activation, login components and audio sockets. Check libraries runs `native/check-libraries` on the installation. Copy report includes scan results. A detected policy or service does not guarantee that a password or privileged action will succeed.

### Configuration after installation

Use the [feature guides](README.md) to check the installed desktop. Each guide lists the services and optional tools used by that feature.

- [Qt detection and application appearance](features/appearance.md) and [theme installation](features/themes.md)
- [NetworkManager, standalone Wi-Fi, VPN and persistent IP](features/network.md)
- [Audio backends and mixer tests](features/audio.md)
- [Power, locking and Polkit](features/power.md)
- [Portals, file choosers and screen sharing](features/capture.md)
- [Storage and removable media](features/storage.md) and [application handlers](features/files.md)

### Build verification

Run `./tests/test-renderer` to simulate renderer failure in an isolated compositor. On a merged-usr host with bubblewrap, `./tests/test-profile-writes` checks network profile changes against an empty, temporary /etc.

Run `./tests/test-associations` after a private build to verify the launcher and extension handling with a temporary profile.

For all private components, also install the development files for PAM, PipeWire, SPA, sd-bus, librsvg and hwdata, along with GLib resource tools. The built-in authentication agent uses polkit-agent-1 and full Qt integration uses matching Qt 6 private headers. On CachyOS the corresponding packages include `libnm libpulse polkit systemd-libs qt6-base hwdata glib2 pam pipewire libpipewire`. On Debian 13 the following is a starting point for the private build.

```sh
sudo apt-get install --no-install-recommends \
  build-essential cmake meson ninja-build pkgconf gettext patch curl xz-utils bzip2 hwdata \
  libpam0g-dev libpipewire-0.3-dev pipewire xdg-desktop-portal \
  libnm-dev libpulse-dev libpolkit-agent-1-dev libsystemd-dev \
  libarchive-dev libglib2.0-dev libdrm-dev libinput-dev libseat-dev libudev-dev libgbm-dev \
  libegl-dev libgles-dev libpixman-1-dev liblcms2-dev libxkbcommon-dev libxml2-dev librsvg2-dev \
  libwayland-dev libwayland-bin \
  qt6-base-dev qt6-base-private-dev qt6-svg-plugins qt6-wayland liblayershellqtinterface-dev \
  layer-shell-qt dbus-user-session adwaita-icon-theme
./build-private
./tests/test-private
```

`tests/test-private` copies the result to a temporary directory, runs a two-output headless session with an isolated home and bus, and checks PNG capture, Qt palette inheritance, notifications, the Qt password prompt and profile validation. It also verifies sensitive clipboard exclusion, pinning, clearing history, the private portal backend, screen capture interfaces and a Wayland lock on virtual displays. With wlrctl, Python D-Bus and PyGObject installed, it tests interactive selection, declines a full-screen screenshot request, selects a virtual monitor and verifies a PipeWire stream through the public ScreenCast portal. These three packages are test-only. The checks do not submit credentials or change the network. Run with `KEEP=1` to retain logs and the temporary tree.

## Private desktop on Ubuntu 22.04 LTS (x86-64)

Use a checkout with no spaces in the path. The compatibility build downloads the official Qt 6.8.3 binary SDK and ICU, a Meson wheel and additional source archives pinned in `scripts/compat.sha256`. It builds Wayland, libdrm, pixman, the PipeWire client and a Qt 6 LayerShellQt interface locally. It shares the output directory with `build-private`. Successful builds replace that directory. Keep the two build modes in separate checkouts if you need both outputs.

```sh
sudo apt-get install --no-install-recommends \
  build-essential cmake ninja-build pkg-config python3 gettext patch curl xz-utils bzip2 hwdata libarchive-tools patchelf \
  libpam0g-dev pipewire xdg-desktop-portal libnm-dev libpulse-dev libpolkit-agent-1-dev libsystemd-dev \
  libarchive-dev libglib2.0-dev libinput-dev libseat-dev libudev-dev libgbm-dev libegl-dev libgles-dev libgl-dev \
  liblcms2-dev libxkbcommon-dev libxml2-dev librsvg2-dev libffi-dev libexpat1-dev libpciaccess-dev libvulkan-dev \
  libdbus-1-dev libfontconfig1-dev libevdev-dev dbus-user-session adwaita-icon-theme qt6-base-dev qt6-base-private-dev
./build-compat
./tests/test-private
```

After a successful online build, use `NEONBOX_OFFLINE=1 ./build-compat` with the same archive cache. Run the result from `build/private`. The private Qt plugins are scoped to NeonBox. The build compiles a second copy of the platform theme under `system-plugins` for applications using Ubuntu's Qt. The session exports only that directory to other applications. PipeWire and the desktop portal broker still run as system-provided services. This build is for local testing. Review upstream licensing and supply required notices and sources before distribution.

## Testing the standalone tools on Ubuntu 22.04 LTS

The network, authentication and audio utilities can be built independently with Qt 6.2. This build option omits the shell and compositor. The distribution provides a Qt 5 LayerShellQt and older graphics libraries. For a full source build, wlroots 0.18.2 needs Wayland 1.23, libdrm 2.4.122 and pixman 0.42 or newer. The shell needs LayerShellQt for Qt 6.

```sh
sudo apt-get install --no-install-recommends build-essential cmake ninja-build pkg-config qt6-base-dev libgl-dev libnm-dev libpolkit-agent-1-dev libpulse-dev
cmake -S . -B build/tools -G Ninja -DNEONBOX_TOOLS_ONLY=ON
cmake --build build/tools
QT_QPA_PLATFORM=offscreen build/tools/neonbox-network --check
QT_QPA_PLATFORM=offscreen build/tools/neonbox-polkit --check
```

The Wayland protocol definitions under `protocols/` come from wlroots 0.18.2 and wayland-protocols 1.44 and retain their license notices. Generate client bindings with the distribution's wayland-scanner during the build.

## Alternative build with system libraries on Debian 13

Use a writable checkout without spaces in its absolute path. Keep the source directory and build directory in place. The desktop files and session entry use absolute paths.

```sh
sudo apt-get install --no-install-recommends \
  build-essential cmake meson ninja-build pkgconf gettext patch curl \
  libcairo2-dev libdrm-dev libglib2.0-dev libinput-dev liblzma-dev libpango1.0-dev \
  libpng-dev librsvg2-dev libsfdo-dev libwlroots-0.18-dev libxkbcommon-dev \
  libxml2-dev libwayland-dev libwayland-bin libnm-dev libpulse-dev libpolkit-agent-1-dev wayland-protocols \
  qt6-base-dev qt6-svg-plugins qt6-wayland-dev qt6-wayland liblayershellqtinterface-dev \
  layer-shell-qt libarchive-dev qt6-base-private-dev adwaita-icon-theme dbus-user-session \
  gsettings-desktop-schemas dconf-gsettings-backend xdg-utils desktop-file-utils shared-mime-info
./install
```

The build fetches the original labwc archive with curl if it is missing from ~/build-flux. The build verifies the archive checksum before applying the NeonBox patches. The installer registers **NeonBox Qt 6** with the login manager. It leaves the original login entry in place if present. Both sessions use the same native compositor and settings.json. The Qt shell stores panels.json and commands.json under ~/.config/neonbox and imports older profiles from ~/NeonBox when those files are absent. The original toolbar keeps its own copy.

For an existing VM with the patched compositor already installed, rebuild the Qt part and register the session with the following commands.

```sh
cmake -S . -B build -G Ninja
cmake --build build -j3
./install --session-only
```
