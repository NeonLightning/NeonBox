[All features](../README.md) · [Desktop overview](../desktop.md)

# Accessibility and magnifier

**Accessibility** adjusts text size (100–200%), high contrast and text cursor blinking for apps using the NeonBox Qt theme. Apply saves these separately from the chosen palette. Reopen apps that cache their settings. **Super+Alt+M** opens an in-memory magnified snapshot. Pan with the arrow keys or drag, zoom with +, − or the mouse wheel, and press Escape to close. Reopen to capture a fresh view.

If only some apps change, compare a newly opened NeonBox dialog with the affected app. Check [Qt integration](appearance.md) before changing the desktop style. A magnified view is a snapshot, so close and reopen it after changing a setting.

## Implementation and verification

Source files include [src/settings/accessibility.inc](../../src/settings/accessibility.inc), [src/displays/capture.cpp](../../src/displays/capture.cpp).

Related checks include [test-private](../../tests/test-private). See the [test guide](../../tests/README.md) for dependencies and scope.
