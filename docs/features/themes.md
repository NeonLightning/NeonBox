[All features](../README.md) · [Desktop overview](../desktop.md)

# Theme Maker and desktop styles

Right-click the desktop and open **NeonBox → Styles** to switch installed desktop styles. Refresh the menu after manually adding or removing styles. The active style has a check mark.

## Console icons

Green Screen, P1 Phosphor, VT Mint, Red Screen and Blue Screen include editable SVG window controls and a submenu arrow. The terminal glyph is the fallback for the application icon. The other columns show menu, stick, unstick, shade, unshade, tile left, tile right, minimize, maximize, restore and close. Each window control has focused, inactive and both hover states.

![Window buttons and submenu arrows in all five colors](../screenshots/console-icons.png)

Run `scripts/console-icons` from a checkout to regenerate the five bundled icon sets after changing their colors. This overwrites the generated SVGs and the section under `! Console icons` in those five source themes.

## Make a personal variant

Open **Theme Maker**, load an installed style and give the variant a new name. Start with the toolbar and menu color. Compare focused and inactive window titles, then check the title height against the font. Select a button icon to inspect its larger preview before replacing it. Test with both a short and a long window title.

Choose the installation action to make the variant available in the style list. For application widgets, see [GTK and Qt](appearance.md).

- Theme Maker supports separate outer title and central label textures for each focus state. Editing button colors enables generated icons for that state. Uncheck the corresponding box on Window to restore custom artwork. Picking an end color enables a gradient. The compositor renders gradients on menu rows and window decorations, including elliptic, pyramid and rectangle gradients.
- Settings uses Qt Widgets. Run `build/private/build/neonbox-qt settings themes` to open Themes. The three editors use `maker`, `gtk` and `qt` respectively. Theme Maker accepts a style path, `--fonts`, `--buttons` or `--preview`. Choose **Preview desktop** to see unsaved edits. Drag a sample title bar to move the window. Right-click for the menu. Click a title, button icon, menu item, task or clock to jump to its editor. Undo and redo keep up to 100 changes, including images and opacity, until you load or reset a theme. The preview does not run apps or install a theme. Choose **Apply after install** to activate a theme immediately. **Save over current** refreshes an active personal theme immediately, including generated and custom button icons. You can leave **Apply after install** off for this. Saving over a system theme creates a personal copy. Existing personal copies are backed up in hidden sibling paths.

## Export and removal

- **Bundle → Export with GTK and Qt** saves unsaved desktop style edits, images, opacity, title bar order and the effective GTK and Qt settings for the selected style. **Export ZIP** saves just the desktop style. Import a trusted ZIP using **Bundle → Install bundle** and choose an unused name. Check **Apply after install** first to apply the bundle and its title bar order immediately. GTK 3/4 resources, custom Qt palettes and Kvantum themes travel with a bundle. Install fonts, built-in GTK themes and Qt style engines on the destination. Third-party themes with external dependencies may still need those files.

- **Delete** in Themes and Theme Maker moves an inactive personal desktop style to the Trash after confirmation. Apply a different style first to remove the current one. System styles, bundled themes and arbitrary external files are protected.

## Implementation and verification

Source files include [src/themes/theme.cpp](../../src/themes/theme.cpp), [src/themes/editors.cpp](../../src/themes/editors.cpp), [src/themes/bundles.inc](../../src/themes/bundles.inc).

Related checks include [test-standalone](../../tests/test-standalone). See the [test guide](../../tests/README.md) for dependencies and scope.
