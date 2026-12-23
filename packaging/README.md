# Install NeonBox 0.1.5 on Linux x86-64

[Download console themes separately](https://github.com/NeonLightning/NeonBox/releases/download/console-themes-v3/NeonBox-All-v3.zip) · [Theme installation](themes/README.md)

**[View screenshots](../docs/screenshots/README.md)** · [Release downloads](https://github.com/NeonLightning/NeonBox/releases/tag/v0.1.5)

## Included artwork

Every full package includes all five desktop styles and their window buttons, all five desktop icon sets, Qt palettes, GTK 3 and 4 themes, KDE color schemes, the Neon Wire and Neon Console Qt styles and GothicNoir cursors. The separate ZIPs are optional. In **Settings → Themes → Style and applications**, choose **Desktop icon theme → Follow console style** to match your desktop, or select a fixed color. [See the icon preview](../docs/features/appearance.md#desktop-icons).

## Steam and XWayland

NeonBox 0.1.5 includes XWayland support in every package and pulls in the distribution’s XWayland server.

After upgrading, save your work, log out and sign in again. In a terminal launched from NeonBox, check `echo "$DISPLAY"` and `command -v Xwayland`. NeonBox assigns the display and can start XWayland on demand. Do not hardcode `:0`. A blank display in a fresh session can mean you installed the original package. Installing the server alone cannot enable a compositor compiled without XWayland. Steam and GPU drivers are separate installs.

## Published packages

Download **one** package or bundle from the table and [SHA256SUMS](https://github.com/NeonLightning/NeonBox/releases/download/v0.1.5/SHA256SUMS) into a new, empty directory. Open a terminal there. The [release page](https://github.com/NeonLightning/NeonBox/releases/tag/v0.1.5) also has the [source bundle](https://github.com/NeonLightning/NeonBox/releases/download/v0.1.5/neonbox-0.1.5-sources.tar.gz). GitHub’s automatic source archives contain the repository alone.

| System | Download |
| --- | --- |
| Arch Linux and CachyOS | [pacman package](https://github.com/NeonLightning/NeonBox/releases/download/v0.1.5/neonbox-0.1.5-1-x86_64.pkg.tar.zst) |
| Debian 13, Devuan 6, Ubuntu 22.04 and 24.04 | [DEB](https://github.com/NeonLightning/NeonBox/releases/download/v0.1.5/neonbox_0.1.5-1_amd64.deb) |
| Fedora 44 | [Fedora RPM](https://github.com/NeonLightning/NeonBox/releases/download/v0.1.5/neonbox-0.1.5-1.Fedora.x86_64.rpm) |
| openSUSE Tumbleweed | [Tumbleweed RPM](https://github.com/NeonLightning/NeonBox/releases/download/v0.1.5/neonbox-0.1.5-1.openSUSE.x86_64.rpm) |
| Alpine 3.22 | [APK and build key](https://github.com/NeonLightning/NeonBox/releases/download/v0.1.5/neonbox-0.1.5-Alpine-x86_64.tar.gz) |
| Void Linux glibc | [XBPS repository](https://github.com/NeonLightning/NeonBox/releases/download/v0.1.5/neonbox-0.1.5-void-x86_64.tar.gz) |
| Gentoo amd64 | [Portage packages](https://github.com/NeonLightning/NeonBox/releases/download/v0.1.5/neonbox-0.1.5-gentoo-x86_64.tar.gz) |
| NixOS x86-64 | [Nix expression and runtime](https://github.com/NeonLightning/NeonBox/releases/download/v0.1.5/neonbox-0.1.5-nixos-x86_64.tar) |

## Verify your download

Run the following command with GNU coreutils. Confirm that the filename you downloaded reports **OK** before installing. The checksums detect corruption. These builds have no independent public signing chain.

```sh
sha256sum --check --ignore-missing SHA256SUMS
```

On Alpine with BusyBox use `grep '  neonbox-0.1.5-Alpine-x86_64.tar.gz$' SHA256SUMS | sha256sum -c -`.

## Install the package for your system

For Arch, Debian, Fedora or openSUSE use the matching row directly. For Void and Gentoo extract the corresponding archive first with `tar -xzf neonbox-0.1.5-void-x86_64.tar.gz` or `tar -xzf neonbox-0.1.5-gentoo-x86_64.tar.gz`. Keep the repository index and packages together. Fedora and Tumbleweed use different XML libraries, so choose the RPM built for your distribution.

| System | Install | Remove after logging out of NeonBox |
| --- | --- | --- |
| Arch or CachyOS | `sudo pacman -U ./neonbox-0.1.5-1-x86_64.pkg.tar.zst` | `sudo pacman -R neonbox` |
| Debian 13, Devuan 6, Ubuntu 22.04 or 24.04 | `sudo apt install ./neonbox_0.1.5-1_amd64.deb` | `sudo apt remove neonbox` |
| Fedora 44 | `sudo dnf install ./neonbox-0.1.5-1.Fedora.x86_64.rpm` | `sudo dnf remove neonbox` |
| openSUSE Tumbleweed | `sudo zypper install ./neonbox-0.1.5-1.openSUSE.x86_64.rpm` | `sudo zypper remove neonbox` |
| Void glibc | `sudo xbps-install --repository="$PWD/void" neonbox` | `sudo xbps-remove neonbox` |
| Gentoo amd64 | `sudo env PKGDIR="$PWD/gentoo" emerge -Kav =gui-wm/neonbox-bin-0.1.5` | `sudo emerge -C gui-wm/neonbox-bin` |

On Alpine 3.22 use the included build key for this transaction only. Keep the key filename intact.

```sh
tar -xzf neonbox-0.1.5-Alpine-x86_64.tar.gz
keys=$(mktemp -d)
cp /etc/apk/keys/*.pub ./Alpine/*.pub "$keys/"
sudo apk --keys-dir "$keys" add ./Alpine/*.apk
rm -r "$keys"
# Remove later with sudo apk del neonbox
```

For NixOS run `tar -xf neonbox-0.1.5-nixos-x86_64.tar` and keep `default.nix` and the Linux tarball together in a directory called `neonbox` beside your configuration. Inside your existing module use the following definition and merge the two lists with any existing values.

```nix
{ pkgs, ... }:
let neonbox = import ./neonbox { inherit pkgs; };
in {
  environment.systemPackages = [ neonbox ];
  services.displayManager.sessionPackages = [ neonbox ];
}
```

Rebuild your system with the normal NixOS workflow. Remove those list entries and rebuild to uninstall. The optional privileged network profile writer requires a fixed administrator-owned installation path and remains unavailable from the Nix store.

## Use the current login screen

Save your work and log out after installation. Open the desktop session picker in the existing Wayland-capable login screen. Choose **NeonBox Wayland** for everyday use or **NeonBox Recovery** for a minimal desktop with Diagnostics. If a cached list persists, reboot. The display manager may remember your choice.

The package adds two session files in `/usr/share/wayland-sessions`, tools under `/usr/bin`, application entries and a private runtime in `/opt/neonbox`. NixOS puts these in the Nix store. There is no new greeter, service, autologin, PAM change or forced default desktop. Older manual NeonBox entries remain available. A separate greeter theme is outside this package.

## Verification and limits

The following distribution tests describe the v0.1.0 baseline. See the [v0.1.5 release notes](https://github.com/NeonLightning/NeonBox/releases/tag/v0.1.5) for checks run on this update.

* Debian 13 QEMU passed package install, reinstall, SDDM login into both sessions, removal, and comparison of the original sessions and saved selection.
* Arch, Ubuntu 22.04 and 24.04, Fedora 44, Tumbleweed, Alpine 3.22 and Void glibc passed container installation, library checks and removal. Devuan 6 passed those checks in a live VM. CachyOS passed dependency and staged runtime checks without a system installation.
* Gentoo stage3 passed binary package merge and removal with dependency resolution disabled. Portage reported unresolved libraries on the minimal builder. Full desktop dependency resolution remains unverified. The Nix derivation built with all ELF dependencies resolved. Graphical login was tested only on Debian.
* The Arch and Alpine builds use distribution Qt. The compatibility build uses its own Qt and omits the host Qt theme plugin. Void and Gentoo use system screencast portals. These builds use native Wayland. Install a suitable session bus, seat service, graphics drivers and a Wayland-capable display manager as appropriate for your system.
* Packages include Green Screen, Red Screen, Blue Screen, P1 Phosphor, VT Mint and five Qt palettes. Green Screen is the default. See the [component notices](../licenses/README.md) and [package build instructions](BUILD.md).
