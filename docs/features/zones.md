[All features](../README.md) · [Desktop overview](../desktop.md)

# Snap zones and corner blocking

Open **Settings → Windows → Snap zones**. **Block screen crossings near corners** sets a distance in logical pixels along both ends of shared edges. For example, 40 protects the first and last 40 pixels of each edge. Push into the corner to hit a close button or menu, then slide along the edge to cross elsewhere. Zero disables the guard. The guard works independently of the snap layout and allows a passage in the middle of even a short edge.

Choose quarters, side by side, stacked, three columns or a large left zone with two smaller right zones. The preview numbers each region. Adjust the left width and top height where available and apply. Begin dragging a title bar, hold Shift, and release the mouse over the desired zone. **Super+Ctrl+1** through **Super+Ctrl+4** tile directly when enabled. A custom binding can use `SnapToZone 2`. Normal edge snapping uses the distance under **Windows → Behavior**.

Start with a small guard such as 12 pixels. Try crossing the shared edge at its midpoint and again near the corner. If the entire edge is inaccessible, check that your [displays](displays.md) actually touch in the layout.

## Implementation and verification

Source files include [src/shell/zones.h](../../src/shell/zones.h), [src/settings/settings.cpp](../../src/settings/settings.cpp), [compositor](../../compositor).

Related checks include [test-desktop](../../tests/test-desktop), [test-features](../../tests/test-features). See the [test guide](../../tests/README.md) for dependencies and scope.
