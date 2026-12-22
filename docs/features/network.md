[All features](../README.md) · [Desktop overview](../desktop.md)

# Network Connections

## An interface is up but the profile list is empty

Left-click the network icon to check link status. Right-click to open the editor. Check which service manages the interface before creating a profile. A kernel link can be active while NetworkManager has no saved profile for it. Check [Diagnostics](diagnostics.md) for service availability.

Network Connections lists NetworkManager profiles, shows unmanaged adapters and supports creation of Ethernet and personal Wi-Fi profiles. Edit automatic connection, IPv4, DNS and passwords, or activate or delete a profile. For advanced Wi-Fi authentication, VPN, WWAN, certificate and IPv6 editing use a specialist editor. The profile editor is built when libnm development files are available. To omit it explicitly, use `NEONBOX_NETWORKMANAGER=OFF ./build-private` or the same option with `./build-compat`.

**Network interfaces.** Right-click the network icon or open Control Center → Hardware & network → Network connections. When the NetworkManager service or its editor is absent, NeonBox opens a live list of Linux interfaces, link states and IPv4 and IPv6 addresses. With NetworkManager installed, choose Network interfaces from the profile editor or the tray menu. The tray listens for kernel link and address changes and includes interfaces missing from NetworkManager. When systemd-networkd reports a managed link, the window offers lease renewal and reapplying existing configuration with confirmation. Without a system bus the interface list remains read-only. Run `build/private/build/neonbox-qt network --check` for a read-only report.

## Wireless and VPN

**Standalone Wi-Fi.** With NetworkManager absent and wpa_supplicant running on the system bus, select a wireless interface and choose Wi-Fi. Use Scan or type an SSID. Choose WPA2 Personal, WPA3 Personal or Open. Connect requests association and the status refreshes after a short delay. IP configuration requires a separate address service. Save configuration asks the supplicant to write its current networks, including credentials, and depends on its configuration and D-Bus policy.

If iwd manages the station without NetworkManager or an active supplicant interface, the Wi-Fi dialog lists discovered networks and supports scanning, connecting and disconnecting. It can supply a personal passphrase to iwd. Enterprise networks require existing credentials.

**VPN.** NetworkManager profiles support activation and disconnection. With `nmcli` available, import trusted WireGuard or VPN files, change profile names and limit routing to VPN routes. VPN types require their corresponding NetworkManager plugins.

## Persistent wired settings

**Persistent IP.** Select an Ethernet interface to configure DHCP or static IPv4, automatic or static IPv6, gateways and DNS. The C++ helper exports networkd, Netplan and ifupdown files. Review these before merging with existing definitions. Choose the backend that actually manages the interface. Automatic IPv6 accepts router advertisements.

The session installer places a root-owned helper at `/usr/local/libexec/neonbox-network-profile`. With `/usr/bin/pkexec` and administrator authorization, Save for next boot writes `/etc/systemd/network/00-neonbox-INTERFACE.network`, `/etc/netplan/90-neonbox-INTERFACE.yaml` or `/etc/network/interfaces.d/neonbox-INTERFACE`. Netplan files are root-readable only. Check that ifupdown includes interfaces.d. Remove override deletes the marked NeonBox file. Neither action reloads the network. The first matching networkd file wins at the next reload or boot, so an override can replace routes, IPv6 configuration and other settings from later files. Use this for simple Ethernet links only. Keep remote access and complex configurations on their existing profiles unless you have local recovery access.

## Implementation and verification

Source files include [src/network/network.cpp](../../src/network/network.cpp), [src/network/network-profile.cpp](../../src/network/network-profile.cpp), [src/network/iwd.inc](../../src/network/iwd.inc).

Related checks include [test-private](../../tests/test-private), [test-profile-writes](../../tests/test-profile-writes). See the [test guide](../../tests/README.md) for dependencies and scope.
