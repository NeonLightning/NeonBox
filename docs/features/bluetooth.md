[All features](../README.md) · [Desktop overview](../desktop.md)

# Bluetooth

**Bluetooth** talks directly to BlueZ. Open `control bluetooth` with the NeonBox executable or right-click the Bluetooth tray icon. Pick an adapter, turn it on and select **Scan for devices**. Scans stop after 45 seconds or when leaving the page. Select a device to pair, connect, disconnect, trust, untrust or forget it. The pairing agent handles PINs, passkeys and confirmation for requests initiated from this page. It does not become the system default agent. The page clears pending requests when BlueZ restarts and reconnects to the new service. No Blueman installation is needed.

If scanning finds nothing, check that the correct adapter is powered and put the accessory in pairing mode before starting another scan. For a paired headset, connect it here first, then select it in the [mixer](audio.md). The automated suite checks service handling. Pairing still requires physical hardware.

## Implementation and verification

Source files include [src/devices/bluetooth.inc](../../src/devices/bluetooth.inc), [src/devices/bluezagent.h](../../src/devices/bluezagent.h).

Related checks include [test-private](../../tests/test-private). See the [test guide](../../tests/README.md) for dependencies and scope.
