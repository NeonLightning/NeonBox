"""Check real game windows against compositor geometry and the actual toolbar pixels."""
import os
from pathlib import Path
import socket
import subprocess
import sys
import time
from PyQt6.QtGui import QImage

game, folder = sys.argv[1:]
out = Path(folder)
home = Path.home()
if os.getenv("WLR_BACKENDS") != "headless" or os.getenv("XDG_RUNTIME_DIR") != str(home) or not (out / "session.log").exists():
    raise SystemExit("Run this through tests/game")
qt = "build/neonbox-qt"
screens = ("HEADLESS-1", "HEADLESS-2")
sock = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
sock.bind("")
sock.settimeout(2)
sock.connect(str(home / "neonbox-wayland-0.sock"))


def snapshot():
    sock.send(b"list 0 0")
    rows = [line.split() for line in sock.recv(110000).decode().splitlines()]
    geometry = {row[1]: tuple(map(int, row[4:])) for row in rows if row[0] == "G"}
    return [(r[1], r[3], bool(int(r[-1]) & 2), geometry[r[1]]) for r in rows if r[0] == "S"]


def capture(screen, label):
    path = out / f"{label}-{screen}.png"
    subprocess.run([qt, "capture", screen, str(path)], timeout=8, check=True)
    image = QImage(str(path))
    assert (image.width(), image.height()) == (1280, 720)
    return image


def strip(image):
    return image.copy(0, 702, 1100, 16)


def check(label, full, screen=None):
    expected = (1280, 720) if full else (800, 600)
    for _ in range(120):
        if process.poll() is not None:
            raise RuntimeError(f"{game} exited with {process.returncode}. See game.log")
        rows = snapshot()
        if len(rows) == 1:
            ident, output, state, box = rows[0]
            if state == full and (not screen or output == screen) and box[2:] == expected:
                break
        time.sleep(.1)
    else:
        raise RuntimeError(f"{label} expected fullscreen={full} on {screen}, got {rows}")
    time.sleep(1)
    # SDL can map a black frame before the map is drawn. A missing toolbar
    # alone is insufficient evidence of a successful fullscreen launch.
    for _ in range(20):
        frame = capture(output, label)
        colors = {frame.pixel(x, y) for y in range(120, 600, 12) for x in range(320, 960, 12)}
        if len(colors) >= 32:
            break
        time.sleep(.25)
    else:
        raise RuntimeError(f"{label}: no game scene in the middle of the output")
    assert snapshot() == rows, f"{label}: geometry changed during capture"
    other = next(s for s in screens if s != output)
    assert strip(capture(other, label)) == bars[other], f"{label}: other toolbar changed"
    assert (strip(frame) != bars[output]) == full, f"{label}: toolbar visibility incorrect"
    assert frame != baseline[output], "game did not render"
    print(label, output, box, "fullscreen" if full else "windowed", flush=True)
    return ident, output


baseline = {s: capture(s, "desktop") for s in screens}
bars = {s: strip(baseline[s]) for s in screens}
assert not snapshot()
env = os.environ.copy()
if game == "openttd":
    args = [env.get("OPENTTD", "openttd"), "-g", "-G", "42", "-r", "800x600",
            "-v", env.get("GAME_VIDEO", "sdl-opengl"), "-m", "null", "-s", "null", "-d", "driver=2"]
    cwd = env.get("OPENTTD_DATA", home)
else:
    args = [env.get("CHOCOLATE_DOOM", "chocolate-doom"), "-iwad", env["FREEDOOM_WAD"],
            "-warp", "1", "-nosound", "-fullscreen", "-nogui"]
    cwd = home
if "GAME_LIBS" in env:
    env["LD_LIBRARY_PATH"] = env["GAME_LIBS"]
with (out / "game.log").open("w") as log:
    process = subprocess.Popen(args, stdout=log, stderr=log, cwd=cwd, env=env, start_new_session=True)
    try:
        ident, first = check("launch", game == "freedoom")
        if game == "freedoom":
            subprocess.run([qt, "remote", "full", ident], check=True)
            check("restore", False, first)
        second = next(s for s in screens if s != first)
        subprocess.run([qt, "remote", "output", second, ident], check=True)
        check("move", False, second)
        subprocess.run([qt, "remote", "full", ident], check=True)
        check("fullscreen", True, second)
        subprocess.run([qt, "remote", "workspace", "2"], check=True)
        time.sleep(.8)
        for output in screens:
            assert strip(capture(output, "workspace")) == bars[output], "toolbar hidden on empty workspace"
        subprocess.run([qt, "remote", "workspace", "1"], check=True)
        check("return", True, second)
        subprocess.run([qt, "remote", "full", ident], check=True)
        check("windowed", False, second)
    finally:
        process.terminate()
        try:
            process.wait(timeout=3)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
