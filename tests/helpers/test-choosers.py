"""Exercise a private backend as the broker inside test-choosers' isolated Xvfb."""
import os
from urllib.parse import unquote
from pathlib import Path
import subprocess
import dbus
import dbus.mainloop.glib
from gi.repository import GLib

dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
bus = dbus.SessionBus()
assert bus.request_name("org.freedesktop.portal.Desktop") == 1
dest = "org.freedesktop.impl.portal.desktop.neonbox"
path = "/org/freedesktop/portal/desktop"
portal = bus.get_object(dest, path)
files = dbus.Interface(portal, "org.freedesktop.impl.portal.FileChooser")
apps = dbus.Interface(portal, "org.freedesktop.impl.portal.AppChooser")
home = Path.home()
folder = dbus.ByteArray(os.fsencode(home) + b'\0')
handle = dbus.ObjectPath(path + "/request/test/1")


def request(method, arg, opts, keys=None, update=False):
    loop = GLib.MainLoop()
    response = []

    def reply(*args):
        response.extend(args)
        loop.quit()

    def interact():
        if keys is None:
            bus.get_object(dest, handle).Close(dbus_interface="org.freedesktop.impl.portal.Request")
        else:
            if update:
                apps.UpdateChoices(handle, ["new.app"])
            subprocess.run(["xdotool", *keys], check=True)
            if keys[0] == "key" and keys[1] == "alt+a":
                subprocess.run(["xdotool", "key", "alt+a", "sleep", "0.2", "key", "Return"], check=True)
            if keys[0] == "type":
                subprocess.run(["xdotool", "key", "Return"], check=True)
        return False

    method(handle, "sample.app", "", arg, dbus.Dictionary(opts, signature="sv"),
           reply_handler=reply, error_handler=reply)
    GLib.timeout_add(600, interact)
    timeout = GLib.timeout_add_seconds(5, loop.quit)
    loop.run()
    assert response and len(response) == 2, response
    GLib.source_remove(timeout)
    return response


name = "Test file.txt"
(home / name).touch()
enter = ["key", "Return"]
flt = dbus.Struct(("Text", dbus.Array([(dbus.UInt32(0), "*.txt")], signature="(us)")))
opts = dict(current_folder=folder, filters=dbus.Array([flt], signature="(sa(us))"),
            current_filter=flt, choices=dbus.Array([
                ("toggle", "Option", dbus.Array([], signature="(ss)"), "true"),
                ("pick", "Pick", [("a", "A"), ("b", "B")], "b")
            ], signature="(ssa(ss)s)"))
code, data = request(files.OpenFile, "Open", opts, ["type", name])
assert code == 0 and data["uris"] == [(home / name).as_uri()]
assert data["choices"] == [("toggle", "true"), ("pick", "b")] and data["current_filter"] == flt
code, data = request(files.SaveFile, "Save", dict(current_folder=folder, current_name="New.txt"), enter)
assert code == 0 and data["uris"] == [(home / "New.txt").as_uri()]
code, data = request(files.SaveFiles, "Folder", dict(current_folder=folder,
    files=dbus.Array([dbus.ByteArray(name.encode()+b'\0')]*2, signature="ay")), enter)
assert code == 0 and [unquote(x) for x in data["uris"]] == [unquote((home / f"Test file ({i}).txt").as_uri()) for i in (1, 2)]
(home / "subdir").mkdir()
code, data = request(files.OpenFile, "Choose folders", dict(current_folder=folder, multiple=True, directory=True),
                     ["key", "alt+a", "sleep", "0.2", "key", "ctrl+l", "type", str(home / "subdir")])
assert code == 0 and [unquote(uri) for uri in data["uris"]] == [unquote(home.as_uri()), unquote((home / "subdir").as_uri())], data
assert request(files.OpenFile, "Cancel", {})[0] == 1
code, data = request(apps.ChooseApplication, ["example", "other"], {"last_choice": "other"}, enter)
assert code == 0 and data["choice"] == "other"
code, data = request(apps.ChooseApplication, ["old.app"], {}, enter, True)
assert code == 0 and data["choice"] == "new.app"
print("File and app chooser interactions passed")
