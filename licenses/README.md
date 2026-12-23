# NeonBox licensing and third-party notices

## Original work

Unless a more specific notice applies, the original NeonBox desktop, tools, scripts, documentation, tests and bundled desktop artwork are free software under the GNU General Public License as published by the Free Software Foundation, either version 3 of the License or (at your option) any later version. SPDX identifier `GPL-3.0-or-later`. See [GPL version 3](../LICENSE) in the source tree or GPL-3.0 here in an installed build.

The labwc compositor is a separate executable. The NeonBox compositor code and patches in compositor/ that build into labwc are licensed under [GPL version 2 only](../compositor/LICENSE), SPDX identifier `GPL-2.0-only`. The installed copy is GPL-2.0. The desktop communicates with the compositor through Wayland and a local socket.

Both programs are distributed in the hope that they will be useful, but WITHOUT ANY WARRANTY, including the implied warranties of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the respective GNU General Public Licenses for details.

## Included work

Third-party material retains its own copyright and terms. No project license overrides these notices. Check the exact build and retain the notices with copies.

| Component | Source of terms and attribution |
| --- | --- |
| labwc 0.8.3 | Upstream LICENSE and per-file headers, with NeonBox changes in compositor/ |
| wlroots, libdisplay-info, libliftoff, libsfdo, inih, optional seatd/libseat and libarchive | Upstream LICENSE or COPYING files staged per component when built privately |
| swaylock and xdg-desktop-portal-wlr | Optional separate executables. Preserve their upstream licenses. The portal includes the NeonBox shared-memory patch in scripts/portal-shm.patch. |
| Wayland, wlroots and XDG protocols | Copyright and terms embedded in each XML file. The build retains the XML alongside generated client bindings. |
| DejaVu Sans and Adwaita symbolic icons | Debian package copyright notices copied to fonts-dejavu-core.txt and adwaita-icon-theme.txt. Icons are collected by basename with aliases. |
| Compatibility SDK | Wayland, Pixman, PipeWire and LayerShellQt source licenses are staged from their archives. libdrm-2.4.124.txt is the Debian 2.4.124-2 copyright file. |
| Qt 6.8.3 and ICU 73.2 | The optional SDK bundles shared libraries and Qt plugins. See [Qt terms](https://www.qt.io/development/open-source-lgpl-obligations), LGPL-3, GPL-3.0 and [ICU’s upstream text](https://github.com/unicode-org/icu/blob/release-73-2/icu4c/LICENSE) in ICU-73.2.txt. Check each module, plugin and bundled dependency before distribution. |

The private build includes sources.sha256 and, for the SDK, compat.sha256. The former uses paths under https://deb.debian.org/debian/pool/main/ and the latter lists complete URLs. These identify source inputs and binary downloads. They do not supply complete corresponding source for a binary distribution.

## Desktop artwork

The repository ships five console styles with original SVG icons, Qt palettes, KDE schemes and GTK stylesheets (Green Screen, Red Screen, Blue Screen, P1 Phosphor and VT Mint). Optional styles in assets/styles and GTK themes in assets/gtk remain local and retain their own licenses. Use `NEONBOX_LOCAL_THEMES=0 ./build-auto` to include only the bundled themes. The system package staging script always makes this selection.

## Before redistribution

Review the exact artifacts and applicable licenses. Preserve notices and modification records, make corresponding source and build scripts available under the relevant terms and include required installation information where applicable. Verify Qt third-party notices and source availability separately when shipping the SDK. A private test build is not a cleared release.
