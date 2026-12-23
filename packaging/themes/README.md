# NeonBox console themes

Full NeonBox 0.1.5 packages already include this artwork and the Qt style plugins. For a separate installation, unpack one archive and run `sh install.sh` inside its extracted folder as your regular user. The installer copies desktop styles, SVG buttons, terminal desktop icons, GothicNoir cursors, Qt palettes, KDE color schemes and GTK 3 and 4 themes. It skips existing destinations and leaves your current settings unchanged. Keep the list of installed paths if you plan to remove the pack later.

1. Reopen **NeonBox Settings → Themes → Style and applications**. Choose the desktop style and matching Qt colors.
2. Choose **Neon Wire** or **Neon Console** if your build provides them. **Fusion** and **Windows** can use the palettes too.
3. For GTK, choose the matching name beginning with **NeonBox** and ending in **-dark**. Apps that force their own appearance may ignore it.
4. In Dolphin, choose the matching **NeonBox** scheme under **Settings → Color Scheme**. Reopen the app after changing widget styles.

Each color includes a matching NeonBox desktop icon theme. Choose it in **Desktop icon theme** or select **Follow console style** in NeonBox 0.1.5 or newer.

Every ZIP includes **GothicNoir**. In **Themes → Style and applications**, select it under **Cursor theme** and apply. Black cursors have white outlines. The green and skin-tone pointers retain their original animation. If you already have GothicNoir, move the old folder outside the icons directory before installing the new copy.

Use the all-colors download or an individual color. You only need one copy of each theme. Qt widget style plugins are compiled with NeonBox and are not part of this download.

The desktop styles use NeonBox extensions to Fluxbox syntax. To install manually, copy each folder's contents to the corresponding location.

| Folder | User destination |
| --- | --- |
| styles | ~/.fluxbox/styles |
| icons | $XDG_DATA_HOME/icons (default ~/.local/share/icons) |
| palettes | $XDG_CONFIG_HOME/qt6ct/colors (default ~/.config/qt6ct/colors) |
| themes | $XDG_DATA_HOME/themes (default ~/.local/share/themes) |
| color-schemes | $XDG_DATA_HOME/color-schemes (default ~/.local/share/color-schemes) |

The themes and installer are licensed under GPL-3.0-or-later. See LICENSE.
