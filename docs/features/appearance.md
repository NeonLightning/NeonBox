[All features](../README.md) · [Desktop overview](../desktop.md)

# GTK and Qt application themes

Open **Control Center → Appearance**. Use **GTK Theme Editor** for GTK widgets and **Qt Theme Editor** for Qt palettes. In **Themes**, choose the application theme and apply it. Compare a newly opened Settings window and an external program. A changed window frame alone confirms only the desktop style.

For Qt, change the palette when the colors are wrong and the widget style when the shapes or spacing are wrong. An application that supplies its own palette can look different.

Set **Themes → Qt colors → Follow Fluxbox** to derive a palette from the selected style. Some external apps require a restart. Kvantum support requires qt6-style-kvantum. GTK previews load the requested GTK library in a separate helper process. Follow GTK samples GTK 3. External GTK controls require libgtk-3-0t64 or libgtk-4-1 as appropriate.

## Integration details

**Qt compatibility.** CMake checks for private GUI headers. Use `NEONBOX_QT_PRIVATE=OFF ./build-private` or the same flag with `./build-compat` to omit the NeonBox platform plugin and foreign Wayland window bridge. NeonBox applications then load style, icon theme, font, palette and accessibility preferences at startup in the session. External applications keep their own Qt integration. Portal dialogs can still open but cannot import a foreign parent or request activation tokens through this bridge. LayerShellQt and the compatibility SDK still have their own Qt version requirements.

**Qt application appearance.** With the plugin available, the session sets `QT_QPA_PLATFORMTHEME=neonbox`. Settings writes the selected widget style, palette path, fonts and icon theme to `~/.config/neonbox/qt.conf`. The plugin follows palette changes in open Qt applications that use the platform palette. Restart applications after changing the widget style. Applications that supply their own theme or override their palette can retain their own colors. The plugin uses Qt private APIs and checks the Qt version. Rebuild after Qt updates.

Existing qt6ct color schemes remain available in the theme editor. On first use NeonBox imports general and fixed font preferences from an existing qt6ct configuration. It does not require qt6ct or update its settings file.

## Implementation and verification

Source files include [src/themes/appearance.cpp](../../src/themes/appearance.cpp), [src/common/qtpalette.h](../../src/common/qtpalette.h), [src/platformtheme/theme.cpp](../../src/platformtheme/theme.cpp).

Related checks include [test-private](../../tests/test-private), [test-standalone](../../tests/test-standalone). See the [test guide](../../tests/README.md) for dependencies and scope.
