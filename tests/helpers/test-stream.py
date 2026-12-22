"""Portal client for test-private's disposable two-monitor session."""
import os
import subprocess

import dbus
import dbus.mainloop.glib
from gi.repository import GLib


def select_monitor():
    for dx, dy in ((-4000, -4000), (450, 350)):
        subprocess.run(["wlrctl", "pointer", "move", str(dx), str(dy)], check=True)
    subprocess.run(["wlrctl", "pointer", "click"], check=True)
    return True


def request(method, *args, deny=False):
    loop = GLib.MainLoop()
    response = []

    def replied(code, result, path):
        if path == request_path:
            response.append((code, result))
            loop.quit()

    subscription = bus.add_signal_receiver(
        replied, "Response", "org.freedesktop.portal.Request", bus_name=service, path_keyword="path"
    )
    try:
        request_path = method(*args)
        loop.run()
    finally:
        subscription.remove()
    code, result = response[0]
    if deny:
        if code != 1 or result.get("uri") or result.get("uris"):
            raise RuntimeError(f"Unexpected denial response {code} {result}")
        return
    if code:
        raise RuntimeError(f"Portal request {request_path} failed with status {code}")
    return result


if __name__ == "__main__":
    runtime = os.environ["XDG_RUNTIME_DIR"]
    if (os.environ.get("WLR_BACKENDS") != "headless"
            or os.environ.get("WAYLAND_DISPLAY") != "wayland-0"
            or os.environ.get("HOME") != runtime
            or not os.path.isfile(os.path.join(runtime, "outputs"))):
        raise SystemExit("Only run this test from test-private")
    dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    service = "org.freedesktop.portal.Desktop"
    desktop = bus.get_object(service, "/org/freedesktop/portal/desktop")

    def cancel_file():
        windows = subprocess.check_output(["wlrctl", "toplevel", "list"], text=True)
        if "NeonBox chooser test" not in windows:
            return True
        subprocess.run(["wlrctl", "toplevel", "close", "title:NeonBox chooser test"], check=True)
        cancel_file.seen = True
        return False

    cancel_file.seen = False
    GLib.timeout_add(150, cancel_file)
    chooser = dbus.Interface(desktop, "org.freedesktop.portal.FileChooser")
    request(chooser.OpenFile, "", "NeonBox chooser test", {"multiple": dbus.Boolean(True)}, deny=True)
    if not cancel_file.seen:
        raise RuntimeError("Missing native file chooser")
    print("Wayland file chooser cancellation passed")

    def deny_screenshot():
        windows = subprocess.check_output(["wlrctl", "toplevel", "list"], text=True)
        if "NeonBox Permissions" not in windows:
            return True
        subprocess.run(["wlrctl", "toplevel", "close", "app_id:org.neonlightning.neonbox.capture"], check=True)
        deny_screenshot.seen = True
        return False

    deny_screenshot.seen = False
    GLib.timeout_add(150, deny_screenshot)
    shot = dbus.Interface(desktop, "org.freedesktop.portal.Screenshot")
    request(shot.Screenshot, "", {"interactive": dbus.Boolean(False)}, deny=True)
    if not deny_screenshot.seen:
        raise RuntimeError("Missing NeonBox permission prompt")
    print("Screenshot portal denial passed")
    cast = dbus.Interface(desktop, "org.freedesktop.portal.ScreenCast")
    info = request(cast.CreateSession, {"session_handle_token": "neonboxtest"})
    session = dbus.ObjectPath(info["session_handle"])
    try:
        # Slow VMs can take more than 900 ms to show the picker.
        timer = GLib.timeout_add(900, select_monitor)
        try:
            request(cast.SelectSources, session, {"types": dbus.UInt32(1)})
            streams = request(cast.Start, session, "", {})["streams"]
        finally:
            GLib.source_remove(timer)
        node, data = streams[0]
        if len(streams) != 1 or node == 0xffffffff or tuple(data["size"]) != (1280, 720):
            raise RuntimeError("Expected one 1280 x 720 PipeWire stream")
        print(f"Shared virtual display on PipeWire node {node}")
    finally:
        dbus.Interface(bus.get_object(service, session), "org.freedesktop.portal.Session").Close()
