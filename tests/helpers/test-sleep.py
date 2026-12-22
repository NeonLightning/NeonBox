"""Isolated login1 test. Only the child connects to the mock as its system bus."""
import os
import subprocess
import tempfile
import time
from pathlib import Path

import dbus
import dbus.mainloop.glib
import dbus.service
from gi.repository import GLib

name = "org.freedesktop.login1"
manager = name + ".Manager"
dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
bus = dbus.SessionBus()
assert bus.request_name(name) == dbus.bus.REQUEST_NAME_REPLY_PRIMARY_OWNER


class Manager(dbus.service.Object):
    readers = []
    suspended = False
    pid = None

    @dbus.service.method(manager, in_signature="u", out_signature="o")
    def GetSessionByPID(self, pid):
        self.pid = pid
        return "/org/freedesktop/login1/session/test"

    @dbus.service.method(manager, in_signature="ssss", out_signature="h")
    def Inhibit(self, what, who, why, mode):
        assert (what, mode) == ("sleep", "delay")
        read, write = os.pipe()
        os.set_blocking(read, False)
        self.readers.append(read)
        fd = dbus.types.UnixFd(write)
        os.close(write)
        return fd

    @dbus.service.method(manager, in_signature="s", out_signature="o")
    def GetSession(self, identifier):
        assert identifier == "neonbox"
        return "/org/freedesktop/login1/session/test"

    @dbus.service.method(manager, in_signature="b", out_signature="")
    def Suspend(self, interactive):
        assert not interactive
        self.suspended = True

    @dbus.service.signal(manager, signature="b")
    def PrepareForSleep(self, value):
        pass


def wait_for(condition):
    deadline = time.monotonic() + 5
    while not condition():
        if time.monotonic() > deadline:
            raise RuntimeError("Timed out waiting for " + condition.__name__)
        GLib.MainContext.default().iteration(False)
        time.sleep(0.01)


def released():
    try:
        return os.read(service.readers[0], 1) == b""
    except BlockingIOError:
        return False


service = Manager(bus, "/org/freedesktop/login1")
with tempfile.TemporaryDirectory() as tmp:
    home = Path(tmp)
    (home / ".neonbox-test").touch()
    config = home / ".config/neonbox"
    config.mkdir(parents=True)
    (config / "settings.json").write_text('{"lockSleep":true}')
    locker = home / "swaylock"
    locker.write_text("""#!/bin/sh
touch "$HOME/started"
while [ ! -e "$HOME/confirm" ]; do sleep .02; done
echo
exec sleep 10
""")
    locker.chmod(0o700)
    env = dict(os.environ, HOME=tmp, XDG_CONFIG_HOME=str(home / ".config"), PATH=tmp + ":" + os.environ["PATH"],
               DBUS_SYSTEM_BUS_ADDRESS=os.environ["DBUS_SESSION_BUS_ADDRESS"], XDG_SESSION_ID="neonbox",
               NEONBOX_TEST_IDLE="1")
    env.pop("WLR_BACKENDS", None)
    env.pop("XDG_SESSION_ID", None)
    child = subprocess.Popen(["build/neonbox-qt", "check-power"], env=env, start_new_session=True)
    try:
        wait_for(lambda: len(service.readers) == 1 and service.pid == child.pid)
        service.PrepareForSleep(True)
        wait_for((home / "started").exists)
        assert not released(), "Dropped delay before locker confirmed readiness"
        (home / "confirm").touch()
        wait_for(released)
        service.PrepareForSleep(False)
        wait_for(lambda: len(service.readers) == 2)
        (config / "settings.json").write_text('{"lockSleep":true,"suspendMinutes":1}')
        wait_for(lambda: service.suspended)
        print("Sleep delay, lock confirmation, resume rearming and idle suspend request passed")
    finally:
        if child.poll() is None:
            os.killpg(child.pid, 15)
        child.wait()
