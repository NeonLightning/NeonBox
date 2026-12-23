[All features](../README.md) · [Desktop overview](../desktop.md)

# Displays and reconnect profiles

## Keep two layouts

Connect the TV, identify each output and position it. Apply and confirm, then save a named profile for the full setup. Leave **Remember layouts on reconnect** enabled. Disconnect the TV and confirm the arrangement for the remaining screens. Reconnect the TV and check its position before moving any displaced windows.

## Applying a layout

Open **NeonBox → Displays** or **Settings → Session → Configure displays**. The editor uses the Wayland output management protocol. Run `build/private/build/neonbox-qt outputs` to inspect monitor data as JSON. **Identify displays** briefly shows the number, connector and current resolution on each screen. Select a screen to change its resolution, refresh rate, scale or rotation. The star marks the preferred resolution. The diagram shows logical pixels after scaling and rotation. Drag screens to arrange them or enter X and Y. Hold Shift to bypass snapping. Use **Enabled** next to the connector to turn a monitor off or back on. At least one monitor must remain enabled. Off monitors stay available in the selector. The native editor uses the compositor output management protocol directly. Fractional scales include five-point steps from 80% to 200%, rounded to the Wayland wire format. Changing resolution preserves the closest available refresh rate. VRR requests need compositor and driver support. The editor distinguishes monitor PQ and HLG metadata from actual output. This build renders SDR only.

Select a monitor and check **Primary display** to put notifications and new windows there. A star marks the primary display. Confirming a new primary also updates the matching login profile when that screen is enabled and independent in the profile. Application preferences and window rules can override window placement. With no primary display, new windows follow the pointer and notifications use Qt’s default screen. **Mirror** shares the source screen’s logical area, toolbar and background. Both outputs need matching logical dimensions. **Adaptive sync** requires monitor, driver and compositor support. A rejected change restores the previous layout.

Choose **Apply changes** to test the arrangement. Confirm on any screen within 15 seconds or NeonBox restores the previous settings. **Save current** stores the confirmed layout in `~/.config/neonbox/display-profiles.json`. Choose a named profile, then **Preview** to inspect its layout before applying it.

## Reconnect and login precedence

**Remember layouts on reconnect** is on by default. NeonBox records the initial and last confirmed arrangement separately for each monitor combination in `~/.config/neonbox/display-history.json`. It matches connector names and available monitor identifiers, including the serial when reported. Unplugging a TV keeps its layout. Plugging it back into the same port restores the matching layout, including enabled states. Displaced windows and tab groups return to their saved positions on the matching monitor. Moving a displaced window yourself cancels that return for its group. A uniquely identifiable monitor can move between connectors. NeonBox uses reported make, model and serial when available to remap layouts, mirror targets, window placement, toolbar and wallpaper assignments. Identical or unidentified monitors rely on their connectors. Explicit window rules naming a connector still target that port. Displays refreshes automatically. Switching off an output in the editor leaves the connector in that arrangement.

A named profile with **Restore at login** takes priority at sign-in. NeonBox checks connector names, reported make, model and serial when available, supported modes and logical sizes before applying a matching profile. Disconnected screens and unintentional overlaps skip the profile. Older profiles restore positions only at their original logical sizes. Save them again to include the other settings.

Confirming a move of the configured virtual output updates its position in the matching login profile. Other saved layouts keep their own positions.

## Implementation and verification

Source files include [src/displays/displays.cpp](../../src/displays/displays.cpp), [src/displays/output.inc](../../src/displays/output.inc), [src/displays/apply-output.inc](../../src/displays/apply-output.inc).

Related checks include [test-features](../../tests/test-features), [test-portable](../../tests/test-portable). See the [test guide](../../tests/README.md) for dependencies and scope.

## Virtual display

For a separate desktop area, put a single connector name such as `Virtual-Tablet` in `~/.config/neonbox/virtual-output` and sign in again. Use letters, digits, underscores, dots or hyphens, starting with a letter, digit or underscore, up to 63 characters. Delete the file to stop creating the output at login. This is an extended monitor in the same session. For Sunshine, use Wayland capture (`capture=wlr`) and set `output_name` to the virtual connector. Verify the selected monitor in Sunshine’s log before streaming. On hybrid systems use an encoder compatible with the compositor’s rendering GPU.

## Mixed GPU frame synchronization

On the bundled build, if parts of windows flicker on an output driven by a second GPU, create the empty file `~/.config/neonbox/sync-render` and sign in again. This asks both GLES renderers to finish each render pass before returning the buffer. Where the driver supports native fences, NeonBox sleeps until the GPU signals completion. If the fence is unavailable or the wait fails, it uses the original `glFinish` barrier. Synchronous rendering can lower frame rates and increase latency. Remove the file and sign in again to restore asynchronous rendering. The option has no effect on software rendering.
