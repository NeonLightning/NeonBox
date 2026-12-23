[All features](../README.md) · [Desktop overview](../desktop.md)

# GTK and Qt application themes

Open **Control Center → Appearance**. Use **GTK Theme Editor** for GTK widgets and **Qt Theme Editor** for Qt palettes. In **Themes**, choose the application theme and apply it. Compare a newly opened Settings window and an external program. A changed window frame alone confirms only the desktop style.

## Green on black

In **Themes → Style and applications**, choose **Green Screen** as the desktop style, **Neon Console** as the Qt style and **Green Screen** as Qt colors. Apply to get flat buttons, square tabs and bright green selections. The desktop style uses monospace labels. Qt applications keep their configured fonts.

**Neon Wire** adds thin outlines. Pair either style with **P1 Phosphor** for yellow-green text or **VT Mint** for a softer blue-green. These choices work independently of the desktop style and do not require Kvantum.

![Neon Console and Neon Wire rendered with all three palettes](../screenshots/console.png)

**Green Screen**, **P1 Phosphor**, **VT Mint**, **Red Screen** and **Blue Screen** each have a matching desktop style and Qt palette. Select both fields to match window frames and applications.

![The three Screen themes with both Qt styles](../screenshots/console-rgb.png)

## Dolphin and GTK

[Compare all five themes](../screenshots/README.md#dolphin-and-gtk) or [install the separate downloads](../../packaging/themes/README.md).

For Dolphin, open **Settings → Color Scheme** and select a KDE scheme such as **NeonBox Green Screen**. An explicit Dolphin scheme can override the desktop palette. Reopen Dolphin to pick up a different Qt widget style. Use the default scheme to remove an app-specific override.

For GTK 3 and 4, select the matching GTK theme in NeonBox Settings. For example, **NeonBoxGreenScreen-dark** pairs with **Green Screen**. Applications with their own styles may ignore this setting.

## Desktop icons

In **Settings → Themes → Style and applications**, choose **Desktop icon theme**. Select **Follow console style** to match Green Screen, P1 Phosphor, VT Mint, Red Screen or Blue Screen. Alternatively choose a fixed NeonBox color or another installed theme. Use **System default** to return to the previous desktop icon preference. Apply the change and reopen applications that cache icons.

![Terminal icons in five colors](../screenshots/terminal-icons.png)

[See the desktop icon selector](../screenshots/desktop-icons-settings.png)

The rows show Green Screen, P1 Phosphor, VT Mint, Red Screen and Blue Screen. Each set covers 191 icon names. Uncovered names fall back to Breeze, Adwaita or hicolor. Programs that supply their own artwork may keep it. Cursor and window button choices are separate.

The selector is available in source builds after 0.1.4. For earlier desktops, extract the icon folders under `~/.local/share/icons/` and use your desktop’s icon settings. Run `scripts/terminal-icons` to regenerate the SVGs from the five console palettes.

## Shared or per-theme settings

In **Themes → Style and applications**, choose **Cursor theme** and **Size**, then apply. The desktop pointer updates on reload. Applications that draw their own pointer may need restarting or a new session. **Session default** removes the NeonBox override. The cursor choice is independent of the desktop style.

Open **Themes → Style and applications**. By default, switching NeonBox themes keeps the GTK theme, Qt style and Qt color selection. On upgrade, the active theme’s application settings become the shared defaults. Existing per-theme choices remain saved.

Enable **Remember application themes per NeonBox theme** to restore the selected theme’s choices. Themes without saved choices start with the shared defaults. Choose the application settings and apply before switching themes. Turn the option off and apply to return to your shared settings. The GTK and Qt editors use the same option when applying changes.

**Follow GTK** and **Follow Fluxbox** keep following the selected source. Choose a specific Qt palette to keep its colors fixed. Applying a complete theme bundle also applies its included application settings.

For Qt, change the palette when the colors are wrong and the widget style when the shapes or spacing are wrong. An application that supplies its own palette can look different.

Set **Themes → Qt colors → Follow Fluxbox** to derive a palette from the selected style. Some external apps require a restart. Kvantum support requires qt6-style-kvantum. GTK previews load the requested GTK library in a separate helper process. Follow GTK samples GTK 3. External GTK controls require libgtk-3-0t64 or libgtk-4-1 as appropriate.

## Integration details

**Qt compatibility.** CMake checks for private GUI headers. Use `NEONBOX_QT_PRIVATE=OFF ./build-private` or the same flag with `./build-compat` to omit the NeonBox platform plugin and foreign Wayland window bridge. NeonBox applications then load style, icon theme, font, palette and accessibility preferences at startup in the session. External applications keep their own Qt integration. Portal dialogs can still open but cannot import a foreign parent or request activation tokens through this bridge. LayerShellQt and the compatibility SDK still have their own Qt version requirements.

**Qt application appearance.** With the plugin available, the session sets `QT_QPA_PLATFORMTHEME=neonbox`. Settings writes the selected widget style, palette path, fonts and icon theme to `~/.config/neonbox/qt.conf`. The plugin follows palette changes in open Qt applications that use the platform palette. Restart applications after changing the widget style. Applications that supply their own theme or override their palette can retain their own colors. The plugin uses Qt private APIs and checks the Qt version. Rebuild after Qt updates.

Existing qt6ct color schemes remain available in the theme editor. On first use NeonBox imports general and fixed font preferences from an existing qt6ct configuration. It does not require qt6ct or update its settings file.

## Implementation and verification

Source files include [src/themes/appearance.cpp](../../src/themes/appearance.cpp), [src/common/qtpalette.h](../../src/common/qtpalette.h), [src/platformtheme/theme.cpp](../../src/platformtheme/theme.cpp).

Related checks include [test-private](../../tests/test-private), [test-standalone](../../tests/test-standalone). See the [test guide](../../tests/README.md) for dependencies and scope.
