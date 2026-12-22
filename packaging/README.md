# NeonBox 0.1.0 local packages

The source checkout contains recipes. [Build packages](https://github.com/NeonLightning/NeonBox/blob/main/packaging/BUILD.md) for your x86-64 system first, or use your existing local builds. The commands below assume a versioned output directory such as `dist/0.1.0-1/` with the platform subdirectories shown below. If a checksum manifest is present, verify your local copies with `sha256sum -c SHA256SUMS`. The checksums detect file damage. These are private builds without a public signing chain.

## Use the current login screen

Save your work and log out after installation. Open the desktop session picker in the existing Wayland-capable login screen. Choose **NeonBox Wayland** for everyday use or **NeonBox Recovery** for a minimal desktop with Diagnostics. If a cached list persists, reboot. The display manager may remember your choice.

The package adds two session files in `/usr/share/wayland-sessions`, tools under `/usr/bin`, application entries and a private runtime in `/opt/neonbox`. NixOS puts these in the Nix store. There is no new greeter, service, autologin, PAM change or forced default desktop. Older manual NeonBox entries remain available. A separate greeter theme is outside this package.

| System | Install | Remove after logging out of NeonBox |
| --- | --- | --- |
| Arch or CachyOS | `sudo pacman -U ./Arch-CachyOS/*.pkg.tar.zst` | `sudo pacman -R neonbox` |
| Debian 13, Devuan 6, Ubuntu 22.04 or 24.04 | `sudo apt install ./Debian-Ubuntu-Devuan/*.deb` | `sudo apt remove neonbox` |
| Fedora 44 | `sudo dnf install ./Fedora/*.rpm` | `sudo dnf remove neonbox` |
| openSUSE Tumbleweed | `sudo zypper install ./openSUSE/*.rpm` | `sudo zypper remove neonbox` |
| Void glibc | `sudo xbps-install --repository="$PWD/void" neonbox` | `sudo xbps-remove neonbox` |
| Gentoo amd64 | `sudo env PKGDIR="$PWD/gentoo" emerge -Kav =gui-wm/neonbox-bin-0.1.0` | `sudo emerge -C gui-wm/neonbox-bin` |

On Alpine 3.22 use the included build key for this transaction only. Keep the key filename intact.

```sh
keys=$(mktemp -d)
cp /etc/apk/keys/*.pub ./Alpine/*.pub "$keys/"
sudo apk --keys-dir "$keys" add ./Alpine/*.apk
rm -r "$keys"
# Remove later with sudo apk del neonbox
```

For NixOS keep `default.nix` and the Linux tarball together in a directory called `neonbox` beside your configuration. Inside your existing module use the following definition and merge the two lists with any existing values.

```nix
{ pkgs, ... }:
let neonbox = import ./neonbox { inherit pkgs; };
in {
  environment.systemPackages = [ neonbox ];
  services.displayManager.sessionPackages = [ neonbox ];
}
```

Rebuild your system with the normal NixOS workflow. Remove those list entries and rebuild to uninstall. The optional privileged network profile writer requires a fixed administrator-owned installation path and remains unavailable from the Nix store.

## Verification and limits

* Debian 13 QEMU passed package install, reinstall, SDDM login into both sessions, removal, and comparison of the original sessions and saved selection.
* Arch, Ubuntu 22.04 and 24.04, Fedora 44, Tumbleweed, Alpine 3.22 and Void glibc passed container installation, library checks and removal. Devuan 6 passed those checks in a live VM. CachyOS passed dependency and staged runtime checks without a system installation.
* Gentoo stage3 passed binary package merge and removal with dependency resolution disabled. Portage reported unresolved libraries on the minimal builder. Full desktop dependency resolution remains unverified. The Nix derivation built with all ELF dependencies resolved. Graphical login was tested only on Debian.
* The Arch and Alpine builds use distribution Qt. The compatibility build uses its own Qt and omits the host Qt theme plugin. Void and Gentoo use system screencast portals. These builds use native Wayland. Install a suitable session bus, seat service, graphics drivers and a Wayland-capable display manager as appropriate for your system.
* Packages contain Signal Green. Review the source tree's licenses/README.md and assemble corresponding sources and third-party notices before redistribution.
