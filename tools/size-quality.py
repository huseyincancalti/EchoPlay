"""How good a clip looks that must fit into 10, 20 or 50 MB: saves parts of a recording with the real CutSaver and scores each
against the recording with VMAF (100 = the same; the average, and what the worst 1 % of the frames get). Nothing shows on screen.
A clip saved with 30 frames a second is compared with every second frame of a 60 fps recording: the lost smoothness is not in the score.
Usage: python tools/size-quality.py [--software] [--build <dir>] [--again] [--jobs 10:10,30:10,30:20u] <recording>
       a job is seconds:MB, with u at the end for an upright clip; --software: as without a graphics card's encoder.
Needs: tools/check.sh v2, run with .out/devenv.sh sourced; an ffmpeg with libvmaf. Clips: .out/size-quality/<build>/
"""
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
args = sys.argv[1:]


def option(name, default):
    if name not in args:
        return default
    at = args.index(name)
    value = args[at + 1]
    del args[at:at + 2]
    return value


software = "--software" in args
if software:
    args.remove("--software")
build = Path(option("--build", ROOT / ".out/build-v2")).resolve()
again = "--again" in args  # only the scores: the clips are there
if again:
    args.remove("--again")
jobs = option("--jobs", "10:10,30:10,30:20,60:10,60:20,20:10u").split(",")
if len(args) != 1:
    sys.exit(__doc__)
clip = Path(args[0]).resolve()


def probe(file):
    out = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=width,height,avg_frame_rate:format=duration",
                          "-of", "json", str(file)], capture_output=True, text=True, check=True).stdout
    data = json.loads(out)
    top, bottom = map(int, data["streams"][0]["avg_frame_rate"].split("/"))
    return data["streams"][0]["width"], data["streams"][0]["height"], top / bottom, float(data["format"]["duration"])


width, height, rate, length = probe(clip)
out = ROOT / ".out/size-quality" / (build.name + ("-software" if software else ""))
out.mkdir(parents=True, exist_ok=True)
for old in [] if again else out.glob("*.mp4"):
    old.unlink()
todo = []
for job in jobs:
    seconds, size = job.rstrip("u").split(":")
    if float(seconds) <= length - 1:
        todo.append((1.0, float(seconds), size, job.endswith("u"), job.replace(":", "s-") + "MB"))
env = dict(os.environ, ECHOPLAY_SIZE_CLIP=str(clip), ECHOPLAY_SIZE_OUT=out.as_posix(),
           ECHOPLAY_SIZE_JOBS=";".join(f"{a} {a + s} {size} {0.5 if up else -1} {name}" for a, s, size, up, name in todo))
if software:
    env["ECHOPLAY_NO_HARDWARE_ENCODER"] = "1"
exe = next(build.rglob("tst_cutsaver.exe"))
log = out / "save.txt"
if not again:
    subprocess.run([str(exe), "forSizeQuality", "-o", f"{log},txt", "-maxwarnings", "0"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
took = dict(re.findall(r"(\S+MB) took ([\d.]+) s", log.read_text(errors="replace")))
print(f"{'clip':12}{'picture':>16}{'MB':>7}{'saved in':>10}{'VMAF':>7}{'worst 1%':>10}")
for start, seconds, size, up, name in todo:
    file = out / (name + ".mp4")
    if not file.exists():
        print(f"{name:12} not saved: {log}")
        continue
    w, h, fps, _ = probe(file)
    crop = ""
    rw, rh = width, height
    if up:
        rh = height // 2 * 2
        rw = rh * 9 // 16 // 2 * 2
        crop = f"crop={rw}:{rh}:{(width - rw) // 2 // 2 * 2}:0,"
    # Half the frames: which ones the save kept depends on where its clock starts, so a few starts are tried (the right one is better by far).
    best = []
    for shift in ([0] if fps > rate * 0.7 else [-0.5, 0]):
        report = out / (name + ".json")
        subprocess.run(["ffmpeg", "-v", "error", "-i", file.name, "-ss", str(start), "-t", str(seconds), "-i", str(clip), "-lavfi",
                        f"[0:v]scale={rw}:{rh}:flags=bicubic,setpts=PTS-STARTPTS+1/TB,fps={round(fps)},format=yuv420p[a];"
                        f"[1:v]{crop}setpts=PTS-STARTPTS+(1+{shift / rate:.5f})/TB,fps={round(fps)}:start_time=1,format=yuv420p[b];"
                        f"[a][b]libvmaf=n_threads=12:n_subsample={7 if seconds > 15 else 2}:log_fmt=json:log_path={report.name}:shortest=1", "-f", "null", "-"],
                       cwd=out, check=True)
        scores = sorted(frame["metrics"]["vmaf"] for frame in json.loads(report.read_text())["frames"])
        print(end=f' {shift}:{sum(scores) / len(scores):.1f}', file=sys.stderr)
        best = max(best, scores, key=lambda all_: sum(all_) / max(1, len(all_)))
    scores = best
    worst = scores[:max(1, len(scores) // 100)]
    print(f"{name:12}{f'{w}x{h} {fps:.0f}':>16}{file.stat().st_size / 1e6:7.1f}{took.get(name, '?'):>8} s{sum(scores) / len(scores):7.1f}{sum(worst) / len(worst):10.1f}", flush=True)
