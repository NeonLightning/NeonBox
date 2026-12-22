[All features](../README.md) · [Desktop overview](../desktop.md)

# Default applications and file types

To open project notes in a chosen editor, first identify an existing sample in **File associations**. If it resolves to a broad type such as plain text, changing that type affects other text files too. Use **Add extension** for a separate association, then test both a project note and a regular text file.

- **Default applications** sets the preferred file manager, browser, email client, editor and media viewers. Choose a role, search the installed apps or use **From menu**, then choose **Set default**. Hover over a role button to see each association it controls. **Super+E** opens the home folder and **Super+Enter** launches the selected terminal. Custom key bindings take precedence. Starter toolbars use the same defaults. On existing toolbars use **Quicklinks → Add from menu → Default file manager** or **Default terminal**. These links follow future changes. Explicit application pins keep opening the chosen app. **Reset terminal** returns to session discovery using `$TERMINAL`, `xdg-terminal-exec`, `x-terminal-emulator` and installed fallbacks.
- **File associations** accepts a name, extension or MIME type. **Identify file** selects the matching type. Select a row and choose **Change application** or double-click it. The change applies to every extension listed for that MIME type.
- **Add extension** accepts a suffix such as `.mydata` or `project.notes`. For a new type, select the launcher and click **Set default**. To share another type’s launcher, first select that row, then choose **Use the same app as** in the add dialog. For a known suffix the dialog offers to change its existing type’s launcher. **Remove extension** removes the selected NeonBox registration. It leaves files and system definitions alone. Registration uses `update-mime-database` from shared-mime-info and stores XML under `$XDG_DATA_HOME/mime/packages` (normally `~/.local/share/mime/packages`). Reopen applications that cache associations.
- GIO saves per-user XDG associations shared with other desktops. The terminal and removable drive preferences live in the NeonBox configuration directory. XDG associations stay outside NeonBox backups.

If installed applications have no registered handlers, check `gio mime inode/directory`. On Debian, `sudo update-desktop-database /usr/share/applications` rebuilds the system application cache.

**Other applications.** Storage lists mounted volumes and omits temporary memory filesystems. The printer launcher tries desktop tools and then the local CUPS web interface when a CUPS socket and URL opener are available. Terminal discovery also supports xdg-terminal-exec, GNOME Terminal, Xfce Terminal and WezTerm.

## Implementation and verification

Source files include [src/settings/fileapps.cpp](../../src/settings/fileapps.cpp), [src/settings/extensions.inc](../../src/settings/extensions.inc), [src/common/xdgpaths.h](../../src/common/xdgpaths.h).

Related checks include [test-associations](../../tests/test-associations). See the [test guide](../../tests/README.md) for dependencies and scope.
