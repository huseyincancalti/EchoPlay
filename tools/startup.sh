#!/usr/bin/env bash
# What a double-click on a clip looks like, stage by stage: starts the built player RUNS times as a user's start (mixer, folder
# playlist, sound settings and all, with settings of its own in .out/startup/config), on the hidden desktop, and prints in ms from
# the process's creation: shown = the window exists, paint = the loading screen is on it, fonts = Qt has read the installed fonts,
# render = mpv's renderer, video = the clip plays, ui = the player's bar is loaded, usable = and on screen. The last line: medians.
# OLD=<another build folder> takes turns with it, so that a busy moment hits both.
# Usage: [RUNS=5] [OLD=folder] bash tools/startup.sh [clip]     Logs: .out/startup/
set -euo pipefail
cd "$(dirname "$0")/.."
. .out/devenv.sh
CLIP="${1:-.out/e2e/two-tracks-60s.mp4}"
builds=("${BUILD:-.out/build-v2}" ${OLD:+"$OLD"})
[ -f "$CLIP" ] || { echo "Needs $CLIP (tools/e2e.sh makes it)"; exit 3; }
rm -rf .out/startup/config; mkdir -p .out/startup/config; rm -f .out/startup/*.log
for r in $(seq 1 "${RUNS:-5}"); do
  for i in "${!builds[@]}"; do
    python tools/hidden-desktop.py --timeout 40 "${builds[$i]}/EchoPlay.exe" --start-in "$(cygpath -m "$PWD/.out/startup/config")" \
      --log-file "$(cygpath -m "$PWD/.out/startup/$i-$r.log")" "$(cygpath -m "$(realpath "$CLIP")")" > /dev/null 2>&1 || true
  done
done
for i in "${!builds[@]}"; do
  echo "${builds[$i]}"
  python - "$i" <<'PY'
import glob, json, re, statistics, sys
KEYS = "shown paint fonts render process ui usable".split()
runs = [json.loads(m[1]) for f in sorted(glob.glob(f".out/startup/{sys.argv[1]}-*.log")) if (m := re.search(r"USABLE (\{.*?\})", open(f, encoding="utf-8", errors="replace").read()))]
print("     " + "".join(f"{'video' if k == 'process' else k:>8}" for k in KEYS))
for n, run in enumerate(runs, 1):
    print(f"{n:<5}" + "".join(f"{run.get(k + '_ms', '-'):>8}" for k in KEYS))
if not runs:
    sys.exit("no start came to its end: see the logs")
print("mid  " + "".join(f"{int(statistics.median(run.get(k + '_ms', 0) for run in runs)):>8}" for k in KEYS))
PY
done
