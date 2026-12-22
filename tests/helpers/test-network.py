"""Exercise network discovery on a disposable bus. Never change a real link."""
import os
import socket
import subprocess
import sys
from pathlib import Path

import dbus
import dbus.mainloop.glib
import dbus.service
from gi.repository import GLib

networkd = "org.freedesktop.network1"
manager = "org.freedesktop.NetworkManager"
root = "/org/freedesktop/network1"
link = root + "/link/test"
interfaces = [(i, name) for i, name in socket.if_nameindex() if name != "lo"]
if not interfaces:
    print("Skipping network service fixture on a loopback-only host")
    sys.exit(0)
index, interface = interfaces[0]


class Daemon(dbus.service.Object):
    @dbus.service.method(networkd + ".Manager", in_signature="s", out_signature="io")
    def GetLinkByName(self, name):
        if name != interface:
            raise dbus.exceptions.DBusException("Unknown interface")
        return index, dbus.ObjectPath(link)


class Link(dbus.service.Object):
    state = "configured"

    @dbus.service.method("org.freedesktop.DBus.Properties", in_signature="s", out_signature="a{sv}")
    def GetAll(self, name):
        return {"AdministrativeState": self.state}


def check(source, editor=False):
    child = subprocess.Popen(
        [sys.argv[1], "network", "--check"],
        env=dict(os.environ, DBUS_SYSTEM_BUS_ADDRESS=os.environ["DBUS_SESSION_BUS_ADDRESS"],
                 QT_QPA_PLATFORM="offscreen", QT_QPA_PLATFORMTHEME=""),
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
    )
    loop = GLib.MainLoop()

    def poll():
        if child.poll() is None:
            return True
        loop.quit()
        return False

    GLib.timeout_add(30, poll)
    loop.run()
    log = child.communicate()[0]
    expected = "Profile editor " + ("available" if editor else "unavailable")
    standalone = (bus.name_has_owner("fi.w1.wpa_supplicant1") or bus.name_has_owner("net.connman.iwd")) and not bus.name_has_owner(manager)
    if bus.name_has_owner("net.connman.iwd") and standalone:
        assert "iwd station " + interface in log, log
    assert ("Standalone Wi-Fi available" in log) == standalone, log
    if child.returncode or expected not in log or not any(
        line.startswith(interface + " ") and line.endswith(source) for line in log.splitlines()
    ):
        raise RuntimeError(log)


dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
bus = dbus.SessionBus()
daemon = Daemon(bus, root)
device = Link(bus, link)
check("Kernel")
bus.request_name(networkd)
check("systemd-networkd · configured")
device.state = "unmanaged"
check("Kernel")
bus.release_name(networkd)
class Iwd(dbus.service.Object):
    @dbus.service.method("org.freedesktop.DBus.ObjectManager", out_signature="a{oa{sa{sv}}}")
    def GetManagedObjects(self):
        return {"/radio/station": {"net.connman.iwd.Device": {"Name": interface},
                                   "net.connman.iwd.Station": {"State": "disconnected"}}}
radio = Iwd(bus, "/")
bus.request_name("net.connman.iwd")
check("Kernel")
bus.release_name("net.connman.iwd")
bus.request_name("fi.w1.wpa_supplicant1")
check("Kernel")
bus.request_name(manager)
check("Kernel", os.access(Path(sys.argv[1]).with_name("neonbox-network"), os.X_OK))
bus.release_name(manager)
check("Kernel")
print("Network service selection and unmanaged interface checks passed")
