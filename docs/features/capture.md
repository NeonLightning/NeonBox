[All features](../README.md) · [Desktop overview](../desktop.md)

# Screenshots and screen sharing

While a desktop menu is open, press **Print Screen** or another configured NeonBox screenshot shortcut to save all displays immediately, including the menu. Look in your Pictures folder for a timestamped NeonBox PNG. The menu stays open.

Press **Print Screen**, **Super+Print** or **Super+Shift+S** and choose all displays, a single output, a window or an area within one output. Set a delay before pressing **Capture** if needed. For a window, click the app or its title bar. NeonBox renders the client surface at logical resolution, excluding compositor decorations and overlapping applications. For an area, drag from one corner to the opposite corner. Press Esc to cancel. For a scripted capture from a private build, run the following inside NeonBox from the checkout root.

```sh
./build/private/build/neonbox-qt outputs
./build/private/build/neonbox-qt capture all "$HOME/neonbox-screen.png"
```

Use `window` or `region` in place of `all` for interactive selection. Right-click or press Esc to cancel without saving. Window selection requires the matching NeonBox compositor and supports client surfaces up to 16,384 pixels per side and 32 megapixels total.

Replace `all` with a connector name from the first command to capture only that output. Check the image for private content before sharing it.

## Portal requests

When an app requests sharing, select the intended output in the picker. If local capture succeeds but an app never prompts, check the portal services in [Diagnostics](diagnostics.md).

**Portals.** Use a fresh Wayland login. A fresh private Wayland login starts the bundled wlroots backend and NeonBox choosers with the host portal broker. Nested sessions leave portal startup to the parent by default. It uses temporary per-session descriptors and respects existing portal preferences and a running broker. Use `NEONBOX_PORTAL=private` to prefer the bundled backend or `NEONBOX_PORTAL=system` to leave startup to the OS. The bundled backend uses the NeonBox monitor selector, supports shared-memory capture on software renderers and preserves the selected session when reporting stream details. NeonBox supplies a Qt permission dialog for the private broker. It accepts requests only from the session portal broker, defaults to Deny and times out after 60 seconds. The private wlroots backend asks for explicit one-time approval before a full desktop screenshot. A region capture or color sample requires a pointer selection. The private broker prefers NeonBox for Access, FileChooser and AppChooser unless a per-interface preference overrides it. Use a general backend for printing. GTK3 is optional for GTK 3 theme previews and third-party GTK programs.

**File and application choosers.** Portal clients can open files, select a folder, save a file or choose a destination for multiple files. The Qt dialogs handle name and MIME filters, extra options and safe alternate names for batch collisions. Open With searches suggested applications, accepts live updates and falls back to the shared application menu when the broker supplies no candidates. These backends return selections to the broker. Apps that use their own dialogs are unaffected. For multiple folders use **Add folder** (Alt+A) for each path, then accept the list. With an empty list the current selection is used. The Wayland backend imports parent handles via xdg-foreign v2 and uses xdg-activation when offered. The compositor decides whether to grant focus.

Run `./tests/test-choosers` after building to exercise accepted and cancelled requests with a disposable broker and virtual X display. The test requires Python D-Bus, PyGObject, xvfb-run, xauth, xdotool and Qt xcb. These are test dependencies only. `./tests/test-private` also checks cancellation through the Wayland broker when wlrctl and Python D-Bus are available.

## Implementation and verification

Source files include [src/displays/capture.cpp](../../src/displays/capture.cpp), [src/portals/access.cpp](../../src/portals/access.cpp), [src/portals/choosers.inc](../../src/portals/choosers.inc).

Related checks include [test-private](../../tests/test-private), [test-choosers](../../tests/test-choosers), [test-portable](../../tests/test-portable). See the [test guide](../../tests/README.md) for dependencies and scope.
