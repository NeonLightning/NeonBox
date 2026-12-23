{ pkgs ? import <nixpkgs> {}, archive ? ./neonbox-0.1.5-linux-x86_64.tar.gz }:
with pkgs;
stdenv.mkDerivation {
  pname = "neonbox";
  version = "0.1.5";
  src = archive;
  sourceRoot = ".";
  nativeBuildInputs = [ autoPatchelfHook makeWrapper ];
  buildInputs = [
    stdenv.cc.cc.lib libarchive cairo dbus libglvnd libffi fontconfig freetype
    libgbm gdk-pixbuf glib libkrb5 libinput lcms2 networkmanager pam pango
    libpng polkit libpulseaudio librsvg seatd systemd libx11 libxkbcommon
    libxcb xcbutilwm libxml2_13 zlib zstd
  ];
  dontConfigure = true;
  dontBuild = true;
  dontStrip = true;
  installPhase = ''
    mkdir -p "$out"
    cp -a opt "$out/"
    cp -a usr/* "$out/"
    substituteInPlace "$out"/bin/* --replace-fail /opt/neonbox "$out/opt/neonbox"
    substituteInPlace "$out"/share/{wayland-sessions,applications}/*.desktop \
      --replace-fail /usr/bin/ "$out/bin/"
    wrapProgram "$out/bin/startneonbox" \
      --set WLR_XWAYLAND "${xwayland}/bin/Xwayland" \
      --set XKB_CONFIG_ROOT "${xkeyboard_config}/share/X11/xkb" \
      --prefix PATH : "${lib.makeBinPath [ bash coreutils util-linux dbus gnugrep gnused gawk procps ]}"
    addAutoPatchelfSearchPath "$out/opt/neonbox/lib"
  '';
  passthru.providedSessions = [ "org.neonlightning.NeonBox" "org.neonlightning.NeonBox.Recovery" ];
  meta.platforms = [ "x86_64-linux" ];
}
