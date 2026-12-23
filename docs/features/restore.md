[All features](../README.md) · [Desktop overview](../desktop.md)

# Session restore and backups

## Reopen a tab group

1. Start the programs, [group their windows](tabs.md), arrange the tabs and select the one you want active.
2. Open **Settings → Session** and choose **Save open apps…**. Review the list before replacing a saved session.
3. Choose **Reopen saved applications** and apply. At the next login, check the tab order and selected member. The applications must still be installed and discoverable.

Use **Reopen previous applications** for a changing list or **Start empty** to disable restoration. [Autostart](autostart.md) is independent. Save documents in their applications before logging out. Reopening a program cannot recover arbitrary unsaved edits.

## If no windows reopen

NeonBox waits for the compositor’s first complete window list before launching applications. An app already open or scheduled by Autostart counts toward its saved window count. If no restorable windows appear, NeonBox keeps the previous list for the next login.

Check the app list in Settings → Session. **Reopen saved applications** uses the snapshot made with **Save open apps…**. **Reopen previous applications** follows the current windows. Apply your choice before logging out. If your session logs go to the journal, check `journalctl --user -b` for `Session restore:`, `Session launcher unavailable` or `Cannot reopen`.

## After an interrupted login

A compositor crash ends the Wayland session. Sign in again. With previous-session restore enabled, NeonBox can recover a nonempty window list even when the compositor sent an empty list during shutdown. It writes a checkpoint before consuming the recovery file so a second interruption during application startup can retry it. A saved manual session takes precedence when selected. Normal logout clears crash markers. See [Diagnostics](diagnostics.md) if sign-in keeps failing.

## Back up the desktop

Apply pending edits first. Under **Desktop configuration**, choose **Export settings…**. The archive includes saved menus, toolbars, rules and shortcuts. Include personal themes, wallpaper images and saved sessions if needed on the destination. Clipboard favorites are stored separately.

Before importing, export the destination configuration to a different filename. Choose **Restore backup…** with a trusted archive. Check display assignments, wallpaper locations and Quicklink executables on the destination computer. A settings archive does not install external programs.

## Implementation and verification

Source files include [src/session/autostart.cpp](../../src/session/autostart.cpp), [src/themes/portable.inc](../../src/themes/portable.inc), [src/shell/panel.cpp](../../src/shell/panel.cpp).

Related checks include [test-session](../../tests/test-session), [test-standalone](../../tests/test-standalone). See the [test guide](../../tests/README.md) for dependencies and scope.
