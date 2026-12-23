EAPI=8
DESCRIPTION="NeonBox Wayland desktop and recovery session"
HOMEPAGE="https://github.com/NeonLightning/NeonBox"
SRC_URI="neonbox-${PV}-linux-x86_64.tar.gz"
S="${WORKDIR}"
LICENSE="GPL-3+ GPL-2 LGPL-3 LGPL-2.1+ MIT BSD"
SLOT="0"
KEYWORDS="~amd64"
RESTRICT="fetch mirror strip"
RDEPEND="
    x11-base/xwayland x11-libs/libxcb x11-libs/xcb-util-wm
    app-shells/bash sys-apps/coreutils sys-apps/util-linux sys-apps/dbus
    x11-misc/xkeyboard-config app-arch/libarchive x11-libs/cairo
    media-libs/libglvnd dev-libs/libffi media-libs/fontconfig media-libs/freetype
    media-libs/mesa x11-libs/gdk-pixbuf dev-libs/glib app-crypt/mit-krb5
    dev-libs/libinput media-libs/lcms net-misc/networkmanager sys-libs/pam
    x11-libs/pango media-libs/libpng sys-auth/polkit media-libs/libpulse
    gnome-base/librsvg sys-auth/seatd virtual/libudev
    x11-libs/libX11 x11-libs/libxkbcommon || ( dev-libs/libxml2-compat <dev-libs/libxml2-2.14 ) sys-libs/zlib app-arch/zstd
"
QA_PREBUILT="opt/neonbox/*"
src_install() {
    cp -a opt usr "${ED}/" || die
    # Keep the system portal on both OpenRC and systemd installations.
    rm "${ED}/opt/neonbox/libexec/xdg-desktop-portal-wlr" "${ED}/opt/neonbox/native/wlr.portal" || die
}
