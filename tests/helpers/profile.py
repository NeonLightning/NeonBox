"""Measure idle and loaded NeonBox processes, excluding the Qt test client."""
import argparse
import json
import os
from pathlib import Path
import statistics
import subprocess
import time

from PyQt6.QtWidgets import QApplication, QWidget
from PyQt6.QtTest import QTest

parser = argparse.ArgumentParser()
parser.add_argument("--windows", type=int, default=32, choices=range(1, 129), metavar="1..128")
parser.add_argument("--seconds", type=int, default=5, choices=range(1, 121), metavar="1..120")
parser.add_argument("--cycles", type=int, default=0, choices=range(0, 501), metavar="0..500")
parser.add_argument("--batches", type=int, default=0, choices=range(0, 101), metavar="0..100")
args = parser.parse_args()
home = Path.home()
if (os.getenv("WLR_BACKENDS") != "headless" or str(home) != os.getenv("XDG_RUNTIME_DIR")
        or not (home / "log").is_file()):
    parser.error("Run via tests/profile")
app = QApplication([])
app.setDesktopFileName("neonbox-profile")
app.setQuitOnLastWindowClosed(False)
panel = int((home / ".config/neonbox/panel.pid").read_text())
server = int(subprocess.check_output(["pgrep", "-s", os.environ["PROFILE_SID"], "-x", "neonbox"]))
processes = {"panel": panel, "compositor": server}


def stats(pid):
    root = Path("/proc") / str(pid)
    fields = (root / "stat").read_text().rsplit(")", 1)[1].split()
    return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK"), int(fields[21]) * os.sysconf("SC_PAGE_SIZE")


def sample(before, start, result):
    elapsed = time.monotonic() - start
    result["seconds"] = round(elapsed, 2)
    for key, pid in processes.items():
        cpu, rss = stats(pid)
        result[key] = {"cpu_percent": round(100 * (cpu - before[key]) / elapsed, 2),
                       "rss_mib": round(rss / 1048576, 2),
                       "fds": len(list(Path(f"/proc/{pid}/fd").iterdir()))}
    return result


def measure(count):
    QTest.qWait(1600)
    latencies = []
    for _ in range(7):
        start = time.monotonic()
        rows = subprocess.check_output(["build/neonbox-qt", "remote", "inspect"], timeout=4).splitlines()
        latencies.append((time.monotonic() - start) * 1000)
        if len(rows) != count:
            raise RuntimeError(f"Expected {count} windows, got {len(rows)}")
    before = {key: stats(pid)[0] for key, pid in processes.items()}
    start = time.monotonic()
    QTest.qWait(args.seconds * 1000)
    return sample(before, start, {"windows": count,
                                  "inspect_median_ms": round(statistics.median(latencies), 2)})


results = [measure(0)]
if args.batches:
    import churn
    results.extend(churn.run(args.windows, args.batches, processes))
    results.append(measure(0))
results[0]["panel_start_ms"] = int(os.environ["PROFILE_START_MS"])
clients = []
for i in range(args.windows):
    window = QWidget()
    window.resize(320, 180)
    window.setWindowTitle(f"Profile {i}")
    window.show()
    clients.append(window)
results.append(measure(len(clients)))
if args.cycles:
    before = {key: stats(pid)[0] for key, pid in processes.items()}
    start = time.monotonic()
    for i in range(args.cycles):
        clients[i % len(clients)].setWindowTitle(f"Update {i}")
        clients[-1].hide()
        QTest.qWait(85)
        clients[-1].show()
        QTest.qWait(85)
    results.append(sample(before, start, {"cycles": args.cycles}))
    results.append(measure(len(clients)))
for window in clients:
    window.close()
    window.deleteLater()
results.append(measure(0))
print(json.dumps(results, indent=2))
