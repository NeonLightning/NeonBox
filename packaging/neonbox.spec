%global __os_install_post %{nil}
%global _build_id_links none
Name: neonbox
Version: 0.1.5
Release: 1
Summary: NeonBox Wayland desktop and recovery session
License: GPL-3.0-or-later AND GPL-2.0-only
ExclusiveArch: x86_64
Source0: neonbox.tar.gz
AutoReqProv: no
Requires: /usr/bin/Xwayland, /bin/bash, /usr/bin/dbus-run-session, coreutils, util-linux, xkeyboard-config
Requires: %{needed}
%description
Adds selectable NeonBox sessions to the installed display manager.
%install
mkdir -p %{buildroot}
tar xzf %{SOURCE0} -C %{buildroot}
%files
/opt/neonbox
/usr/bin/startneonbox
/usr/bin/neonbox-*
/usr/share/applications/org.neonlightning.neonbox.*.desktop
/usr/share/wayland-sessions/org.neonlightning.NeonBox*.desktop
/usr/share/themes/NeonBox*-dark
/usr/share/color-schemes/NeonBox*.colors
/usr/share/icons/GothicNoir
/usr/share/icons/NeonBox-*
