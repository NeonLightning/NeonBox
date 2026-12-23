# Local package builders

Use fresh x86-64 build environments. Create the output directories first. Follow the project's build guide and set `NEONBOX_LOCAL_THEMES=0`. Run `tests/test-package` on the build host. The staging command always requires a new directory.

## XWayland for packaged builds

Run these exports in each source build environment before the commands below. They apply to the build and its tests. The package scripts check the compositor binary and reject a Wayland-only build. Use binutils for `readelf`.

```sh
export NEONBOX_XWAYLAND=1
export NEONBOX_LOCAL_THEMES=0
```

Install `xorg-xwayland libxcb xcb-util-wm xcb-util-errors` on Arch, `xwayland xwayland-dev libxcb-dev xcb-util-wm-dev` on Alpine, or the [Debian and Ubuntu prerequisites](../docs/building.md#wayland-login-and-optional-x11-applications). Run `tests/test-xproperties` on the XWayland-enabled build host with a working user session bus and XCB headers. It uses an isolated compositor.

## Build each format

* On Arch use `./build-private` then `packaging/arch build/private "$PWD/out"` as an unprivileged makepkg user.
* On Alpine use the native musl toolchain, Qt 6, LayerShellQt, libseat, PipeWire development headers, GNU sed and abuild. After `./build-private`, use `packaging/apk build/private "$PWD/out"` in the build container with an abuild key trusted by the builder. Save only the public key with the APK.
* On Ubuntu 22.04 run `NEONBOX_SYSTEM_THEME=OFF ./build-compat` with the network, audio and polkit development packages installed. Run `packaging/deb build/private out` and `packaging/archive build/private out/neonbox-0.1.5-linux-x86_64.tar.gz`.
* For Fedora use `packaging/rpm out/neonbox-0.1.5-linux-x86_64.tar.gz out` in a Fedora 44 rpm-build container with binutils. For Tumbleweed first make a separate archive with `packaging/archive build/private suse.tar.gz opensuse` inside that Fedora environment. Build the RPM in a separate output directory.
* Use the unmodified Ubuntu archive for the remaining formats. In a fresh Gentoo stage3 container with a synced tree run `packaging/gentoo out/neonbox-0.1.5-linux-x86_64.tar.gz out`. For Nix copy default.nix alongside the archive and run `nix-build out/default.nix`.
* In Void glibc install tar, gzip and patchelf. Extract Ubuntu 22.04 libffi8 and its copyright file under a staging directory called ffi, preserving the usr hierarchy. Run `packaging/void out/neonbox-0.1.5-linux-x86_64.tar.gz ffi out/void` in a fresh repository directory.

Test each result in an isolated guest before installing it on a workstation. Check the package file list, runtime library scan, login entries and removal. Avoid restarting the display manager on a desktop with open sessions.
