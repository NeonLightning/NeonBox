"""Exercise real client lifetimes in the isolated tests/profile session."""
import os
from pathlib import Path
import socket
import subprocess
import sys
import time


def run(count, rounds, processes):
    path = str(Path.home() / "neonbox-wayland-0.sock")
    pager = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
    pager.bind("")
    pager.settimeout(5)

    def expect(n):
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            data = pager.recv(110000)
            if sum(row.startswith((b"W ", b"O ")) for row in data.splitlines()) == n:
                return
        raise RuntimeError(f"Pager did not receive {n} windows")

    pager.sendto(b"watch-tasks", path)
    expect(0)
    result = []
    for cycle in range(rounds):
        with subprocess.Popen([sys.executable, "-B", __file__, str(count)],
                              stdin=subprocess.PIPE) as child:
            try:
                expect(count)
            finally:
                child.stdin.close()
                try:
                    status = child.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    child.kill()
                    raise
                if status:
                    raise RuntimeError("Client failed")
        expect(0)
        time.sleep(.35)
        record = {"batch": cycle + 1}
        for key, pid in processes.items():
            proc = Path("/proc") / str(pid)
            pages = int((proc / "statm").read_text().split()[1])
            record[key] = {"fds": len(list((proc / "fd").iterdir())),
                           "rss_mib": round(pages * os.sysconf("SC_PAGE_SIZE") / 1048576, 2)}
        result.append(record)
    pager.sendto(b"unwatch-tasks", path)
    pager.close()
    return result


if __name__ == "__main__":
    if os.getenv("WLR_BACKENDS") != "headless" or str(Path.home()) != os.getenv("XDG_RUNTIME_DIR"):
        sys.exit("Run via tests/profile")
    from PyQt6.QtWidgets import QApplication, QWidget
    from PyQt6.QtCore import QSocketNotifier
    app = QApplication([])
    app.setDesktopFileName("neonbox-churn")
    windows = [QWidget() for _ in range(int(sys.argv[1]))]
    for i, window in enumerate(windows):
        window.setWindowTitle(f"Client {i}")
        window.resize(320, 180)
        window.show()
    done = QSocketNotifier(0, QSocketNotifier.Type.Read)
    done.activated.connect(lambda *_: app.quit())
    app.exec()
