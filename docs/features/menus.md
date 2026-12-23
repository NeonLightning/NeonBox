[All features](../README.md) · [Desktop overview](../desktop.md)

# Menu Manager

Use Up and Down to highlight an entry. Enter or keypad Enter moves into a highlighted folder or launches a highlighted application. Right enters a folder, Left returns to its parent, and Escape closes the menu.

Long menus scroll with the mouse wheel, touchpad, arrow keys, Page Up and Page Down. Home and End jump to the first and last selectable entries.

Type in the desktop menu or click its title to search launchers and commands across nested folders. Backspace edits the query. Click a result or press Enter to run it. Escape returns to the menu. Search skips dynamically generated pipe menus. Dragging the title still detaches the menu.

To move an application into a new category, open **Applications**, create the folder, move the entry into it and preview the result. Apply the changes, then check both the desktop menu and **Quicklinks → Add from menu…**. To change only where the NeonBox submenu appears, use **Layout** instead.

Right-click the desktop and open **NeonBox → Menu Manager**, use Control Center, or run `neonbox-menus`.

- **Layout** puts desktop sections and the individual tools in the NeonBox submenu in your preferred order. Drag a row or use Up and Down. Uncheck it to hide it. Defaults resets just that column.
- **Custom entries** sets the menu title and edits launchers, commands, actions, submenus, icons and separators. Select a submenu before adding inside it. Move out lifts an entry one level. Add from menu stores an installed application's desktop ID. Import appends entries from a Fluxbox file. Export writes the custom tree only. Review commands and included files before applying.
- **Window menu** controls the title-bar context menu. Import a Fluxbox `windowmenu` file, add or remove actions, drag to reorder and click Apply. Send To becomes Workspace. Layer, Opacity, Rename window, Force quit and More actions are available here. The taskbar has its own context menu.
- **Applications** edits the folder tree shared with Settings and the app pickers. Enable **Show application icons in the desktop menu** for folder and app icons. Preview or apply independently of category edits. Drag to move apps, create categories and subfolders, or uncheck an app to hide it. Removing a folder promotes its contents. New apps appear under New applications after you customize the tree.

The native Qt reader looks for `$XDG_MENU_PREFIX` followed by `applications.menu`, then unprefixed and installed desktop menus under the XDG config roots. It uses GIO for standard installed desktop IDs, visibility and launching. It supports nested category rules, filename rules, parent and directory merges, folder moves, localized directory labels, separators and explicit layout order. When no readable menu exists, NeonBox groups visible applications by category. A valid menu that excludes every app stays empty.

Use **System layout** to return to the installed hierarchy. Saved edits take priority until reset. Run `build/private/build/neonbox-qt dump-menu` to inspect the system tree as JSON or `./tests/test-menu` to test a temporary menu after building.

**Preview** shows the proposed structure in a Qt popup. Selecting a preview item never runs it. **Apply** writes the menu and reloads it. **Reload** discards your changes after confirmation. If another editor saved changes to the menu, reload before editing again.

Editing custom entries rewrites `~/.config/neonbox/menu` as UTF-8. The previous nonempty file is saved as `menu.before-manager` beside it. Comments and original formatting are dropped. Use the text editor in Settings for hand-maintained files. Layout and application folder changes alone leave the custom file untouched.

The application menu accepts an absolute `NEONBOX_MENU_FILE` override, custom AppDir paths, legacy directory entries and inline Menuname layout options. An explicit command path is still valid in Quicklinks and Autostart. Use the application picker for desktop files with launch metadata.

See [Fluxbox syntax](../fluxbox.md) for tear-off menus, includes and commands.

## Implementation and verification

Source files include [src/menus/manager.inc](../../src/menus/manager.inc), [src/menus/xdgmenu.inc](../../src/menus/xdgmenu.inc), [src/menus/fluxmenu.inc](../../src/menus/fluxmenu.inc).

Related checks include [test-menu](../../tests/test-menu), [test-fluxbox](../../tests/test-fluxbox). See the [test guide](../../tests/README.md) for dependencies and scope.
