[All features](../README.md) · [Desktop overview](../desktop.md)

# Clipboard

**Shortcuts → Clipboard** controls **Super+V** and optional text history. Use **NeonBox → Clipboard** to search, copy, remove or favorite items. Double-click or press Enter to copy. To change the shortcut, disable Super+V and assign `Clipboard` under Keys. History starts off. When enabled it holds 5–100 recent text entries in panel memory, up to 64 KiB each. Turning it off or restarting the panel clears recent items. **Clear recent** retains favorites.

Copied text can include credentials. NeonBox skips clipboard events marked with the KDE password manager hint. Apps may omit that marker. Favorites are plain text in the owner-only file `~/.local/state/neonbox/clipboard-favorites.json`, outside desktop backup archives. Remove sensitive favorites explicitly.

To check memory-only history, enable history, copy two harmless lines separately and open Super+V. Select the older line and paste into a text editor. Clear recent items when finished.

## Implementation and verification

Source files include [src/session/clipboard.cpp](../../src/session/clipboard.cpp), [src/session/selection.inc](../../src/session/selection.inc).

Related checks include [test-private](../../tests/test-private). See the [test guide](../../tests/README.md) for dependencies and scope.
