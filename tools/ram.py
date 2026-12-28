"""Memory and processor time while a clip plays: EchoPlay beside mpv.exe, which is plain C with no Qt (the least a player
on this engine can use). Each runs for SECONDS_EACH on the invisible desktop, muted; the last two thirds are averaged.
private = memory only this program has (what a rewrite could save); working = what Task Manager's details show in RAM;
dlls = the program's files in memory. No frame ever reaches a screen there: do not read drops or speed off this.
--check: EchoPlay alone, against the limits below; exit 1 = over one of them, 3 = the clips are not there. tools/package-v2.sh
runs it, so EchoPlay does not grow from release to release unnoticed. The limits are for the maintainer's PC (graphics drivers
differ), about a tenth over what it used there on 2026-12-28 with our own libmpv. Only
private memory counts: how much of it Windows keeps in RAM (working) moved by 100 MB from one day to the next. Raise one only on purpose, and say why here.
Usage: python tools/ram.py [--check] [clip...]   (SECONDS_EACH=9, EXE=path/EchoPlay.exe)    Needs: tools/check.sh v2, run with .out/devenv.sh sourced.
"""
import ctypes
import os
import subprocess
import sys
import time
from ctypes import wintypes as w
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LIMITS = {"no clip": 245, "1080p": 560, "4k60": 1060}  # MB private
SECONDS = float(os.environ.get("SECONDS_EACH", "9"))
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
psapi = ctypes.WinDLL("psapi")
kernel32.OpenProcess.restype = w.HANDLE
kernel32.GetProcessTimes.argtypes = [w.HANDLE] + [ctypes.POINTER(w.FILETIME)] * 4


class Counters(ctypes.Structure):
    _fields_ = [("cb", w.DWORD), ("faults", w.DWORD), *[(n, ctypes.c_size_t) for n in (
        "peakWorking", "working", "a", "b", "c", "d", "pagefile", "peakPagefile", "private")]]


psapi.GetProcessMemoryInfo.argtypes = [w.HANDLE, ctypes.POINTER(Counters), w.DWORD]


def find(host, name):  # hidden-desktop.py starts the program; a venv's python.exe puts one more process in between
    out = subprocess.run(["powershell", "-NoProfile", "-Command",
                          "Get-CimInstance Win32_Process | ForEach-Object { \"$($_.ProcessId) $($_.ParentProcessId) $($_.Name)\" }"],
                         capture_output=True, text=True).stdout
    rows = [line.split(" ", 2) for line in out.splitlines() if line.count(" ") >= 2]
    family = {str(host)}
    for _ in range(3):
        family |= {pid for pid, parent, _ in rows if parent in family}
    return next((int(pid) for pid, _, exe in rows if pid in family and exe.lower() == name.lower()), None)


def measure(command):
    host = subprocess.Popen([sys.executable, str(ROOT / "tools/hidden-desktop.py"), "--timeout", str(SECONDS + 3), *command],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    began = time.time()
    pid = None
    while not pid and time.time() - began < 5:
        pid = find(host.pid, Path(command[0]).name)
    if not pid:
        return None
    handle = kernel32.OpenProcess(0x1000 | 0x10, False, pid)
    rows = []
    while time.time() - began < SECONDS and host.poll() is None:
        c = Counters(cb=ctypes.sizeof(Counters))
        t = [w.FILETIME() for _ in range(4)]
        if psapi.GetProcessMemoryInfo(handle, ctypes.byref(c), c.cb) and kernel32.GetProcessTimes(handle, *t):
            busy = sum((x.dwHighDateTime << 32 | x.dwLowDateTime) / 1e7 for x in t[2:])
            rows.append((time.time(), c.private / 2**20, c.working / 2**20, busy))
        time.sleep(0.25)
    host.wait()
    rows = rows[len(rows) // 3:]
    if len(rows) < 3:
        return None
    mean = lambda i: sum(r[i] for r in rows) / len(rows)
    return mean(1), mean(2), (rows[-1][3] - rows[0][3]) / (rows[-1][0] - rows[0][0]) * 100


echo = str(Path(os.environ.get("EXE", ROOT / ".out/build-v2/EchoPlay.exe")).resolve())
check = "--check" in sys.argv
if check:
    sys.argv.remove("--check")
mpv = str(Path.home() / ".echoplay-dev/mpv/mpv.exe")
clips = sys.argv[1:] or sorted(str(p) for p in (ROOT / ".out/clips").glob("*.mp4"))
if check and not all(any(kind in c for c in clips) for kind in ("1080p", "4k60")):
    print("RAM: no 1080p and 4k60 clip in .out/clips (tools/make-clips.sh)")
    sys.exit(3)
quiet = ["--no-config", "--mute=yes", "--vo=gpu-next", "--gpu-api=d3d11", "--hwdec=d3d11va", "--loop-file=inf"]
print(f"{'':44}{'private':>9}{'working':>9}{'one core':>10}")
jobs = [("EchoPlay, no clip", [echo, "--bench", "60"]), ("mpv.exe, no clip", [mpv, *quiet, "--idle=yes", "--force-window=yes"])]
for clip in clips:
    name = Path(clip).stem[-14:]
    jobs += [(f"EchoPlay, {name}", [echo, "--bench", "60", clip]), (f"mpv.exe, {name}", [mpv, *quiet, clip])]
over = False
for name, command in jobs:
    if check and name.startswith("mpv.exe"):
        continue
    r = measure(command)
    print(f"{name:44}" + (f"{r[0]:6.0f} MB{r[1]:6.0f} MB{r[2]:8.0f} %" if r else "  did not run"), flush=True)
    if check:
        limit = next(v for k, v in LIMITS.items() if k in name)
        if not r or r[0] > limit:
            print(f"  FAIL  over the limit: {limit} MB private")
            over = True
sys.exit(1 if over else 0)
